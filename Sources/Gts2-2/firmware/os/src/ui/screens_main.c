/* Watch face, app launcher, settings, battery, about, and the text test screen. */
#include <string.h>

#include "ui.h"
#include "display.h"

#include "../i18n.h"
#include "../log.h"
#include "../settings.h"
#include "../sysinfo.h"
#include "../wallclock.h"

/* ================================================================ watch face */

static lv_obj_t *wf_time, *wf_date, *wf_batt;

static void wf_update(void)
{
    datetime_t t;
    wallclock_split(wallclock_now(), &t);
    int h = t.hour;
    if (!settings_get(SET_TIME_24H)) {
        h = h % 12 == 0 ? 12 : h % 12;
    }
    ui_set_text_fmt(wf_time, "%02d:%02d", h, t.min);
    log_event("GTS2:UI:TIME %02d:%02d", h, t.min);
    ui_set_text_fmt(wf_date, "%s %d %s", tr_day(t.wday), t.day, tr_month(t.month));
    sysdata_t sd;
    sysdata_get(&sd);
    if (sd.valid) {
        ui_set_text_fmt(wf_batt, "%u%%", (unsigned)sd.soc_percent);
    } else {
        lv_label_set_text(wf_batt, "--%");
    }
}

static void wf_clicked(lv_event_t *e)
{
    (void)e;
    ui_click_log("watchface");
    ui_goto(SCR_LAUNCHER);
}

static void wf_build(lv_obj_t *scr)
{
    lv_obj_set_clickable(scr, true);
    lv_obj_add_event_cb(scr, wf_clicked, LV_EVENT_CLICKED, NULL);

    wf_batt = lv_label_create(scr);
    lv_obj_set_style_base_dir(wf_batt, LV_BASE_DIR_LTR, 0);       /* "76%" */
    lv_obj_set_style_text_font(wf_batt, &gts2_font_20, 0);
    lv_obj_set_style_text_color(wf_batt, lv_color_hex(0x9AA0A6), 0);
    lv_obj_align(wf_batt, LV_ALIGN_TOP_MID, 0, 18);

    wf_time = lv_label_create(scr);
    lv_obj_set_style_text_font(wf_time, &gts2_font_clock_96, 0);
    lv_obj_set_style_base_dir(wf_time, LV_BASE_DIR_LTR, 0);   /* digits always left to right */
    lv_obj_align(wf_time, LV_ALIGN_CENTER, 0, -30);

    wf_date = lv_label_create(scr);
    lv_obj_set_style_text_color(wf_date, ui_accent, 0);
    lv_obj_align(wf_date, LV_ALIGN_CENTER, 0, 60);

    wf_update();
    ui_item(scr, "watchface");
}

static lv_timer_t *wf_timer;

static void wf_event(uint32_t bits)
{
    if (bits & UI_EVT_SYSDATA) {               /* battery, or the clock was set */
        wf_update();
        if (wf_timer) {
            lv_timer_set_period(wf_timer, wallclock_ms_to_next_minute() + 5u);
            lv_timer_reset(wf_timer);
        }
    }
}

/* An LVGL timer due just after each minute boundary refreshes the face;
 * the UI task sleeps until then (lv_timer_handler() returns the delay). */
static void wf_minute_timer(lv_timer_t *t)
{
    if (ui_current() == SCR_WATCHFACE && wf_time) {
        wf_update();
    }
    lv_timer_set_period(t, wallclock_ms_to_next_minute() + 5u);
}

static void wf_leave(void)
{
    if (wf_timer) {
        lv_timer_delete(wf_timer);
        wf_timer = NULL;
    }
    wf_time = wf_date = wf_batt = NULL;
}

static void wf_build_with_timer(lv_obj_t *scr)
{
    if (wf_timer) {                      /* rebuilt in place (language change, wake-up) */
        lv_timer_delete(wf_timer);
        wf_timer = NULL;
    }
    wf_build(scr);
    /* Fires shortly after each minute boundary; re-armed every time. */
    wf_timer = lv_timer_create(wf_minute_timer, wallclock_ms_to_next_minute() + 5u, NULL);
}

const screen_def_t screen_watchface = {
    .name = "watchface", .parent = SCR_WATCHFACE,
    .build = wf_build_with_timer, .on_event = wf_event, .leave = wf_leave,
};

/* ================================================================ launcher */

static void open_screen(lv_event_t *e)
{
    screen_id_t id = (screen_id_t)(uintptr_t)lv_event_get_user_data(e);
    static const char *const names[SCR_COUNT] = {
        [SCR_SETTINGS] = "settings", [SCR_SENSORS] = "sensors", [SCR_BATTERY] = "battery",
        [SCR_ABOUT] = "about", [SCR_DEVELOPER] = "developer",
    };
    ui_click_log(names[id] ? names[id] : "?");
    ui_goto(id);
}

static void launcher_build(lv_obj_t *scr)
{
    ui_title(scr, tr(STR_APPS));
    lv_obj_t *list = ui_list(scr);
    ui_list_button(list, tr(STR_SETTINGS), "settings", open_screen, (void *)SCR_SETTINGS);
    ui_list_button(list, tr(STR_SENSORS), "sensors", open_screen, (void *)SCR_SENSORS);
    ui_list_button(list, tr(STR_BATTERY), "battery", open_screen, (void *)SCR_BATTERY);
    ui_list_button(list, tr(STR_ABOUT), "about", open_screen, (void *)SCR_ABOUT);
    if (settings_get(SET_DEV_MODE)) {
        ui_list_button(list, tr(STR_DEVELOPER), "developer", open_screen, (void *)SCR_DEVELOPER);
    }
}

const screen_def_t screen_launcher = {
    .name = "launcher", .parent = SCR_WATCHFACE, .build = launcher_build,
};

/* ================================================================ settings */

static lv_obj_t *set_timeout_btn_label;

static void lang_clicked(lv_event_t *e)
{
    (void)e;
    ui_click_log("language");
    int32_t v = settings_set(SET_LANGUAGE, settings_get(SET_LANGUAGE) == LANG_AR ? LANG_EN : LANG_AR);
    log_event("GTS2:SET:language=%d", (int)v);
    settings_save();
    /* The UI task rebuilds the screen in the new language (UI_EVT_SETTINGS). */
}

static void bright_changed(lv_event_t *e)
{
    lv_obj_t *s = lv_event_get_target(e);
    settings_set(SET_BRIGHTNESS, lv_slider_get_value(s));
}

static void bright_released(lv_event_t *e)
{
    lv_obj_t *s = lv_event_get_target(e);
    log_event("GTS2:SET:brightness=%d", (int)settings_get(SET_BRIGHTNESS));
    (void)s;
    settings_save();
}

static const int32_t timeouts[] = { 5, 10, 15, 30, 60, 120 };

static void timeout_clicked(lv_event_t *e)
{
    (void)e;
    ui_click_log("screen_timeout");
    int32_t cur = settings_get(SET_SCREEN_TIMEOUT);
    int32_t next = timeouts[0];
    for (unsigned i = 0; i < sizeof timeouts / sizeof timeouts[0]; i++) {
        if (timeouts[i] > cur) {
            next = timeouts[i];
            break;
        }
    }
    settings_set(SET_SCREEN_TIMEOUT, next);
    ui_set_text_fmt(set_timeout_btn_label, "%s %d %s", tr(STR_SCREEN_TIMEOUT), (int)next, tr(STR_SECONDS));
    log_event("GTS2:SET:screen_timeout=%d", (int)next);
    settings_save();
}

static void dev_toggled(lv_event_t *e)
{
    lv_obj_t *sw = lv_event_get_target(e);
    int on = lv_obj_has_state(sw, LV_STATE_CHECKED);
    ui_click_log("dev_mode");
    settings_set(SET_DEV_MODE, on);
    log_event("GTS2:SET:dev_mode=%d", on);
    settings_save();
}

static void settings_build(lv_obj_t *scr)
{
    ui_title(scr, tr(STR_SETTINGS));
    lv_obj_t *list = ui_list(scr);

    char buf[64];
    lv_snprintf(buf, sizeof buf, "%s: %s", tr(STR_LANGUAGE), tr(STR_LANGUAGE_VALUE));
    ui_list_button(list, buf, "language", lang_clicked, NULL);

    lv_obj_t *bl = lv_label_create(list);
    lv_label_set_text(bl, tr(STR_BRIGHTNESS));
    lv_obj_t *sl = lv_slider_create(list);
    lv_obj_set_width(sl, lv_pct(90));
    lv_slider_set_range(sl, 16, 255);
    lv_slider_set_value(sl, settings_get(SET_BRIGHTNESS), LV_ANIM_OFF);
    lv_obj_add_event_cb(sl, bright_changed, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(sl, bright_released, LV_EVENT_RELEASED, NULL);
    lv_obj_set_style_margin_ver(sl, 12, 0);
    ui_item(sl, "brightness");

    lv_snprintf(buf, sizeof buf, "%s %d %s", tr(STR_SCREEN_TIMEOUT),
                (int)settings_get(SET_SCREEN_TIMEOUT), tr(STR_SECONDS));
    lv_obj_t *tb = ui_list_button(list, buf, "screen_timeout", timeout_clicked, NULL);
    set_timeout_btn_label = lv_obj_get_child(tb, 0);

    lv_obj_t *row = lv_obj_create(list);
    lv_obj_set_size(row, lv_pct(100), 64);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_scrollable(row, false);
    lv_obj_t *dl = lv_label_create(row);
    lv_label_set_text(dl, tr(STR_DEV_MODE));
    lv_obj_align(dl, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *sw = lv_switch_create(row);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
    if (settings_get(SET_DEV_MODE)) {
        lv_obj_add_state(sw, LV_STATE_CHECKED);
    }
    lv_obj_add_event_cb(sw, dev_toggled, LV_EVENT_VALUE_CHANGED, NULL);
    ui_item(sw, "dev_mode");
}

const screen_def_t screen_settings = {
    .name = "settings", .parent = SCR_LAUNCHER, .build = settings_build,
};

/* ================================================================ battery */

static lv_obj_t *bat_level, *bat_voltage, *bat_pmic;

static void battery_update(void)
{
    sysdata_t sd;
    sysdata_get(&sd);
    if (!sd.valid) {
        lv_label_set_text(bat_level, tr(STR_UNKNOWN));
        lv_label_set_text(bat_voltage, tr(STR_UNKNOWN));
        lv_label_set_text(bat_pmic, "-");
        return;
    }
    ui_set_text_fmt(bat_level, "%u%%", (unsigned)sd.soc_percent);
    lv_obj_set_style_base_dir(bat_level, LV_BASE_DIR_LTR, 0);
    ui_set_text_fmt(bat_voltage, "%u mV", (unsigned)sd.vcell_mv);
    /* Raw MAX14745 status: the meaning of its bits is not confirmed on the
     * watch yet, so no charging state is derived from it. */
    ui_set_text_fmt(bat_pmic, "PMIC 0x%06X", (unsigned)sd.pmic_status);
}

static void battery_build(lv_obj_t *scr)
{
    ui_title(scr, tr(STR_BATTERY));
    lv_obj_t *list = ui_list(scr);
    bat_level = ui_row(list, tr(STR_LEVEL), "");
    lv_obj_set_style_text_font(bat_level, &gts2_font_34_bold, 0);
    bat_voltage = ui_row(list, tr(STR_VOLTAGE), "");
    bat_pmic = ui_row(list, "PMIC", "");
    lv_obj_set_style_base_dir(bat_voltage, LV_BASE_DIR_LTR, 0);
    battery_update();
}

static void battery_event(uint32_t bits)
{
    if (bits & UI_EVT_SYSDATA) {
        battery_update();
    }
}

const screen_def_t screen_battery = {
    .name = "battery", .parent = SCR_LAUNCHER, .build = battery_build, .on_event = battery_event,
};

/* ================================================================ about */

static lv_obj_t *about_mem, *about_uptime;

static void about_tick(void)
{
    sysinfo_t si;
    sysinfo_sample(&si);
    ui_set_text_fmt(about_mem, "%u KB / %u KB", (unsigned)(si.lv_free / 1024u), (unsigned)(si.heap_free / 1024u));
    uint32_t s = (uint32_t)(si.uptime_ms / 1000u);
    ui_set_text_fmt(about_uptime, "%u:%02u:%02u", (unsigned)(s / 3600u), (unsigned)(s / 60u % 60u), (unsigned)(s % 60u));
}

static void about_build(lv_obj_t *scr)
{
    ui_title(scr, tr(STR_ABOUT));
    lv_obj_t *list = ui_list(scr);
    lv_obj_t *v = ui_row(list, tr(STR_VERSION), OS_NAME " " OS_VERSION);
    lv_obj_set_style_base_dir(v, LV_BASE_DIR_LTR, 0);
    char buf[48];
    lv_snprintf(buf, sizeof buf, "STM32L4R9 0x%03X rev 0x%04X", (unsigned)sysinfo_mcu_devid(),
                (unsigned)sysinfo_mcu_revid());
    v = ui_row(list, "MCU", buf);
    lv_obj_set_style_base_dir(v, LV_BASE_DIR_LTR, 0);
    lv_obj_set_style_text_font(v, &gts2_font_20, 0);
    about_mem = ui_row(list, tr(STR_FREE_MEMORY), "");
    lv_obj_set_style_base_dir(about_mem, LV_BASE_DIR_LTR, 0);
    about_uptime = ui_row(list, tr(STR_UPTIME), "");
    lv_obj_set_style_base_dir(about_uptime, LV_BASE_DIR_LTR, 0);
    about_tick();
}

const screen_def_t screen_about = {
    .name = "about", .parent = SCR_LAUNCHER, .build = about_build, .tick = about_tick,
};

/* ================================================================ text test */

static char test_text[96] = "مرحبا بالعالم";

void text_test_set(const char *utf8)
{
    strncpy(test_text, utf8, sizeof test_text - 1);
    test_text[sizeof test_text - 1] = '\0';
}

/* One line of text at a fixed place, font 26, white on black, so a test can
 * compare the emulator frame with LVGL rendering the same line on the host
 * (tools/host). Base direction: automatic (from the first strong letter). */
static void text_test_build(lv_obj_t *scr)
{
    lv_obj_set_style_base_dir(scr, LV_BASE_DIR_AUTO, 0);
    lv_obj_t *l = lv_label_create(scr);
    lv_obj_set_style_text_font(l, &gts2_font_26, 0);
    lv_obj_set_style_text_color(l, lv_color_white(), 0);
    lv_obj_set_width(l, 328);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_AUTO, 0);
    lv_label_set_text(l, test_text);
    lv_obj_set_pos(l, 10, 200);
}

const screen_def_t screen_text_test = {
    .name = "text_test", .parent = SCR_WATCHFACE, .build = text_test_build,
};
