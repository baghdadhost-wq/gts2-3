/*
 * System log: a RAM ring buffer that the developer mode shows, mirrored on
 * the debug UART. Lines on the UART follow docs/TEST_CONTRACT.md:
 *     GTS2:LOG:<level>:<tag>:<text>
 * Event lines meant for automated tests use log_event() and are printed
 * verbatim, e.g. "GTS2:UI:SCREEN:settings".
 */
#ifndef GTS2_OS_LOG_H
#define GTS2_OS_LOG_H

#include <stddef.h>
#include <stdint.h>

typedef enum { LOG_ERROR = 0, LOG_WARN, LOG_INFO, LOG_DEBUG } log_level_t;

void log_init(void);
void log_printf(log_level_t level, const char *tag, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));
/* Test-protocol line, printed as given (no prefix), also kept in the ring. */
void log_event(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#define LOGE(tag, ...) log_printf(LOG_ERROR, tag, __VA_ARGS__)
#define LOGW(tag, ...) log_printf(LOG_WARN, tag, __VA_ARGS__)
#define LOGI(tag, ...) log_printf(LOG_INFO, tag, __VA_ARGS__)
#define LOGD(tag, ...) log_printf(LOG_DEBUG, tag, __VA_ARGS__)

/* Copy the newest log text (oldest line first) into buf, NUL-terminated.
 * Returns the number of characters copied. */
size_t log_snapshot(char *buf, size_t size);
uint32_t log_line_count(void);
uint32_t log_error_count(void);

/* Raw UART output under the log lock (console replies). */
void log_write_raw(const char *s);

#endif
