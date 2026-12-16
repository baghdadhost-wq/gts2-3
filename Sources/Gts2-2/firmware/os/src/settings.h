/*
 * Settings: a small key/value store with typed accessors.
 *
 * Every setting has a fixed numeric key, a default and limits, declared in
 * settings.c. New settings are added there; old saved data keeps working
 * because unknown keys are ignored and missing keys take their default.
 * Changes are kept in RAM and written to storage by settings_save()
 * (see storage.c); listeners are told about every change.
 */
#ifndef GTS2_OS_SETTINGS_H
#define GTS2_OS_SETTINGS_H

#include <stdint.h>

typedef enum {
    SET_LANGUAGE = 1,        /* 0 = Arabic, 1 = English */
    SET_BRIGHTNESS = 2,      /* panel brightness 16..255 */
    SET_SCREEN_TIMEOUT = 3,  /* seconds, 5..120 */
    SET_DEV_MODE = 4,        /* 0/1 */
    SET_TIME_24H = 5,        /* 0/1 */
    SET_BLUETOOTH = 6,       /* 0/1 */
    SET_KEY_COUNT
} setting_key_t;

#define LANG_AR 0
#define LANG_EN 1

typedef void (*settings_listener_t)(setting_key_t key, int32_t value);

void settings_init(void);                 /* defaults, then storage if available */
int32_t settings_get(setting_key_t key);
/* Clamped to the setting's limits. Returns the stored value. */
int32_t settings_set(setting_key_t key, int32_t value);
const char *settings_name(setting_key_t key);
int settings_find(const char *name);      /* key or -1 */
void settings_add_listener(settings_listener_t fn);

/* Persistence hooks (storage.c). Return 0 on success. */
int settings_save(void);
int settings_load(void);
int settings_dirty(void);

/* Serialised form: sequence of {u8 key, i32 value} records. */
int settings_serialize(uint8_t *buf, int size);
int settings_deserialize(const uint8_t *buf, int len);

#endif
