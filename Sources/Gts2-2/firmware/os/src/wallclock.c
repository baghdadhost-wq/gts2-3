#include "wallclock.h"

#include "timebase.h"

/* Default: 2026-01-01 00:00:00, until the phone or the console sets it. */
#define DEFAULT_TIME 1767225600u

static uint32_t base_seconds = DEFAULT_TIME;
static uint64_t base_ms;
static uint64_t acc_ticks;
static uint32_t last_ticks;

/* time_ticks() wraps after 36 h; accumulate it into 64 bits. Must run at
 * least once per 36 h: the watch face asks for the time every minute. */
uint64_t uptime_ms(void)
{
    uint32_t primask;
    __asm volatile ("mrs %0, primask\n cpsid i" : "=r" (primask) :: "memory");
    uint32_t t = time_ticks();
    acc_ticks += (uint32_t)(t - last_ticks);
    last_ticks = t;
    uint64_t ticks = acc_ticks;
    __asm volatile ("msr primask, %0" :: "r" (primask) : "memory");
    return ticks * 1000u / timebase_hz();
}

void wallclock_set(uint32_t unix_seconds)
{
    base_ms = uptime_ms();
    base_seconds = unix_seconds;
}

uint32_t wallclock_now(void)
{
    return base_seconds + (uint32_t)((uptime_ms() - base_ms) / 1000u);
}

uint32_t wallclock_ms_to_next_minute(void)
{
    uint64_t elapsed_ms = uptime_ms() - base_ms;
    uint32_t now_ms_in_min = (uint32_t)(((uint64_t)(base_seconds % 60u) * 1000u + elapsed_ms) % 60000u);
    return 60000u - now_ms_in_min;
}

/* Days since 1970-01-01 to civil date (Howard Hinnant's algorithm). */
static void civil_from_days(int32_t z, int *y, int *m, int *d)
{
    z += 719468;
    int32_t era = (z >= 0 ? z : z - 146096) / 146097;
    uint32_t doe = (uint32_t)(z - era * 146097);
    uint32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int32_t yy = (int32_t)yoe + era * 400;
    uint32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    uint32_t mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)(yy + (*m <= 2));
}

static int32_t days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    int32_t era = (y >= 0 ? y : y - 399) / 400;
    uint32_t yoe = (uint32_t)(y - era * 400);
    uint32_t doy = (uint32_t)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    uint32_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int32_t)doe - 719468;
}

void wallclock_split(uint32_t t, datetime_t *out)
{
    int32_t days = (int32_t)(t / 86400u);
    uint32_t rem = t % 86400u;
    civil_from_days(days, &out->year, &out->month, &out->day);
    out->hour = (int)(rem / 3600u);
    out->min = (int)(rem / 60u % 60u);
    out->sec = (int)(rem % 60u);
    out->wday = (int)((days + 4) % 7);          /* 1970-01-01 was a Thursday */
}

static int num(const char **p, int digits, int *out)
{
    int v = 0;
    for (int i = 0; i < digits; i++) {
        char c = (*p)[i];
        if (c < '0' || c > '9') {
            return -1;
        }
        v = v * 10 + (c - '0');
    }
    *p += digits;
    *out = v;
    return 0;
}

static int expect(const char **p, char c)
{
    if (**p != c) {
        return -1;
    }
    (*p)++;
    return 0;
}

int wallclock_parse(const char *s, uint32_t *out)
{
    int y, mo, d, h, mi, sec = 0;
    const char *p = s;
    if (num(&p, 4, &y) || expect(&p, '-') || num(&p, 2, &mo) || expect(&p, '-') ||
        num(&p, 2, &d) || expect(&p, ' ') || num(&p, 2, &h) || expect(&p, ':') ||
        num(&p, 2, &mi)) {
        return -1;
    }
    if (*p == ':' && (p++, num(&p, 2, &sec))) {
        return -1;
    }
    if (y < 1970 || y > 2105 || mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || sec > 59) {
        return -1;
    }
    *out = (uint32_t)days_from_civil(y, mo, d) * 86400u + (uint32_t)(h * 3600 + mi * 60 + sec);
    return 0;
}
