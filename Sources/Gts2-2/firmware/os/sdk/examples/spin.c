/* Test app "Spin": misbehaves on purpose, to check the sandbox.
 * Tap "loop" -> endless recursion through calls (stopped by the time
 * budget); tap "sensor" -> uses the sensors without the permission. */
#include "gts2_app.h"

static int loop_btn, sensor_btn;
static volatile int sink;

static int busy(int n)
{
    sink = n;
    return n < 0 ? 0 : busy(n + 1) + busy(n + 2);
}

GTS2_EXPORT(app_start) void app_start(void)
{
    loop_btn = ui_button(40, 120, 268, 64, "loop");
    sensor_btn = ui_button(40, 220, 268, 64, "sensor");
}

GTS2_EXPORT(app_event) void app_event(int id)
{
    if (id == loop_btn) {
        log("looping");
        busy(0);
    } else if (id == sensor_btn) {
        sensor_read(GTS2_ACCEL_X_MG);
    }
}
