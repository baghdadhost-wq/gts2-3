/*
 * GTS2-OS entry point: bring up clocks and buses, start the tasks.
 *
 * Tasks (priority, stack):
 *   ui       2  24 KB   LVGL, display, touch, key, apps  (ui/ui.c, sdk/sdk.c)
 *   sensors  2   2 KB   motion and pressure sampling     (sensors.c)
 *   sys      1   2 KB   battery/PMIC polling, statistics (sys_task.c)
 *   console  1   4 KB   developer console on UART4       (console.c)
 *   bt       1   2 KB   Bluetooth HCI transport          (bt.c)
 *   Tmr Svc  5   2 KB   FreeRTOS software timers
 */
#include "FreeRTOS.h"
#include "task.h"

#include "board.h"
#include "clock.h"
#include "i2c.h"
#include "regs.h"
#include "timebase.h"
#include "uart.h"

#include "bt.h"
#include "console.h"
#include "log.h"
#include "rtos_hooks.h"
#include "sdk/sdk.h"
#include "sensors.h"
#include "settings.h"
#include "storage.h"
#include "sys_task.h"
#include "sysinfo.h"
#include "ui/ui.h"
#include "update.h"

#define I2C_TIMING_120MHZ_100K 0xB4022731u   /* same as the example firmware */

static void start(TaskFunction_t fn, const char *name, uint32_t stack_words, UBaseType_t prio)
{
    if (xTaskCreate(fn, name, stack_words, NULL, prio, NULL) != pdPASS) {
        LOGE("os", "cannot create task %s", name);
    }
}

int main(void)
{
    int clk = clock_init_120mhz();
    uint32_t sysclk = clk == 0 ? BOARD_SYSCLK_HZ : BOARD_MSI_HZ;
    board_pins_init();
    uart_init(sysclk);
    uart_puts("\nGTS2:BOOT " OS_NAME " " OS_VERSION "\n");
#ifdef GTS2_TEST_HANG_AT_BOOT
    /* Test image only (make test-images): never starts, never feeds the
     * watchdog, so the loader's trial and rollback logic can be tested. */
    uart_puts("GTS2:OS:TEST_HANG\n");
    for (;;) {
        __asm volatile ("cpsid i\n wfi");
    }
#endif
    timebase_init();

    /* PSRAM on FMC holds the framebuffer and the LVGL heap.
     * NOTE(real hardware): the FMC timings for the PSRAM are not known; the
     * stock bootloader is expected to have configured them (docs/BOOTLOADER.md). */
    RCC_AHB3ENR |= (1u << 0);

    BOARD_IMU_I2C_EN();
    i2c_init(BOARD_IMU_I2C, I2C_TIMING_120MHZ_100K);
    BOARD_SENSOR_I2C_EN();
    i2c_init(BOARD_SENSOR_I2C, I2C_TIMING_120MHZ_100K);
    BOARD_I2C4_EN();
    i2c_init(BOARD_I2C4, I2C_TIMING_120MHZ_100K);

    log_init();
    rtos_bus_locks_init();
    /* Count LPTIM2 wraps in its interrupt: tasks may sleep longer than the
     * 2 s the 16-bit counter covers. */
    timebase_enable_irq(IRQ_PRIO_DRIVER << 4);
    if (clk != 0) {
        LOGE("os", "PLL failed (step %d), running on MSI", clk);
    }
    if (crash_record_valid()) {
        LOGW("os", "previous run stopped: %s %s:%u task=%s", crash_record.what, crash_record.file,
             (unsigned)crash_record.line, crash_record.task);
    }

    storage_init();               /* eMMC: settings, logs, update slots */
    settings_init();              /* defaults, then the saved values */
    console_init();
    sensors_init();
    sdk_init();
    bt_init();
    update_init();

    start(ui_task, "ui", 6144, 2);    /* LVGL rendering + the wasm3 interpreter */
    start(sensors_task, "sensors", 512, 2);
    start(sys_task, "sys", 512, 1);
    start(console_task, "console", 1024, 1);
    start(bt_task, "bt", 512, 1);

    update_start();               /* trial confirmation and watchdog timers */
    log_event("GTS2:OS:START heap=%u", (unsigned)xPortGetFreeHeapSize());
    vTaskStartScheduler();
    LOGE("os", "scheduler did not start");
    for (;;) {
    }
}
