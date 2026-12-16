/*
 * System task: battery and PMIC polling, periodic statistics.
 * Polls every 10 s while the display is on and every 60 s while it is off.
 * Reads only: nothing here writes to the PMIC or the fuel gauge.
 */
#include "sys_task.h"

#include "FreeRTOS.h"
#include "task.h"

#include "board.h"
#include "power.h"

#include "log.h"
#include "sysinfo.h"
#include "ui/ui.h"
#include "wallclock.h"

static sysdata_t data;
static TaskHandle_t sys_handle;

void sysdata_get(sysdata_t *out)
{
    taskENTER_CRITICAL();
    *out = data;
    taskEXIT_CRITICAL();
}

static void poll_power(void)
{
    battery_info_t b;
    pmic_info_t p;
    int ok_b = battery_read(BOARD_I2C4, &b) == 0;
    int ok_p = pmic_read(BOARD_I2C4, &p) == 0;
    sysdata_t n = data;
    n.valid = ok_b;
    if (ok_b) {
        n.soc_percent = b.soc_percent > 100 ? 100 : b.soc_percent;
        n.vcell_mv = b.vcell_mv;
    }
    if (ok_p) {
        n.pmic_status = ((uint32_t)p.status_a << 16) | ((uint32_t)p.status_b << 8) | p.status_c;
    }
    int changed = n.valid != data.valid || n.soc_percent != data.soc_percent ||
                  n.vcell_mv != data.vcell_mv || n.pmic_status != data.pmic_status;
    taskENTER_CRITICAL();
    data = n;
    taskEXIT_CRITICAL();
    if (changed) {
        if (n.valid) {
            log_event("GTS2:OS:BATTERY soc=%u mv=%u pmic=%06X", (unsigned)n.soc_percent,
                      (unsigned)n.vcell_mv, (unsigned)n.pmic_status);
        } else {
            LOGE("power", "fuel gauge read failed");
        }
        ui_notify(UI_EVT_SYSDATA);
    }
}

void sys_task_poll_now(void)
{
    if (sys_handle) {
        xTaskNotifyGive(sys_handle);
    }
}

#define STATS_PERIOD_MS 30000u

void sys_task(void *arg)
{
    (void)arg;
    sys_handle = xTaskGetCurrentTaskHandle();
    sysinfo_t si;
    sysinfo_sample(&si);                       /* start the first CPU window */
    uint64_t next_poll = 0, next_stats = uptime_ms() + STATS_PERIOD_MS;
    for (;;) {
        uint64_t now = uptime_ms();
        if (now >= next_poll) {
            poll_power();
            /* The period is chosen again at every poll; the UI wakes this
             * task when the display turns on (sys_task_poll_now). */
            next_poll = now + (ui_display_is_on() ? 10000u : 60000u);
        }
        uint64_t next = next_poll < next_stats ? next_poll : next_stats;
        if (next > now) {
            if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS((uint32_t)(next - now))) != 0) {
                next_poll = 0;                 /* asked to poll now */
            }
        }
        if (uptime_ms() >= next_stats) {
            next_stats += STATS_PERIOD_MS;
            sysinfo_sample(&si);
            log_event("GTS2:OS:STATS window=%u load=%u.%u%% sleeps=%u heap=%u lvfree=%u frames=%u",
                      (unsigned)si.window_ms, (unsigned)(si.cpu_load_permille / 10u),
                      (unsigned)(si.cpu_load_permille % 10u), (unsigned)si.sleeps,
                      (unsigned)si.heap_free, (unsigned)si.lv_free, (unsigned)ui_frames());
        }
    }
}
