/* User interface strings in Arabic and English. */
#ifndef GTS2_OS_I18N_H
#define GTS2_OS_I18N_H

#include <stdint.h>

typedef enum {
    STR_APPS,
    STR_SETTINGS,
    STR_SENSORS,
    STR_BATTERY,
    STR_ABOUT,
    STR_DEVELOPER,
    STR_LANGUAGE,
    STR_LANGUAGE_VALUE,
    STR_BRIGHTNESS,
    STR_SCREEN_TIMEOUT,
    STR_SECONDS,
    STR_DEV_MODE,
    STR_LEVEL,
    STR_VOLTAGE,
    STR_CHARGING,
    STR_NOT_CHARGING,
    STR_UNKNOWN,
    STR_ACCEL,
    STR_GYRO,
    STR_PRESSURE,
    STR_TEMPERATURE,
    STR_SYSTEM_INFO,
    STR_LOGS,
    STR_DISPLAY_TEST,
    STR_TOUCH_TEST,
    STR_SENSOR_TEST,
    STR_MONITOR,
    STR_BLUETOOTH,
    STR_UPDATE,
    STR_VERSION,
    STR_FREE_MEMORY,
    STR_CPU_LOAD,
    STR_UPTIME,
    STR_ON,
    STR_OFF,
    STR_APP_ASKS,
    STR_PERM_SENSORS,
    STR_PERM_SETTINGS,
    STR_PERM_BATTERY,
    STR_ALLOW,
    STR_DENY,
    STR_COUNT
} str_id_t;

const char *tr(str_id_t id);
/* Day 0 = Sunday. Month 1..12. */
const char *tr_day(int wday);
const char *tr_month(int month);
int i18n_is_rtl(void);

#endif
