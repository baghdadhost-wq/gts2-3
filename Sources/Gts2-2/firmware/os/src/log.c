#include "log.h"

#include <stdarg.h>
#include "lvgl.h"   /* lv_snprintf: no newlib printf or malloc in the image */
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"
#include "uart.h"

#define LOG_RING_SIZE 8192u
#define LOG_LINE_MAX  160u

static char ring[LOG_RING_SIZE];
static uint32_t head;            /* total bytes ever written */
static uint32_t lines;
static uint32_t errors;
static SemaphoreHandle_t lock;

static const char level_char[] = { 'E', 'W', 'I', 'D' };

void log_init(void)
{
    lock = xSemaphoreCreateMutex();
}

static int scheduler_running(void)
{
    return xTaskGetSchedulerState() == taskSCHEDULER_RUNNING;
}

static void take(void)
{
    if (lock && scheduler_running()) {
        xSemaphoreTake(lock, portMAX_DELAY);
    }
}

static void give(void)
{
    if (lock && scheduler_running()) {
        xSemaphoreGive(lock);
    }
}

static void ring_put(const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        ring[head % LOG_RING_SIZE] = s[i];
        head++;
    }
}

static void emit(const char *line, size_t n)
{
    take();
    ring_put(line, n);
    ring_put("\n", 1);
    lines++;
    uart_puts(line);
    uart_puts("\n");
    give();
}

void log_printf(log_level_t level, const char *tag, const char *fmt, ...)
{
    char line[LOG_LINE_MAX];
    int n = lv_snprintf(line, sizeof line, "GTS2:LOG:%c:%s:", level_char[level & 3], tag);
    if (n < 0) {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    int m = lv_vsnprintf(line + n, sizeof line - (size_t)n, fmt, ap);
    va_end(ap);
    size_t len = (size_t)n + (m < 0 ? 0u : (size_t)m);
    if (len >= sizeof line) {
        len = sizeof line - 1;
    }
    if (level == LOG_ERROR) {
        errors++;
    }
    emit(line, len);
}

void log_event(const char *fmt, ...)
{
    char line[LOG_LINE_MAX];
    va_list ap;
    va_start(ap, fmt);
    int m = lv_vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (m < 0) {
        return;
    }
    size_t len = (size_t)m < sizeof line ? (size_t)m : sizeof line - 1;
    emit(line, len);
}

void log_write_raw(const char *s)
{
    take();
    uart_puts(s);
    give();
}

size_t log_snapshot(char *buf, size_t size)
{
    if (size == 0) {
        return 0;
    }
    take();
    uint32_t avail = head < LOG_RING_SIZE ? head : LOG_RING_SIZE;
    uint32_t want = avail < size - 1 ? avail : (uint32_t)(size - 1);
    uint32_t start = head - want;
    /* Start on a line boundary when the ring has wrapped. */
    if (head > LOG_RING_SIZE || want < avail) {
        while (want > 0 && ring[start % LOG_RING_SIZE] != '\n') {
            start++;
            want--;
        }
        if (want > 0) {
            start++;
            want--;
        }
    }
    for (uint32_t i = 0; i < want; i++) {
        buf[i] = ring[(start + i) % LOG_RING_SIZE];
    }
    buf[want] = '\0';
    give();
    return want;
}

uint32_t log_line_count(void)
{
    return lines;
}

uint32_t log_error_count(void)
{
    return errors;
}
