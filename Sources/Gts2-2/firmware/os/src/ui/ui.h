/*
 * User interface task: owns LVGL, the display, touch and the key.
 * Every LVGL call happens in this task; other tasks talk to it with
 * ui_notify() (event bits) or ui_command() (queued requests).
 */
#ifndef GTS2_OS_UI_H
#define GTS2_OS_UI_H

#include <stdint.h>
#include "lvgl.h"

/* Event bits for ui_notify() */
#define UI_EVT_TOUCH    (1u << 0)
#define UI_EVT_KEY      (1u << 1)
#define UI_EVT_SYSDATA  (1u << 2)   /* battery / power data changed */
#define UI_EVT_SENSORS  (1u << 3)   /* new sensor sample */
#define UI_EVT_COMMAND  (1u << 4)   /* ui_command() queued something */
#define UI_EVT_SETTINGS (1u << 5)   /* a setting changed */
#define UI_EVT_BT       (1u << 6)   /* Bluetooth state changed */
#define UI_EVT_BRIGHT   (1u << 7)   /* brightness setting changed */
#define UI_EVT_PING     (1u << 8)   /* watchdog: show that the UI task answers */

typedef enum {
    SCR_WATCHFACE,
    SCR_LAUNCHER,
    SCR_SETTINGS,
    SCR_SENSORS,
    SCR_BATTERY,
    SCR_ABOUT,
    SCR_DEVELOPER,
    SCR_DEV_SYSINFO,
    SCR_DEV_LOGS,
    SCR_DEV_DISPLAY,
    SCR_DEV_TOUCH,
    SCR_DEV_MONITOR,
    SCR_DEV_APPS,
    SCR_TEXT_TEST,       /* console "ui text": one line of text, for rendering tests */
    SCR_APP,             /* an SDK application */
    SCR_COUNT
} screen_id_t;

typedef enum {
    UI_CMD_GOTO,         /* arg = screen_id_t */
    UI_CMD_TEXT,         /* text = UTF-8 line for SCR_TEXT_TEST */
    UI_CMD_KEY,          /* simulated key press (back) */
    UI_CMD_WAKE,
    UI_CMD_SLEEP,
    UI_CMD_ITEMS,        /* re-print the positions of the active screen's items */
    UI_CMD_APP,          /* arg = app index */
    UI_CMD_FRAMELOG,     /* arg = 0/1 */
} ui_cmd_type_t;

typedef struct {
    ui_cmd_type_t type;
    int32_t arg;
    char text[96];
    void *reply_to;          /* task to notify when done (ui_command_sync) */
} ui_cmd_t;

void ui_task(void *arg);
void ui_notify(uint32_t bits);
void ui_notify_from_isr(uint32_t bits);
int ui_command(const ui_cmd_t *cmd);      /* 0 = queued */
/* Queues the command and waits (up to 2 s) until the UI task has done it,
 * so whatever it prints comes before the caller's reply. */
int ui_command_sync(ui_cmd_t *cmd);
int ui_display_is_on(void);
uint32_t ui_frames(void);

/* ---- for screen implementations (ui_*.c) ---- */
typedef struct {
    const char *name;                     /* used in GTS2:UI:SCREEN:<name> */
    screen_id_t parent;                   /* where the key goes back to */
    void (*build)(lv_obj_t *scr);
    void (*tick)(void);                   /* 1 Hz while shown, may be NULL */
    void (*on_event)(uint32_t bits);      /* UI_EVT_* while shown, may be NULL */
    void (*leave)(void);                  /* before the screen is deleted, may be NULL */
} screen_def_t;

extern const screen_def_t screen_watchface, screen_launcher, screen_settings, screen_sensors,
    screen_battery, screen_about, screen_developer, screen_dev_sysinfo, screen_dev_logs,
    screen_dev_display, screen_dev_touch, screen_dev_monitor, screen_dev_apps, screen_text_test,
    screen_app;

void ui_goto(screen_id_t id);
screen_id_t ui_current(void);
/* Registers an object whose centre is printed as GTS2:UI:ITEM:<id>:<x>,<y>
 * after the screen is laid out (tests tap these points). */
void ui_item(lv_obj_t *obj, const char *id);
void ui_click_log(const char *id);

/* Common building blocks (ui_common.c) */
extern lv_color_t ui_accent;
lv_obj_t *ui_title(lv_obj_t *scr, const char *text);
lv_obj_t *ui_list(lv_obj_t *scr);                      /* scrolling column under the title */
lv_obj_t *ui_list_button(lv_obj_t *list, const char *text, const char *id, lv_event_cb_t cb, void *user);
lv_obj_t *ui_row(lv_obj_t *list, const char *label, const char *value);   /* returns value label */
void ui_set_text_fmt(lv_obj_t *label, const char *fmt, ...);
void ui_apply_direction(lv_obj_t *scr);

/* Data shared with the system task (sys_task.c). */
typedef struct {
    int valid;
    uint32_t soc_percent, vcell_mv;
    uint32_t pmic_status;             /* StatusA<<16 | StatusB<<8 | StatusC (raw) */
} sysdata_t;
void sysdata_get(sysdata_t *out);

#endif
