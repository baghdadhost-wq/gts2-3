#include "settings.h"

#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"

typedef struct {
    const char *name;
    int32_t def, min, max;
} setting_def_t;

static const setting_def_t defs[SET_KEY_COUNT] = {
    [SET_LANGUAGE]       = { "language",       LANG_AR, 0,  1   },
    [SET_BRIGHTNESS]     = { "brightness",     192,     16, 255 },
    [SET_SCREEN_TIMEOUT] = { "screen_timeout", 15,      5,  120 },
    [SET_DEV_MODE]       = { "dev_mode",       0,       0,  1   },
    [SET_TIME_24H]       = { "time_24h",       1,       0,  1   },
    [SET_BLUETOOTH]      = { "bluetooth",      1,       0,  1   },
};

#define MAX_LISTENERS 6

static int32_t values[SET_KEY_COUNT];
static int dirty;
static settings_listener_t listeners[MAX_LISTENERS];
static SemaphoreHandle_t lock;

static int valid_key(int key)
{
    return key > 0 && key < SET_KEY_COUNT && defs[key].name != 0;
}

static int32_t clamp(int key, int32_t v)
{
    if (v < defs[key].min) {
        return defs[key].min;
    }
    if (v > defs[key].max) {
        return defs[key].max;
    }
    return v;
}

void settings_init(void)
{
    if (!lock) {
        lock = xSemaphoreCreateMutex();
    }
    for (int k = 1; k < SET_KEY_COUNT; k++) {
        values[k] = defs[k].def;
    }
    dirty = 0;
    (void)settings_load();               /* keeps the defaults on failure */
}

int32_t settings_get(setting_key_t key)
{
    return valid_key(key) ? values[key] : 0;
}

int32_t settings_set(setting_key_t key, int32_t value)
{
    if (!valid_key(key)) {
        return 0;
    }
    value = clamp(key, value);
    int changed = 0;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (values[key] != value) {
        values[key] = value;
        dirty = 1;
        changed = 1;
    }
    xSemaphoreGive(lock);
    if (changed) {
        for (int i = 0; i < MAX_LISTENERS; i++) {
            if (listeners[i]) {
                listeners[i](key, value);
            }
        }
    }
    return value;
}

const char *settings_name(setting_key_t key)
{
    return valid_key(key) ? defs[key].name : "?";
}

int settings_find(const char *name)
{
    for (int k = 1; k < SET_KEY_COUNT; k++) {
        if (defs[k].name && strcmp(defs[k].name, name) == 0) {
            return k;
        }
    }
    return -1;
}

void settings_add_listener(settings_listener_t fn)
{
    for (int i = 0; i < MAX_LISTENERS; i++) {
        if (!listeners[i]) {
            listeners[i] = fn;
            return;
        }
    }
}

int settings_dirty(void)
{
    return dirty;
}

void settings_mark_clean(void);
void settings_mark_clean(void)
{
    dirty = 0;
}

int settings_serialize(uint8_t *buf, int size)
{
    int n = 0;
    xSemaphoreTake(lock, portMAX_DELAY);
    for (int k = 1; k < SET_KEY_COUNT && n + 5 <= size; k++) {
        uint32_t v = (uint32_t)values[k];
        buf[n++] = (uint8_t)k;
        buf[n++] = (uint8_t)v;
        buf[n++] = (uint8_t)(v >> 8);
        buf[n++] = (uint8_t)(v >> 16);
        buf[n++] = (uint8_t)(v >> 24);
    }
    xSemaphoreGive(lock);
    return n;
}

int settings_deserialize(const uint8_t *buf, int len)
{
    int applied = 0;
    xSemaphoreTake(lock, portMAX_DELAY);
    for (int i = 0; i + 5 <= len; i += 5) {
        int k = buf[i];
        int32_t v = (int32_t)((uint32_t)buf[i + 1] | ((uint32_t)buf[i + 2] << 8) |
                              ((uint32_t)buf[i + 3] << 16) | ((uint32_t)buf[i + 4] << 24));
        if (valid_key(k)) {                /* unknown keys from newer versions are skipped */
            values[k] = clamp(k, v);
            applied++;
        }
    }
    xSemaphoreGive(lock);
    return applied;
}

/* Without a storage backend (storage.c) settings live in RAM only. */
__attribute__((weak)) int settings_save(void)
{
    return -1;
}

__attribute__((weak)) int settings_load(void)
{
    return -1;
}
