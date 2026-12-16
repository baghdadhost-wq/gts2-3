/* wasm3 host functions receive (runtime, ctx, sp, mem) whether they use them or not. */
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "sdk.h"

#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "lvgl.h"
#include "wasm3.h"

#include "../console.h"
#include "../i18n.h"
#include "../log.h"
#include "../sensors.h"
#include "../settings.h"
#include "../storage.h"
#include "../ui/ui.h"
#include "../wallclock.h"

/* PSRAM area for one package (install buffer, then the running module). */
#define PKG_BUF      ((uint8_t *)0x60300000u)
#define PKG_BUF_SIZE (SDK_SLOT_SECTORS * 512u)
#define MAX_OBJS     32
#define WASM_STACK   (2u * 1024u)    /* small on purpose: each wasm call also uses native stack */

/* ---------------------------------------------------------------- wasm3 memory -> LVGL heap (PSRAM) */

void *gts2_wasm_calloc(size_t n, size_t size)
{
    return lv_zalloc(n * size);
}

void *gts2_wasm_realloc(void *p, size_t size)
{
    return lv_realloc(p, size);
}

void gts2_wasm_free(void *p)
{
    lv_free(p);
}

/* ---------------------------------------------------------------- state */

static struct {
    int slot;                      /* -1 when nothing is open */
    uint8_t hdr[SDK_HEADER_SIZE];
    IM3Environment env;
    IM3Runtime runtime;
    IM3Module module;
    IM3Function f_start, f_event, f_tick;
    lv_obj_t *screen;
    lv_obj_t *objs[MAX_OBJS];
    int nobjs;
    uint32_t call_start;
    int started;
} app = { .slot = -1 };

static struct {
    int active;
    int slot;
    uint32_t size, got;
} inst;

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

int sdk_check_package(const uint8_t *hdr, const uint8_t *wasm, uint32_t total)
{
    if (memcmp(hdr, "GTS2APP1", 8) != 0 || rd32(hdr + 8) != SDK_HEADER_SIZE) {
        return -1;
    }
    uint32_t size = rd32(hdr + 16);
    if (size == 0 || size > SDK_MAX_WASM || SDK_HEADER_SIZE + size > total) {
        return -2;
    }
    if ((rd32(hdr + 12) & ~SDK_PERM_ALL) != 0) {
        return -3;                                 /* unknown permission bits */
    }
    if (hdr[24 + 31] != '\0') {
        return -4;
    }
    if (wasm && crc32(wasm, size) != rd32(hdr + 20)) {
        return -5;
    }
    if (wasm && (wasm[0] != 0 || wasm[1] != 'a' || wasm[2] != 's' || wasm[3] != 'm')) {
        return -6;
    }
    return 0;
}

static uint32_t slot_sector(int slot)
{
    return ST_APPS + (uint32_t)slot * SDK_SLOT_SECTORS;
}

static int read_header(int slot, uint8_t *hdr)
{
    static uint8_t sec[512];
    if (slot < 0 || slot >= SDK_MAX_APPS || storage_read(slot_sector(slot), sec, 1) != 0) {
        return -1;
    }
    memcpy(hdr, sec, SDK_HEADER_SIZE);
    return sdk_check_package(hdr, NULL, PKG_BUF_SIZE);
}

int sdk_app_info(int slot, sdk_app_info_t *out)
{
    uint8_t h[SDK_HEADER_SIZE];
    if (read_header(slot, h) != 0) {
        return -1;
    }
    memcpy(out->name, h + 24, 32);
    out->version = rd32(h + 56);
    out->perms_requested = rd32(h + 12);
    out->perms_granted = rd32(h + 60);
    out->wasm_size = rd32(h + 16);
    return 0;
}

int sdk_app_count(void)
{
    int n = 0;
    sdk_app_info_t a;
    for (int i = 0; i < SDK_MAX_APPS; i++) {
        if (sdk_app_info(i, &a) == 0) {
            n++;
        }
    }
    return n;
}

int sdk_grant(int slot, uint32_t perms)
{
    static uint8_t sec[512];
    if (slot < 0 || slot >= SDK_MAX_APPS || storage_read(slot_sector(slot), sec, 1) != 0 ||
        sdk_check_package(sec, NULL, PKG_BUF_SIZE) != 0) {
        return -1;
    }
    wr32(sec + 60, perms & rd32(sec + 12));          /* never more than requested */
    if (storage_write(slot_sector(slot), sec, 1) != 0) {
        return -2;
    }
    if (app.slot == slot) {
        memcpy(app.hdr, sec, SDK_HEADER_SIZE);
    }
    log_event("GTS2:APP:GRANT slot=%d perms=%u", slot, (unsigned)rd32(sec + 60));
    return 0;
}

/* ---------------------------------------------------------------- host functions */

static uint32_t granted(void)
{
    return rd32(app.hdr + 60);
}

/* Copies a NUL-terminated string out of the app's memory, bounds checked. */
static int app_string(IM3Runtime rt, void *mem, uint32_t ptr, char *out, int max)
{
    uint32_t size = m3_GetMemorySize(rt);
    if (ptr >= size) {
        return -1;
    }
    const char *s = (const char *)mem + ptr;
    int i = 0;
    for (; i < max - 1 && ptr + (uint32_t)i < size && s[i]; i++) {
        out[i] = s[i];
    }
    out[i] = '\0';
    return 0;
}

static lv_obj_t *obj_get(int32_t id)
{
    return (id >= 0 && id < app.nobjs) ? app.objs[id] : NULL;
}

static int32_t obj_add(lv_obj_t *o)
{
    if (app.nobjs >= MAX_OBJS) {
        lv_obj_delete(o);
        return -1;
    }
    app.objs[app.nobjs] = o;
    return app.nobjs++;
}

static const char *const trap_permission = "permission denied";
static const char *const trap_bad_arg = "bad argument";
static const char *const trap_budget = "time budget exceeded";

m3ApiRawFunction(h_log)
{
    m3ApiGetArg(uint32_t, ptr);
    char s[120];
    if (app_string(runtime, _mem, ptr, s, sizeof s) != 0) {
        m3ApiTrap(trap_bad_arg);
    }
    log_event("GTS2:APP:LOG %s: %s", (const char *)(app.hdr + 24), s);
    m3ApiSuccess();
}

static void button_cb(lv_event_t *e)
{
    int id = (int)(uintptr_t)lv_event_get_user_data(e);
    ui_click_log("app_button");
    sdk_event(id);
}

m3ApiRawFunction(h_ui_clear)
{
    for (int i = 0; i < app.nobjs; i++) {
        if (app.objs[i]) {
            lv_obj_delete(app.objs[i]);
        }
    }
    app.nobjs = 0;
    m3ApiSuccess();
}

m3ApiRawFunction(h_ui_label)
{
    m3ApiReturnType(int32_t);
    m3ApiGetArg(int32_t, x);
    m3ApiGetArg(int32_t, y);
    m3ApiGetArg(int32_t, w);
    m3ApiGetArg(uint32_t, ptr);
    char s[120];
    if (app_string(runtime, _mem, ptr, s, sizeof s) != 0) {
        m3ApiTrap(trap_bad_arg);
    }
    lv_obj_t *l = lv_label_create(app.screen);
    lv_label_set_text(l, s);
    lv_obj_set_pos(l, x, y);
    if (w > 0) {
        lv_obj_set_width(l, w);
    }
    m3ApiReturn(obj_add(l));
}

m3ApiRawFunction(h_ui_button)
{
    m3ApiReturnType(int32_t);
    m3ApiGetArg(int32_t, x);
    m3ApiGetArg(int32_t, y);
    m3ApiGetArg(int32_t, w);
    m3ApiGetArg(int32_t, h);
    m3ApiGetArg(uint32_t, ptr);
    char s[64];
    if (app_string(runtime, _mem, ptr, s, sizeof s) != 0) {
        m3ApiTrap(trap_bad_arg);
    }
    lv_obj_t *b = lv_button_create(app.screen);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, s);
    lv_obj_center(l);
    int32_t id = obj_add(b);
    if (id >= 0) {
        lv_obj_add_event_cb(b, button_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)id);
        static char ids[MAX_OBJS][12];
        lv_snprintf(ids[id], sizeof ids[id], "app_btn%d", (int)id);
        ui_item(b, ids[id]);
    }
    m3ApiReturn(id);
}

m3ApiRawFunction(h_ui_set_text)
{
    m3ApiGetArg(int32_t, id);
    m3ApiGetArg(uint32_t, ptr);
    char s[120];
    lv_obj_t *o = obj_get(id);
    if (!o || app_string(runtime, _mem, ptr, s, sizeof s) != 0) {
        m3ApiTrap(trap_bad_arg);
    }
    if (lv_obj_check_type(o, &lv_button_class)) {
        o = lv_obj_get_child(o, 0);
    }
    lv_label_set_text(o, s);
    m3ApiSuccess();
}

m3ApiRawFunction(h_ui_set_color)
{
    m3ApiGetArg(int32_t, id);
    m3ApiGetArg(int32_t, rgb);
    lv_obj_t *o = obj_get(id);
    if (!o) {
        m3ApiTrap(trap_bad_arg);
    }
    if (lv_obj_check_type(o, &lv_button_class)) {
        lv_obj_set_style_bg_color(o, lv_color_hex((uint32_t)rgb), 0);
    } else {
        lv_obj_set_style_text_color(o, lv_color_hex((uint32_t)rgb), 0);
    }
    m3ApiSuccess();
}

m3ApiRawFunction(h_ui_set_font)
{
    m3ApiGetArg(int32_t, id);
    m3ApiGetArg(int32_t, size);
    lv_obj_t *o = obj_get(id);
    if (!o) {
        m3ApiTrap(trap_bad_arg);
    }
    const lv_font_t *f = size >= 96 ? &gts2_font_clock_96 : size >= 34 ? &gts2_font_34_bold
                       : size >= 26 ? &gts2_font_26 : &gts2_font_20;
    lv_obj_set_style_text_font(o, f, 0);
    m3ApiSuccess();
}

m3ApiRawFunction(h_time_now)
{
    m3ApiReturnType(int32_t);
    m3ApiReturn((int32_t)wallclock_now());
}

m3ApiRawFunction(h_language)
{
    m3ApiReturnType(int32_t);
    m3ApiReturn(settings_get(SET_LANGUAGE));
}

m3ApiRawFunction(h_sensor_read)
{
    m3ApiReturnType(int32_t);
    m3ApiGetArg(int32_t, which);
    if (!(granted() & SDK_PERM_SENSORS)) {
        m3ApiTrap(trap_permission);
    }
    sensors_request(SENSOR_CLIENT_APP, 1);
    sensor_data_t d;
    sensors_get(&d);
    int32_t v = 0;
    switch (which) {
    case 0: case 1: case 2: v = d.accel_mg[which]; break;
    case 3: case 4: case 5: v = d.gyro_mdps[which - 3]; break;
    case 6: v = d.pressure_pa_x10; break;
    case 7: v = d.baro_temp_cdeg; break;
    case 8: case 9: case 10: v = d.mag_nt[which - 8]; break;
    case 11: v = (int32_t)d.seq; break;
    default: m3ApiTrap(trap_bad_arg);
    }
    m3ApiReturn(v);
}

m3ApiRawFunction(h_battery_percent)
{
    m3ApiReturnType(int32_t);
    if (!(granted() & SDK_PERM_BATTERY)) {
        m3ApiTrap(trap_permission);
    }
    sysdata_t sd;
    sysdata_get(&sd);
    m3ApiReturn(sd.valid ? (int32_t)sd.soc_percent : -1);
}

m3ApiRawFunction(h_setting_get)
{
    m3ApiReturnType(int32_t);
    m3ApiGetArg(uint32_t, ptr);
    if (!(granted() & SDK_PERM_SETTINGS)) {
        m3ApiTrap(trap_permission);
    }
    char name[32];
    if (app_string(runtime, _mem, ptr, name, sizeof name) != 0) {
        m3ApiTrap(trap_bad_arg);
    }
    int k = settings_find(name);
    m3ApiReturn(k < 0 ? -1 : settings_get((setting_key_t)k));
}

/* Called by wasm3 on every function call inside the app. */
M3Result m3_Yield(void)
{
    if (app.slot >= 0 && (uint32_t)(xTaskGetTickCount() - app.call_start) > pdMS_TO_TICKS(SDK_CALL_BUDGET_MS)) {
        return trap_budget;
    }
    return m3Err_none;
}

static M3Result link_all(IM3Module m)
{
    static const struct {
        const char *name, *sig;
        M3RawCall fn;
    } fns[] = {
        { "log", "v(*)", h_log },
        { "ui_clear", "v()", h_ui_clear },
        { "ui_label", "i(iii*)", h_ui_label },
        { "ui_button", "i(iiii*)", h_ui_button },
        { "ui_set_text", "v(i*)", h_ui_set_text },
        { "ui_set_color", "v(ii)", h_ui_set_color },
        { "ui_set_font", "v(ii)", h_ui_set_font },
        { "time_now", "i()", h_time_now },
        { "language", "i()", h_language },
        { "sensor_read", "i(i)", h_sensor_read },
        { "battery_percent", "i()", h_battery_percent },
        { "setting_get", "i(*)", h_setting_get },
    };
    for (unsigned i = 0; i < sizeof fns / sizeof fns[0]; i++) {
        M3Result r = m3_LinkRawFunction(m, "gts2", fns[i].name, fns[i].sig, fns[i].fn);
        if (r && r != m3Err_functionLookupFailed) {   /* an app may not import everything */
            return r;
        }
    }
    return m3Err_none;
}

/* ---------------------------------------------------------------- lifecycle */

static void stop_with(const char *why)
{
    log_event("GTS2:APP:STOP %s: %s", (const char *)(app.hdr + 24), why);
    if (app.screen) {
        lv_obj_t *l = lv_label_create(app.screen);
        lv_label_set_text_fmt(l, "%s\n%s", (const char *)(app.hdr + 24), why);
        lv_obj_set_style_text_color(l, lv_palette_main(LV_PALETTE_RED), 0);
        lv_obj_set_width(l, 320);
        lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, -20);
    }
    sdk_close();
}

void sdk_close(void)
{
    if (app.runtime) {
        m3_FreeRuntime(app.runtime);         /* frees the loaded module too */
    }
    if (app.env) {
        m3_FreeEnvironment(app.env);
    }
    app.runtime = NULL;
    app.env = NULL;
    app.module = NULL;
    app.f_start = app.f_event = app.f_tick = NULL;
    app.nobjs = 0;
    app.started = 0;
    if (app.slot >= 0) {
        sensors_request(SENSOR_CLIENT_APP, 0);
    }
    app.slot = -1;
}

int sdk_open_app(int slot)
{
    if (inst.active) {
        return -1;                            /* the buffer is busy with an install */
    }
    sdk_close();
    uint8_t h[SDK_HEADER_SIZE];
    if (read_header(slot, h) != 0) {
        return -1;
    }
    uint32_t size = rd32(h + 16);
    uint32_t sectors = (SDK_HEADER_SIZE + size + 511u) / 512u;
    if (storage_read(slot_sector(slot), PKG_BUF, sectors) != 0 ||
        sdk_check_package(PKG_BUF, PKG_BUF + SDK_HEADER_SIZE, sectors * 512u) != 0) {
        log_event("GTS2:APP:ERROR slot=%d package damaged", slot);
        return -2;
    }
    memcpy(app.hdr, PKG_BUF, SDK_HEADER_SIZE);
    app.env = m3_NewEnvironment();
    app.runtime = app.env ? m3_NewRuntime(app.env, WASM_STACK, NULL) : NULL;
    M3Result r = app.runtime ? m3Err_none : "out of memory";
    if (!r) {
        r = m3_ParseModule(app.env, &app.module, PKG_BUF + SDK_HEADER_SIZE, size);
    }
    if (!r) {
        r = m3_LoadModule(app.runtime, app.module);
        if (r) {
            m3_FreeModule(app.module);
        }
    }
    if (!r) {
        r = link_all(app.module);
    }
    if (!r) {
        r = m3_FindFunction(&app.f_start, app.runtime, "app_start");
    }
    if (r) {
        log_event("GTS2:APP:ERROR slot=%d %s", slot, r);
        app.slot = slot;
        sdk_close();
        return -3;
    }
    (void)m3_FindFunction(&app.f_event, app.runtime, "app_event");
    (void)m3_FindFunction(&app.f_tick, app.runtime, "app_tick");
    app.slot = slot;
    log_event("GTS2:APP:OPEN slot=%d name=%s perms=%u granted=%u", slot, (const char *)(h + 24),
              (unsigned)rd32(h + 12), (unsigned)rd32(h + 60));
    return 0;
}

uint32_t sdk_missing_perms(void)
{
    return app.slot >= 0 ? rd32(app.hdr + 12) & ~rd32(app.hdr + 60) : 0;
}

int sdk_needs_consent(void)
{
    return sdk_missing_perms() != 0;
}

int sdk_current_slot(void)
{
    return app.slot;
}

const char *sdk_current_name(void)
{
    return app.slot >= 0 ? (const char *)(app.hdr + 24) : "";
}

static int call(IM3Function f, int argc, const void **argv)
{
    if (!f || app.slot < 0) {
        return -1;
    }
    app.call_start = xTaskGetTickCount();
    M3Result r = m3_Call(f, (uint32_t)argc, argv);
    if (r) {
        stop_with(r);
        return -2;
    }
    return 0;
}

void sdk_build_screen(void *scr)
{
    app.screen = scr;
    app.nobjs = 0;
    if (app.slot < 0) {
        return;
    }
    app.started = 1;
    if (call(app.f_start, 0, NULL) == 0) {
        log_event("GTS2:APP:STARTED %s", (const char *)(app.hdr + 24));
    }
}

void sdk_event(int id)
{
    int32_t v = id;
    const void *argv[1] = { &v };
    if (app.started) {
        (void)call(app.f_event, 1, argv);
    }
}

void sdk_tick(void)
{
    if (app.started && app.f_tick) {
        (void)call(app.f_tick, 0, NULL);
    }
}

/* ---------------------------------------------------------------- console */

static int hexval(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
         : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

static int cmd_app(int argc, char **argv)
{
    const char *sub = argc > 1 ? argv[1] : "list";
    if (strcmp(sub, "list") == 0) {
        for (int i = 0; i < SDK_MAX_APPS; i++) {
            sdk_app_info_t a;
            if (sdk_app_info(i, &a) == 0) {
                console_reply("slot=%d name=%s version=%u size=%u perms=%u granted=%u", i, a.name,
                              (unsigned)a.version, (unsigned)a.wasm_size, (unsigned)a.perms_requested,
                              (unsigned)a.perms_granted);
            }
        }
        return 0;
    }
    int dev = settings_get(SET_DEV_MODE);
    if (!dev && (strcmp(sub, "install") == 0 || strcmp(sub, "remove") == 0 || strcmp(sub, "grant") == 0)) {
        console_error("developer mode is off");
        return -1;
    }
    if (strcmp(sub, "install") == 0 && argc >= 4) {
        if (app.slot >= 0) {
            console_error("close the running app first");
            return -1;
        }
        int slot = atoi(argv[2]);
        uint32_t size = (uint32_t)strtoul(argv[3], NULL, 10);
        if (slot < 0 || slot >= SDK_MAX_APPS || size < SDK_HEADER_SIZE || size > PKG_BUF_SIZE) {
            console_error("bad slot or size");
            return -1;
        }
        inst.active = 1;
        inst.slot = slot;
        inst.size = size;
        inst.got = 0;
        memset(PKG_BUF, 0xFF, PKG_BUF_SIZE);
        return 0;
    }
    if (strcmp(sub, "data") == 0 && argc >= 3 && inst.active) {
        const char *h = argv[2];
        for (; h[0] && h[1]; h += 2) {
            int a = hexval(h[0]), b = hexval(h[1]);
            if (a < 0 || b < 0 || inst.got >= inst.size) {
                inst.active = 0;
                console_error("bad data");
                return -1;
            }
            PKG_BUF[inst.got++] = (uint8_t)(a << 4 | b);
        }
        return 0;
    }
    if (strcmp(sub, "end") == 0 && inst.active) {
        inst.active = 0;
        if (inst.got != inst.size) {
            console_error("size mismatch");
            return -1;
        }
        int rc = sdk_check_package(PKG_BUF, PKG_BUF + SDK_HEADER_SIZE, inst.size);
        if (rc != 0) {
            console_reply("package rejected (%d)", rc);
            console_error("invalid package");
            return -1;
        }
        wr32(PKG_BUF + 60, 0);                     /* nothing granted until the user agrees */
        uint32_t sectors = (inst.size + 511u) / 512u;
        if (storage_write(slot_sector(inst.slot), PKG_BUF, sectors) != 0) {
            console_error("write failed");
            return -1;
        }
        log_event("GTS2:APP:INSTALLED slot=%d name=%s perms=%u", inst.slot, (const char *)(PKG_BUF + 24),
                  (unsigned)rd32(PKG_BUF + 12));
        return 0;
    }
    if (strcmp(sub, "grant") == 0 && argc >= 4) {
        return sdk_grant(atoi(argv[2]), (uint32_t)strtoul(argv[3], NULL, 10));
    }
    if (strcmp(sub, "remove") == 0 && argc >= 3) {
        static uint8_t zero[512];
        int slot = atoi(argv[2]);
        if (slot < 0 || slot >= SDK_MAX_APPS || app.slot == slot) {
            console_error("bad slot or app running");
            return -1;
        }
        return storage_write(slot_sector(slot), zero, 1);
    }
    if (strcmp(sub, "run") == 0 && argc >= 3) {
        ui_cmd_t c;
        memset(&c, 0, sizeof c);
        c.type = UI_CMD_APP;
        c.arg = atoi(argv[2]);
        return ui_command_sync(&c);
    }
    console_error("usage: app list | install <slot> <size> | data <hex> | end | grant <slot> <perms> | remove <slot> | run <slot>");
    return -1;
}

void sdk_init(void)
{
    console_register("app", "app list|install|data|end|grant|remove|run", cmd_app);
}
