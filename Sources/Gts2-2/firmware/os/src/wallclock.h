/*
 * Time of day, kept in software from the LPTIM2 time base.
 *
 * NOTE(real hardware): the RTC peripheral is only a register stub in the
 * emulator, so the OS does not use it yet. On the watch the RTC (LSE) must
 * take over so the time survives Stop modes and resets.
 */
#ifndef GTS2_OS_WALLCLOCK_H
#define GTS2_OS_WALLCLOCK_H

#include <stdint.h>

typedef struct {
    int year, month, day;    /* month 1..12, day 1..31 */
    int hour, min, sec;
    int wday;                /* 0 = Sunday */
} datetime_t;

/* Milliseconds since boot, 64-bit (does not wrap). */
uint64_t uptime_ms(void);

void wallclock_set(uint32_t unix_seconds);
uint32_t wallclock_now(void);                /* seconds since 1970-01-01 UTC+offset */
void wallclock_split(uint32_t t, datetime_t *out);
/* Parses "YYYY-MM-DD HH:MM[:SS]"; returns 0 and the time, or -1. */
int wallclock_parse(const char *s, uint32_t *out);
uint32_t wallclock_ms_to_next_minute(void);

#endif
