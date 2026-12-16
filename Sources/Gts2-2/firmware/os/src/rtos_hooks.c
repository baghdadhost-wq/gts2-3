/*
 * Glue between the shared bare-metal drivers (firmware/example) and FreeRTOS:
 * task-friendly delays, per-bus I2C mutexes, interrupt priorities, kernel
 * hooks, and the crash record kept in RAM across a reset.
 */
#include "rtos_hooks.h"

#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include "board.h"
#include "log.h"
#include "storage.h"
#include "regs.h"
#include "timebase.h"
#include "uart.h"

/* ------------------------------------------------------------ delays */

void delay_ms(uint32_t ms)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        vTaskDelay(pdMS_TO_TICKS(ms) + 1u);       /* at least ms */
    } else {
        delay_ms_busy(ms);
    }
}

/* ------------------------------------------------------------ I2C locks */

static SemaphoreHandle_t bus_mutex[3];

static int bus_index(uint32_t base)
{
    switch (base) {
    case I2C1_BASE: return 0;
    case I2C2_BASE: return 1;
    case I2C4_BASE: return 2;
    default: return -1;
    }
}

void rtos_bus_locks_init(void)
{
    for (unsigned i = 0; i < 3; i++) {
        bus_mutex[i] = xSemaphoreCreateMutex();
    }
}

void i2c_lock(uint32_t base)
{
    int i = bus_index(base);
    if (i >= 0 && bus_mutex[i] && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        xSemaphoreTake(bus_mutex[i], portMAX_DELAY);
    }
}

void i2c_unlock(uint32_t base)
{
    int i = bus_index(base);
    if (i >= 0 && bus_mutex[i] && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        xSemaphoreGive(bus_mutex[i]);
    }
}

/* ------------------------------------------------------------ NVIC */

#define NVIC_IPR8(irq) (*(volatile uint8_t *)(0xE000E400u + (irq)))

void rtos_irq_priority(unsigned irq, unsigned prio)
{
    NVIC_IPR8(irq) = (uint8_t)(prio << (8 - configPRIO_BITS));
}

/* ------------------------------------------------------------ crash record */

__attribute__((section(".noinit"))) crash_record_t crash_record;

static void crash_store(const char *what, const char *file, int line)
{
    crash_record.magic = CRASH_MAGIC;
    crash_record.count++;
    crash_record.line = (uint32_t)line;
    crash_record.uptime_ms = time_ms();
    strncpy(crash_record.what, what, sizeof crash_record.what - 1);
    crash_record.what[sizeof crash_record.what - 1] = '\0';
    const char *base = file ? strrchr(file, '/') : 0;
    strncpy(crash_record.file, base ? base + 1 : (file ? file : ""), sizeof crash_record.file - 1);
    crash_record.file[sizeof crash_record.file - 1] = '\0';
    TaskHandle_t t = xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED ? 0 : xTaskGetCurrentTaskHandle();
    strncpy(crash_record.task, t ? pcTaskGetName(t) : "-", sizeof crash_record.task - 1);
    crash_record.task[sizeof crash_record.task - 1] = '\0';
}

int crash_record_valid(void)
{
    return crash_record.magic == CRASH_MAGIC;
}

void crash_record_clear(void)
{
    memset(&crash_record, 0, sizeof crash_record);
}

/* Called by startup.c before it prints GTS2:FAULT:<name>. */
void fault_hook(const char *name)
{
    crash_store(name, 0, 0);
    storage_crash_append_unlocked(&crash_record, sizeof crash_record);
}

static void __attribute__((noreturn)) stop(const char *what, const char *file, int line)
{
    __asm volatile ("cpsid i" ::: "memory");
    crash_store(what, file, line);
    storage_crash_append_unlocked(&crash_record, sizeof crash_record);
    uart_puts("\nGTS2:FAULT:");
    uart_puts(what);
    uart_puts(" ");
    uart_puts(crash_record.file);
    uart_puts(":");
    uart_putdec((uint32_t)line);
    uart_puts(" task=");
    uart_puts(crash_record.task);
    uart_puts("\n");
    for (;;) {
    }
}

void gts2_rtos_assert(const char *file, int line)
{
    stop("ASSERT", file, line);
}

void gts2_lv_assert(const char *file, int line)
{
    stop("LV_ASSERT", file, line);
}

void vApplicationMallocFailedHook(void)
{
    stop("MALLOC", __FILE__, __LINE__);
}

void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void)task;
    stop("STACK", name, 0);
}

/* C library aborts and asserts land in the crash record too (and keep
 * newlib's stdio out of the image). */
void abort(void)
{
    stop("ABORT", __FILE__, __LINE__);
}

void __assert_func(const char *file, int line, const char *func, const char *expr)
{
    (void)func;
    (void)expr;
    stop("C_ASSERT", file, line);
}
