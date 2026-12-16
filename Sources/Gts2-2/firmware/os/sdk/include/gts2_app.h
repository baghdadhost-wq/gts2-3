/*
 * GTS2-OS app SDK. Apps are C compiled to WebAssembly (wasm32) and run in a
 * sandbox on the watch: they reach the system only through these
 * functions. Build and package with firmware/os/sdk/Makefile.
 *
 * An app exports:
 *     void app_start(void);         called once when the app is opened
 *     void app_event(int id);       a button created with ui_button() was tapped
 *     void app_tick(void);          optional, once per second while shown
 *
 * Screen: 348 x 442 pixels, origin top-left. Each call must return quickly:
 * a call that runs longer than 250 ms is stopped.
 *
 * Permissions (declared in the package, granted by the user on first run):
 *     GTS2_PERM_SENSORS   sensor_read()
 *     GTS2_PERM_SETTINGS  setting_get()
 *     GTS2_PERM_BATTERY   battery_percent()
 * Calling a function without its permission stops the app.
 */
#ifndef GTS2_APP_H
#define GTS2_APP_H

#define GTS2_IMPORT(name) __attribute__((import_module("gts2"), import_name(#name)))
#define GTS2_EXPORT(name) __attribute__((export_name(#name)))

#define GTS2_PERM_SENSORS  1
#define GTS2_PERM_SETTINGS 2
#define GTS2_PERM_BATTERY  4

/* Sensor channels for sensor_read() */
enum {
    GTS2_ACCEL_X_MG, GTS2_ACCEL_Y_MG, GTS2_ACCEL_Z_MG,
    GTS2_GYRO_X_MDPS, GTS2_GYRO_Y_MDPS, GTS2_GYRO_Z_MDPS,
    GTS2_PRESSURE_PA_X10, GTS2_BARO_TEMP_CDEG,
    GTS2_MAG_X_NT, GTS2_MAG_Y_NT, GTS2_MAG_Z_NT,
    GTS2_SENSOR_SEQ,
};

GTS2_IMPORT(log)             void log(const char *text);
GTS2_IMPORT(ui_clear)        void ui_clear(void);
GTS2_IMPORT(ui_label)        int  ui_label(int x, int y, int width, const char *text);
GTS2_IMPORT(ui_button)       int  ui_button(int x, int y, int w, int h, const char *text);
GTS2_IMPORT(ui_set_text)     void ui_set_text(int id, const char *text);
GTS2_IMPORT(ui_set_color)    void ui_set_color(int id, int rgb);
GTS2_IMPORT(ui_set_font)     void ui_set_font(int id, int size);   /* 20, 26, 34 or 96 */
GTS2_IMPORT(time_now)        int  time_now(void);                  /* seconds since 1970 */
GTS2_IMPORT(language)        int  language(void);                  /* 0 Arabic, 1 English */
GTS2_IMPORT(sensor_read)     int  sensor_read(int channel);
GTS2_IMPORT(battery_percent) int  battery_percent(void);
GTS2_IMPORT(setting_get)     int  setting_get(const char *name);

/* Small helpers (no C library in the sandbox). */
static inline int gts2_itoa(int v, char *out)
{
    char tmp[12];
    int n = 0, neg = v < 0;
    unsigned u = neg ? 0u - (unsigned)v : (unsigned)v;
    do {
        tmp[n++] = (char)('0' + u % 10u);
        u /= 10u;
    } while (u);
    int k = 0;
    if (neg) {
        out[k++] = '-';
    }
    while (n) {
        out[k++] = tmp[--n];
    }
    out[k] = '\0';
    return k;
}

static inline char *gts2_cat(char *dst, const char *src)
{
    while (*dst) {
        dst++;
    }
    while ((*dst = *src++)) {
        dst++;
    }
    return dst;
}

#endif
