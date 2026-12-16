/* Sensors screen: live motion, pressure and magnetometer values. The
 * sensors are powered only while this screen is shown. */
#include "ui.h"

#include "../i18n.h"
#include "../sensors.h"

static lv_obj_t *s_acc, *s_gyro, *s_press, *s_temp, *s_mag;

static void fmt_fixed(char *buf, int size, int32_t v, int32_t div, int decimals)
{
    const char *sign = v < 0 ? "-" : "";
    int32_t a = v < 0 ? -v : v;
    if (decimals == 2) {
        lv_snprintf(buf, (size_t)size, "%s%d.%02d", sign, (int)(a / div), (int)(a % div * 100 / div));
    } else {
        lv_snprintf(buf, (size_t)size, "%s%d.%d", sign, (int)(a / div), (int)(a % div * 10 / div));
    }
}

static void sensors_update(void)
{
    sensor_data_t d;
    sensors_get(&d);
    char a[16], b[16], c[16];
    if (d.imu_ok) {
        fmt_fixed(a, sizeof a, d.accel_mg[0], 1000, 2);
        fmt_fixed(b, sizeof b, d.accel_mg[1], 1000, 2);
        fmt_fixed(c, sizeof c, d.accel_mg[2], 1000, 2);
        ui_set_text_fmt(s_acc, "%s  %s  %s g", a, b, c);
        fmt_fixed(a, sizeof a, d.gyro_mdps[0], 1000, 1);
        fmt_fixed(b, sizeof b, d.gyro_mdps[1], 1000, 1);
        fmt_fixed(c, sizeof c, d.gyro_mdps[2], 1000, 1);
        ui_set_text_fmt(s_gyro, "%s  %s  %s dps", a, b, c);
    } else {
        lv_label_set_text(s_acc, "-");
        lv_label_set_text(s_gyro, "-");
    }
    if (d.baro_ok) {
        fmt_fixed(a, sizeof a, d.pressure_pa_x10, 1000, 2);
        ui_set_text_fmt(s_press, "%s hPa", a);
        fmt_fixed(b, sizeof b, d.baro_temp_cdeg, 100, 1);
        ui_set_text_fmt(s_temp, "%s C", b);
    } else {
        lv_label_set_text(s_press, "-");
        lv_label_set_text(s_temp, "-");
    }
    if (d.mag_ok) {
        ui_set_text_fmt(s_mag, "%d  %d  %d uT", (int)(d.mag_nt[0] / 1000), (int)(d.mag_nt[1] / 1000),
                        (int)(d.mag_nt[2] / 1000));
    } else {
        lv_label_set_text(s_mag, "-");
    }
}

static void sensors_build(lv_obj_t *scr)
{
    ui_title(scr, tr(STR_SENSORS));
    lv_obj_t *list = ui_list(scr);
    s_acc = ui_row(list, tr(STR_ACCEL), "");
    s_gyro = ui_row(list, tr(STR_GYRO), "");
    s_press = ui_row(list, tr(STR_PRESSURE), "");
    s_temp = ui_row(list, tr(STR_TEMPERATURE), "");
    s_mag = ui_row(list, "Mag", "");
    lv_obj_t *vals[] = { s_acc, s_gyro, s_press, s_temp, s_mag };
    for (unsigned i = 0; i < 5; i++) {
        lv_obj_set_style_base_dir(vals[i], LV_BASE_DIR_LTR, 0);
        lv_obj_set_style_text_font(vals[i], &gts2_font_20, 0);
    }
    sensors_update();
    sensors_request(SENSOR_CLIENT_UI, 1);
}

static void sensors_event(uint32_t bits)
{
    if (bits & UI_EVT_SENSORS) {
        sensors_update();
    }
}

static void sensors_leave(void)
{
    sensors_request(SENSOR_CLIENT_UI, 0);
}

const screen_def_t screen_sensors = {
    .name = "sensors", .parent = SCR_LAUNCHER, .build = sensors_build,
    .on_event = sensors_event, .leave = sensors_leave,
};
