/* Example app "Level": shows the tilt from the accelerometer once a
 * second. Needs the sensors permission. */
#include "gts2_app.h"

static int x_label, y_label;

GTS2_EXPORT(app_start) void app_start(void)
{
    int title = ui_label(20, 20, 308, language() == 0 ? "ميزان" : "Level");
    ui_set_font(title, 34);
    x_label = ui_label(40, 150, 268, "x");
    y_label = ui_label(40, 220, 268, "y");
}

GTS2_EXPORT(app_tick) void app_tick(void)
{
    char buf[32] = "X ";
    gts2_itoa(sensor_read(GTS2_ACCEL_X_MG), buf + 2);
    gts2_cat(buf, " mg");
    ui_set_text(x_label, buf);
    char buf2[32] = "Y ";
    gts2_itoa(sensor_read(GTS2_ACCEL_Y_MG), buf2 + 2);
    gts2_cat(buf2, " mg");
    ui_set_text(y_label, buf2);
    log(buf);
}

GTS2_EXPORT(app_event) void app_event(int id)
{
    (void)id;
}
