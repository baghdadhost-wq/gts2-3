/*
 * Developer mode screens (shown in the launcher when Settings > Developer
 * mode is on): system information, logs, display and touch tests, live
 * monitor, installed apps. Sensor tests use the Sensors screen.
 */
#include <string.h>

#include "ui.h"
#include "display.h"

#include "../i18n.h"
#include "../log.h"
#include "../rtos_hooks.h"
#include "../settings.h"
#include "../storage.h"
#include "../sysinfo.h"
#include "../sdk/sdk.h"
#include "../bt.h"

/* ================================================================ menu */

static void open_dev(lv_event_t *e)
{
    screen_id_t id = (screen_id_t)(uintptr_t)lv_event_get_user_data(e);
    static const char *const names[SCR_COUNT] = {
        [SCR_DEV_SYSINFO] = "dev_sysinfo", [SCR_DEV_LOGS] = "dev_logs",
        [SCR_DEV_DISPLAY] = "dev_display", [SCR_DEV_TOUCH] = "dev_touch",
        [SCR_SENSORS] = "dev_sensors", [SCR_DEV_MONITOR] = "dev_monitor", [SCR_DEV_APPS] = "dev_apps",
    };
    ui_click_log(names[id] ? names[id] : "?");
    ui_goto(id);
}

static void developer_build(lv_obj_t *scr)
{
    ui_title(scr, tr(STR_DEVELOPER));
    lv_obj_t *list = ui_list(scr);
    ui_list_button(list, tr(STR_SYSTEM_INFO), "dev_sysinfo", open_dev, (void *)SCR_DEV_SYSINFO);
    ui_list_button(list, tr(STR_LOGS), "dev_logs", open_dev, (void *)SCR_DEV_LOGS);
    ui_list_button(list, tr(STR_MONITOR), "dev_monitor", open_dev, (void *)SCR_DEV_MONITOR);
    ui_list_button(list, tr(STR_DISPLAY_TEST), "dev_display", open_dev, (void *)SCR_DEV_DISPLAY);
    ui_list_button(list, tr(STR_TOUCH_TEST), "dev_touch", open_dev, (void *)SCR_DEV_TOUCH);
    ui_list_button(list, tr(STR_SENSOR_TEST), "dev_sensors", open_dev, (void *)SCR_SENSORS);
    ui_list_button(list, tr(STR_APPS), "dev_apps", open_dev, (void *)SCR_DEV_APPS);
}

const screen_def_t screen_developer = {
    .name = "developer", .parent = SCR_LAUNCHER, .build = developer_build,
};

/* ================================================================ system info */

static void sysinfo_build(lv_obj_t *scr)
{
    ui_title(scr, tr(STR_SYSTEM_INFO));
    lv_obj_t *list = ui_list(scr);
    char buf[64];
    uint32_t uid[3];
    sysinfo_uid(uid);
    lv_obj_t *rows[8];
    int n = 0;
    rows[n++] = ui_row(list, "OS", OS_NAME " " OS_VERSION);
    lv_snprintf(buf, sizeof buf, "0x%03X rev 0x%04X", (unsigned)sysinfo_mcu_devid(), (unsigned)sysinfo_mcu_revid());
    rows[n++] = ui_row(list, "MCU", buf);
    lv_snprintf(buf, sizeof buf, "%08X%08X%08X", (unsigned)uid[2], (unsigned)uid[1], (unsigned)uid[0]);
    rows[n++] = ui_row(list, "UID", buf);
    lv_snprintf(buf, sizeof buf, "%u MB @ %u", (unsigned)(storage_ready() ? STORAGE_REGION_SECTORS / 2048u : 0u),
                (unsigned)storage_base());
    rows[n++] = ui_row(list, "eMMC", storage_ready() ? buf : "-");
    lv_snprintf(buf, sizeof buf, "%s", crash_record_valid() ? crash_record.what : "-");
    rows[n++] = ui_row(list, "Crash", buf);
    rows[n++] = ui_row(list, "BT", bt_state_name());
    for (int i = 0; i < n; i++) {
        lv_obj_set_style_base_dir(rows[i], LV_BASE_DIR_LTR, 0);
        lv_obj_set_style_text_font(rows[i], &gts2_font_20, 0);
    }
}

const screen_def_t screen_dev_sysinfo = {
    .name = "dev_sysinfo", .parent = SCR_DEVELOPER, .build = sysinfo_build,
};

/* ================================================================ logs */

static lv_obj_t *log_label;
static uint32_t log_lines_shown;

static void logs_refresh(void)
{
    static char buf[1600];
    log_snapshot(buf, sizeof buf);
    /* Drop the protocol prefix to save room on the small screen. */
    char *w = buf;
    for (char *r = buf; *r;) {
        if (strncmp(r, "GTS2:", 5) == 0) {
            r += 5;
        }
        while (*r && *r != '\n') {
            *w++ = *r++;
        }
        if (*r == '\n') {
            *w++ = *r++;
        }
    }
    *w = '\0';
    lv_label_set_text(log_label, buf);
    log_lines_shown = log_line_count();
}

static void logs_build(lv_obj_t *scr)
{
    ui_title(scr, tr(STR_LOGS));
    lv_obj_t *box = lv_obj_create(scr);
    lv_obj_set_size(box, 348, 372);
    lv_obj_align(box, LV_ALIGN_TOP_MID, 0, 70);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(box, 0, 0);
    lv_obj_set_style_pad_all(box, 6, 0);
    lv_obj_set_style_base_dir(box, LV_BASE_DIR_LTR, 0);
    log_label = lv_label_create(box);
    lv_obj_set_width(log_label, lv_pct(100));
    lv_obj_set_style_text_font(log_label, &gts2_font_20, 0);
    lv_label_set_long_mode(log_label, LV_LABEL_LONG_MODE_WRAP);
    logs_refresh();
    lv_obj_update_layout(box);
    lv_obj_scroll_to_y(box, LV_COORD_MAX, LV_ANIM_OFF);
    ui_item(box, "log_view");
}

static void logs_tick(void)
{
    if (log_line_count() != log_lines_shown) {
        logs_refresh();
    }
}

const screen_def_t screen_dev_logs = {
    .name = "dev_logs", .parent = SCR_DEVELOPER, .build = logs_build, .tick = logs_tick,
};

/* ================================================================ display test */

static const struct {
    const char *name;
    uint32_t color;
} patterns[] = {
    { "red", 0xFF0000 }, { "green", 0x00FF00 }, { "blue", 0x0000FF },
    { "white", 0xFFFFFF }, { "black", 0x000000 }, { "gray", 0x808080 }, { "gradient", 0 },
};
static unsigned pattern_index;
static lv_obj_t *pattern_obj;

static void pattern_show(void)
{
    lv_obj_t *o = pattern_obj;
    if (strcmp(patterns[pattern_index].name, "gradient") == 0) {
        lv_obj_set_style_bg_color(o, lv_color_black(), 0);
        lv_obj_set_style_bg_grad_color(o, lv_color_white(), 0);
        lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_VER, 0);
    } else {
        lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_NONE, 0);
        lv_obj_set_style_bg_color(o, lv_color_hex(patterns[pattern_index].color), 0);
    }
    log_event("GTS2:DEV:PATTERN:%s", patterns[pattern_index].name);
}

static void pattern_clicked(lv_event_t *e)
{
    (void)e;
    ui_click_log("pattern");
    pattern_index = (pattern_index + 1) % (sizeof patterns / sizeof patterns[0]);
    pattern_show();
}

static void display_test_build(lv_obj_t *scr)
{
    pattern_obj = lv_obj_create(scr);
    lv_obj_set_size(pattern_obj, 348, 442);
    lv_obj_set_pos(pattern_obj, 0, 0);
    lv_obj_set_style_radius(pattern_obj, 0, 0);
    lv_obj_set_style_border_width(pattern_obj, 0, 0);
    lv_obj_set_style_bg_opa(pattern_obj, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(pattern_obj, false);
    lv_obj_add_event_cb(pattern_obj, pattern_clicked, LV_EVENT_CLICKED, NULL);
    pattern_index = 0;
    pattern_show();
    ui_item(pattern_obj, "pattern");
}

const screen_def_t screen_dev_display = {
    .name = "dev_display", .parent = SCR_DEVELOPER, .build = display_test_build,
};

/* ================================================================ touch test */

#define MAX_DOTS 48
static lv_obj_t *touch_area, *touch_label, *dots[MAX_DOTS];
static unsigned dot_next;
static lv_point_t last_point = { -1, -1 };

static void touch_pressing(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in) {
        return;
    }
    lv_point_t p;
    lv_indev_get_point(in, &p);
    (void)e;
    /* PRESSING repeats while the finger rests: draw and log only a move. */
    if (p.x == last_point.x && p.y == last_point.y) {
        return;
    }
    last_point = p;
    ui_set_text_fmt(touch_label, "%d, %d", (int)p.x, (int)p.y);
    lv_obj_t *d = dots[dot_next % MAX_DOTS];
    if (!d) {
        d = lv_obj_create(touch_area);
        lv_obj_set_size(d, 10, 10);
        lv_obj_set_style_radius(d, 5, 0);
        lv_obj_set_style_border_width(d, 0, 0);
        lv_obj_set_style_bg_color(d, ui_accent, 0);
        lv_obj_set_clickable(d, false);
        dots[dot_next % MAX_DOTS] = d;
    }
    lv_obj_set_pos(d, p.x - 5, p.y - 5);
    dot_next++;
    log_event("GTS2:DEV:TOUCH %d,%d", (int)p.x, (int)p.y);
}

static void touch_test_build(lv_obj_t *scr)
{
    last_point.x = -1;
    last_point.y = -1;
    memset(dots, 0, sizeof dots);
    dot_next = 0;
    touch_area = lv_obj_create(scr);
    lv_obj_set_size(touch_area, 348, 442);
    lv_obj_set_pos(touch_area, 0, 0);
    lv_obj_set_style_bg_opa(touch_area, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(touch_area, 0, 0);
    lv_obj_set_style_pad_all(touch_area, 0, 0);
    lv_obj_set_scrollable(touch_area, false);
    lv_obj_add_event_cb(touch_area, touch_pressing, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(touch_area, touch_pressing, LV_EVENT_PRESSED, NULL);
    touch_label = lv_label_create(scr);
    lv_obj_set_style_base_dir(touch_label, LV_BASE_DIR_LTR, 0);
    lv_label_set_text(touch_label, tr(STR_TOUCH_TEST));
    lv_obj_align(touch_label, LV_ALIGN_TOP_MID, 0, 16);
    lv_obj_set_clickable(touch_label, false);
    ui_item(touch_area, "touch_area");
}

const screen_def_t screen_dev_touch = {
    .name = "dev_touch", .parent = SCR_DEVELOPER, .build = touch_test_build,
};

/* ================================================================ monitor */

static lv_obj_t *mon_cpu, *mon_mem, *mon_lv, *mon_frames, *mon_batt, *mon_up;

static void monitor_tick(void)
{
    sysinfo_t si;
    sysinfo_sample(&si);
    ui_set_text_fmt(mon_cpu, "%u.%u %%  /  %u wake-ups", (unsigned)(si.cpu_load_permille / 10u),
                    (unsigned)(si.cpu_load_permille % 10u), (unsigned)si.sleeps);
    ui_set_text_fmt(mon_mem, "%u / %u KB (min %u)", (unsigned)(si.heap_free / 1024u),
                    (unsigned)(si.heap_total / 1024u), (unsigned)(si.heap_min_free / 1024u));
    ui_set_text_fmt(mon_lv, "%u / %u KB, frag %u %%", (unsigned)(si.lv_free / 1024u),
                    (unsigned)(si.lv_total / 1024u), (unsigned)si.lv_frag_pct);
    ui_set_text_fmt(mon_frames, "%u", (unsigned)ui_frames());
    sysdata_t sd;
    sysdata_get(&sd);
    if (sd.valid) {
        ui_set_text_fmt(mon_batt, "%u %%  %u mV", (unsigned)sd.soc_percent, (unsigned)sd.vcell_mv);
    }
    uint32_t s = (uint32_t)(si.uptime_ms / 1000u);
    ui_set_text_fmt(mon_up, "%u:%02u:%02u", (unsigned)(s / 3600u), (unsigned)(s / 60u % 60u), (unsigned)(s % 60u));
    log_event("GTS2:DEV:MONITOR load=%u sleeps=%u heap=%u lvfree=%u", (unsigned)si.cpu_load_permille,
              (unsigned)si.sleeps, (unsigned)si.heap_free, (unsigned)si.lv_free);
}

static void monitor_build(lv_obj_t *scr)
{
    ui_title(scr, tr(STR_MONITOR));
    lv_obj_t *list = ui_list(scr);
    mon_cpu = ui_row(list, tr(STR_CPU_LOAD), "");
    mon_mem = ui_row(list, "FreeRTOS heap", "");
    mon_lv = ui_row(list, "LVGL heap", "");
    mon_frames = ui_row(list, "Frames", "");
    mon_batt = ui_row(list, tr(STR_BATTERY), "-");
    mon_up = ui_row(list, tr(STR_UPTIME), "");
    lv_obj_t *v[] = { mon_cpu, mon_mem, mon_lv, mon_frames, mon_batt, mon_up };
    for (unsigned i = 0; i < 6; i++) {
        lv_obj_set_style_base_dir(v[i], LV_BASE_DIR_LTR, 0);
        lv_obj_set_style_text_font(v[i], &gts2_font_20, 0);
    }
    sysinfo_t si;
    sysinfo_sample(&si);                 /* start a fresh window */
}

const screen_def_t screen_dev_monitor = {
    .name = "dev_monitor", .parent = SCR_DEVELOPER, .build = monitor_build, .tick = monitor_tick,
};

/* ================================================================ apps */

static void app_clicked(lv_event_t *e)
{
    int index = (int)(uintptr_t)lv_event_get_user_data(e);
    ui_click_log("app");
    if (sdk_open_app(index) == 0) {
        ui_goto(SCR_APP);
    }
}

static void apps_build(lv_obj_t *scr)
{
    ui_title(scr, tr(STR_APPS));
    lv_obj_t *list = ui_list(scr);
    static char ids[SDK_MAX_APPS][12];
    int n = 0;
    for (int i = 0; i < SDK_MAX_APPS; i++) {
        sdk_app_info_t a;
        if (sdk_app_info(i, &a) != 0) {
            continue;
        }
        lv_snprintf(ids[i], sizeof ids[i], "app%d", i);
        ui_list_button(list, a.name, ids[i], app_clicked, (void *)(uintptr_t)i);
        n++;
    }
    if (n == 0) {
        lv_obj_t *l = lv_label_create(list);
        lv_label_set_text(l, "-");
    }
}

const screen_def_t screen_dev_apps = {
    .name = "dev_apps", .parent = SCR_DEVELOPER, .build = apps_build,
};
