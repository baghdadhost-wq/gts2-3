/*
 * UI task: LVGL port (display, touch, key), screen manager and the power
 * policy for the display.
 *
 * Power: the task only wakes for input, a pending LVGL timer, the 1 Hz tick
 * of a live screen, or the next minute on the watch face. The panel TE
 * interrupt (60 Hz) is unmasked only while a frame waits to be sent, and
 * touch/key are interrupt driven, so an idle watch face wakes the CPU about
 * once a minute. After the screen timeout the panel is switched off and the
 * task blocks until the key or a touch wakes it.
 */
#include "ui.h"

#include <string.h>

#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"

#include "board.h"
#include "display.h"
#include "gpio.h"
#include "key.h"
#include "regs.h"
#include "touch.h"

#include "../i18n.h"
#include "../log.h"
#include "../rtos_hooks.h"
#include "../settings.h"
#include "../update.h"
#include "../sys_task.h"
#include "../wallclock.h"

#define FB_ADDR       DISPLAY_FB_ADDR                 /* PSRAM 0x60100000 */
#define FB_BYTES      (DISPLAY_W * DISPLAY_H * 2u)
#define TE_EXTI_LINE  11u
#define MAX_ITEMS     24

static TaskHandle_t ui_handle;
static QueueHandle_t cmd_queue;
static lv_display_t *disp;
static lv_indev_t *touch_indev;

static volatile int display_on_flag;
static volatile uint32_t frames;
static int frame_log;           /* console "ui framelog 1": print GTS2:UI:FRAME:<n> per frame */
static uint64_t last_activity_ms;
static uint64_t key_check_at;
static int ignore_touch_until_up;
static touch_event_t last_touch_event;

static screen_id_t current = SCR_WATCHFACE;
static const screen_def_t *const screens[SCR_COUNT] = {
    [SCR_WATCHFACE] = &screen_watchface,
    [SCR_LAUNCHER] = &screen_launcher,
    [SCR_SETTINGS] = &screen_settings,
    [SCR_SENSORS] = &screen_sensors,
    [SCR_BATTERY] = &screen_battery,
    [SCR_ABOUT] = &screen_about,
    [SCR_DEVELOPER] = &screen_developer,
    [SCR_DEV_SYSINFO] = &screen_dev_sysinfo,
    [SCR_DEV_LOGS] = &screen_dev_logs,
    [SCR_DEV_DISPLAY] = &screen_dev_display,
    [SCR_DEV_TOUCH] = &screen_dev_touch,
    [SCR_DEV_MONITOR] = &screen_dev_monitor,
    [SCR_DEV_APPS] = &screen_dev_apps,
    [SCR_TEXT_TEST] = &screen_text_test,
    [SCR_APP] = &screen_app,
};

static struct {
    lv_obj_t *obj;
    const char *id;
} items[MAX_ITEMS];
static int item_count;

/* ------------------------------------------------------------ notifications */

void ui_notify(uint32_t bits)
{
    if (ui_handle) {
        xTaskNotifyIndexed(ui_handle, 0, bits, eSetBits);
    }
}

void ui_notify_from_isr(uint32_t bits)
{
    if (ui_handle) {
        BaseType_t woken = pdFALSE;
        xTaskNotifyIndexedFromISR(ui_handle, 0, bits, eSetBits, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

int ui_command_sync(ui_cmd_t *cmd)
{
    cmd->reply_to = xTaskGetCurrentTaskHandle();
    ulTaskNotifyTakeIndexed(1, pdTRUE, 0);
    if (ui_command(cmd) != 0) {
        return -1;
    }
    return ulTaskNotifyTakeIndexed(1, pdTRUE, pdMS_TO_TICKS(2000)) ? 0 : -2;
}

int ui_command(const ui_cmd_t *cmd)
{
    if (!cmd_queue || xQueueSend(cmd_queue, cmd, pdMS_TO_TICKS(100)) != pdTRUE) {
        return -1;
    }
    ui_notify(UI_EVT_COMMAND);
    return 0;
}

/* Interrupt hooks from the shared drivers. */
void touch_irq_hook(void)
{
    ui_notify_from_isr(UI_EVT_TOUCH);
}

void key_irq_hook(void)
{
    ui_notify_from_isr(UI_EVT_KEY);
}

void display_refresh_done_hook(void)
{
    if (ui_handle) {
        BaseType_t woken = pdFALSE;
        vTaskNotifyGiveIndexedFromISR(ui_handle, 1, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

int ui_display_is_on(void)
{
    return display_on_flag;
}

uint32_t ui_frames(void)
{
    return frames;
}

/* ------------------------------------------------------------ display port */

static void te_irq(int enable)
{
    if (enable) {
        EXTI_PR1 = 1u << TE_EXTI_LINE;          /* drop a stale edge: start on a fresh TE */
        EXTI_IMR1 |= 1u << TE_EXTI_LINE;
    } else {
        EXTI_IMR1 &= ~(1u << TE_EXTI_LINE);
    }
}

static void flush_cb(lv_display_t *d, const lv_area_t *area, uint8_t *px)
{
    (void)area;
    (void)px;
    if (lv_display_flush_is_last(d) && display_on_flag) {
        ulTaskNotifyTakeIndexed(1, pdTRUE, 0);
        te_irq(1);
        display_flush();
        /* One frame is 16.7 ms at 60 Hz; allow a few. */
        if (ulTaskNotifyTakeIndexed(1, pdTRUE, pdMS_TO_TICKS(200)) == 0) {
            LOGW("ui", "frame %u not sent (no TE or no end-of-refresh)", (unsigned)frames);
        } else {
            frames++;
            if (frame_log) {
                log_event("GTS2:UI:FRAME:%u", (unsigned)frames);
            }
        }
        te_irq(0);
    }
    lv_display_flush_ready(d);
}

static void touch_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    static touch_point_t p;
    static lv_indev_state_t state = LV_INDEV_STATE_RELEASED;
    touch_event_t ev = touch_poll(&p);
    if (ev == TOUCH_DOWN || ev == TOUCH_MOVE) {
        state = LV_INDEV_STATE_PRESSED;
        last_activity_ms = uptime_ms();
        log_event("GTS2:TOUCH:%s %u,%u", ev == TOUCH_DOWN ? "DOWN" : "MOVE", p.x, p.y);
    } else if (ev == TOUCH_UP) {
        state = LV_INDEV_STATE_RELEASED;
        last_activity_ms = uptime_ms();
        log_event("GTS2:TOUCH:UP");
    }
    last_touch_event = ev;
    if (ignore_touch_until_up) {
        /* The touch that woke the screen must not also click something. */
        if (state == LV_INDEV_STATE_RELEASED) {
            ignore_touch_until_up = 0;
        }
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }
    data->point.x = (int32_t)p.x;
    data->point.y = (int32_t)p.y;
    data->state = state;
}

static uint32_t tick_cb(void)
{
    return (uint32_t)uptime_ms();
}

static void lv_log_cb(lv_log_level_t level, const char *buf)
{
    (void)level;
    /* buf ends with a newline */
    char line[120];
    size_t n = strlen(buf);
    if (n >= sizeof line) {
        n = sizeof line - 1;
    }
    memcpy(line, buf, n);
    line[n] = '\0';
    if (n && line[n - 1] == '\n') {
        line[n - 1] = '\0';
    }
    LOGW("lvgl", "%s", line);
}

/* ------------------------------------------------------------ screen manager */

void ui_item(lv_obj_t *obj, const char *id)
{
    if (item_count < MAX_ITEMS) {
        items[item_count].obj = obj;
        items[item_count].id = id;
        item_count++;
    }
}

void ui_click_log(const char *id)
{
    last_activity_ms = uptime_ms();
    log_event("GTS2:UI:CLICK:%s", id);
}

static void print_items(void)
{
    lv_obj_update_layout(lv_screen_active());
    for (int i = 0; i < item_count; i++) {
        lv_area_t a;
        lv_obj_get_coords(items[i].obj, &a);
        int x = (a.x1 + a.x2) / 2, y = (a.y1 + a.y2) / 2;
        int visible = x >= 0 && x < (int)DISPLAY_W && y >= 0 && y < (int)DISPLAY_H;
        log_event("GTS2:UI:ITEM:%s:%d,%d%s", items[i].id, x, y, visible ? "" : " offscreen");
    }
}

screen_id_t ui_current(void)
{
    return current;
}

void ui_goto(screen_id_t id)
{
    if ((unsigned)id >= SCR_COUNT || !screens[id]) {
        return;
    }
    if (id != current && screens[current]->leave) {
        screens[current]->leave();              /* not on a rebuild of the same screen */
    }
    lv_obj_t *old = lv_screen_active();
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(scr, lv_color_white(), 0);
    lv_obj_set_scrollable(scr, false);
    ui_apply_direction(scr);
    item_count = 0;
    current = id;
    screens[id]->build(scr);
    lv_screen_load(scr);
    if (old && old != scr) {
        lv_obj_delete(old);
    }
    log_event("GTS2:UI:SCREEN:%s", screens[id]->name);
    print_items();
}

static void go_back(void)
{
    if (current == SCR_WATCHFACE) {
        return;
    }
    ui_goto(screens[current]->parent);
}

/* ------------------------------------------------------------ display power */

static void screen_off(void)
{
    if (!display_on_flag) {
        return;
    }
    display_on_flag = 0;
    te_irq(0);
    display_off();
    log_event("GTS2:OS:DISPLAY:OFF");
}

static void screen_on(void)
{
    if (display_on_flag) {
        return;
    }
    int rc = display_init((uint16_t *)FB_ADDR);
    te_irq(0);                                   /* display_init unmasks it */
    display_on((uint8_t)settings_get(SET_BRIGHTNESS));
    display_on_flag = 1;
    last_activity_ms = uptime_ms();
    ui_goto(SCR_WATCHFACE);                      /* wake up on the watch face (rebuilt: the time moved on) */
    log_event("GTS2:OS:DISPLAY:ON rc=%d", rc);
    sys_task_poll_now();                         /* fresh battery value, 10 s period again */
}

static void settings_changed(setting_key_t key, int32_t value)
{
    (void)value;
    if (key == SET_LANGUAGE || key == SET_DEV_MODE) {
        ui_notify(UI_EVT_SETTINGS);
    } else if (key == SET_BRIGHTNESS) {
        ui_notify(UI_EVT_BRIGHT);
    }
}

/* ------------------------------------------------------------ commands */

static void handle_command(const ui_cmd_t *c)
{
    switch (c->type) {
    case UI_CMD_GOTO:
        if (!display_on_flag) {
            screen_on();
        }
        ui_goto((screen_id_t)c->arg);
        break;
    case UI_CMD_TEXT: {
        extern void text_test_set(const char *utf8);
        text_test_set(c->text);
        if (!display_on_flag) {
            screen_on();
        }
        ui_goto(SCR_TEXT_TEST);
        break;
    }
    case UI_CMD_KEY:
        if (!display_on_flag) {
            screen_on();
        } else {
            last_activity_ms = uptime_ms();
            go_back();
        }
        break;
    case UI_CMD_WAKE:
        screen_on();
        break;
    case UI_CMD_SLEEP:
        screen_off();
        break;
    case UI_CMD_ITEMS:
        print_items();
        break;
    case UI_CMD_FRAMELOG:
        frame_log = c->arg != 0;
        break;
    case UI_CMD_APP: {
        extern int sdk_open_app(int index);
        if (!display_on_flag) {
            screen_on();
        }
        if (sdk_open_app(c->arg) == 0) {
            ui_goto(SCR_APP);
        }
        break;
    }
    }
}

/* ------------------------------------------------------------ task */

static void handle_key(void)
{
    key_event_t k = key_poll();
    if (k == KEY_EVT_DOWN) {
        log_event("GTS2:KEY:0:DOWN");
        if (!display_on_flag) {
            screen_on();
        } else {
            last_activity_ms = uptime_ms();
            go_back();
        }
    } else if (k == KEY_EVT_UP) {
        log_event("GTS2:KEY:0:UP");
    }
}

void ui_task(void *arg)
{
    (void)arg;
    ui_handle = xTaskGetCurrentTaskHandle();
    cmd_queue = xQueueCreate(4, sizeof(ui_cmd_t));

    /* Display, touch, key. Interrupts that wake this task run at a priority
     * the kernel allows (set before they are enabled). */
    rtos_irq_priority(IRQ_EXTI1, IRQ_PRIO_DRIVER);
    rtos_irq_priority(IRQ_EXTI15_10, IRQ_PRIO_DRIVER);
    rtos_irq_priority(IRQ_DSI, IRQ_PRIO_DRIVER);

    int rc = display_init((uint16_t *)FB_ADDR);
    int32_t id = display_read_id();
    te_irq(0);
    log_event("GTS2:OS:DISPLAY:INIT rc=%d id=%06X", rc, (unsigned)id);
    uint16_t vendor = 0;
    int trc = touch_init(&vendor);
    log_event("GTS2:OS:TOUCH:INIT rc=%d vendor=%04X", trc, vendor);
    key_init();

    lv_init();
    lv_tick_set_cb(tick_cb);
    lv_log_register_print_cb(lv_log_cb);

    disp = lv_display_create(DISPLAY_W, DISPLAY_H);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(disp, (void *)FB_ADDR, NULL, FB_BYTES, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(disp, flush_cb);
    ui_accent = lv_color_hex(0x26C6DA);
    lv_theme_t *th = lv_theme_default_init(disp, ui_accent, lv_palette_main(LV_PALETTE_ORANGE),
                                           true, &gts2_font_26);
    lv_display_set_theme(disp, th);

    touch_indev = lv_indev_create();
    lv_indev_set_type(touch_indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(touch_indev, touch_read_cb);
    lv_indev_set_mode(touch_indev, LV_INDEV_MODE_EVENT);

    settings_add_listener(settings_changed);

    display_on((uint8_t)settings_get(SET_BRIGHTNESS));
    display_on_flag = 1;
    last_activity_ms = uptime_ms();
    ui_goto(SCR_WATCHFACE);
    log_event("GTS2:OS:UI:READY");
    sys_task_poll_now();

    uint64_t next_tick = uptime_ms() + 1000u;
    for (;;) {
        uint32_t wait_ms;
        if (display_on_flag) {
            uint32_t lv_wait = lv_timer_handler();
            uint64_t now = uptime_ms();
            wait_ms = lv_wait;
            if (screens[current]->tick) {
                if (now >= next_tick) {
                    screens[current]->tick();
                    next_tick = now + 1000u;
                    lv_wait = lv_timer_handler();
                    if (lv_wait < wait_ms) {
                        wait_ms = lv_wait;
                    }
                }
                uint32_t to_tick = next_tick > now ? (uint32_t)(next_tick - now) : 0;
                if (to_tick < wait_ms) {
                    wait_ms = to_tick;
                }
            }
            uint32_t timeout_ms = (uint32_t)settings_get(SET_SCREEN_TIMEOUT) * 1000u;
            uint64_t off_at = last_activity_ms + timeout_ms;
            if (now >= off_at) {
                screen_off();
                continue;
            }
            if (off_at - now < wait_ms) {
                wait_ms = (uint32_t)(off_at - now);
            }
            if (key_check_at && key_check_at > now && key_check_at - now < wait_ms) {
                wait_ms = (uint32_t)(key_check_at - now);
            }
        } else {
            wait_ms = key_check_at ? KEY_DEBOUNCE_MS + 5u : LV_NO_TIMER_READY;
        }

        uint32_t bits = 0;
        TickType_t ticks = wait_ms == LV_NO_TIMER_READY ? portMAX_DELAY : pdMS_TO_TICKS(wait_ms);
        xTaskNotifyWaitIndexed(0, 0, 0xFFFFFFFFu, &bits, ticks);
        uint64_t now = uptime_ms();

        if (bits & UI_EVT_KEY) {
            key_check_at = now + KEY_DEBOUNCE_MS + 5u;
        }
        if (key_check_at && now >= key_check_at) {
            key_check_at = 0;
            handle_key();
        }
        if (bits & UI_EVT_TOUCH) {
            if (!display_on_flag) {
                touch_point_t p;
                (void)touch_poll(&p);            /* consume the report that woke us */
                ignore_touch_until_up = p.touching;
                screen_on();
            } else {
                /* One report per read; drain what the controller queued. */
                for (int n = 0; n < 16; n++) {
                    lv_indev_read(touch_indev);
                    if (last_touch_event == TOUCH_NONE) {
                        break;
                    }
                }
            }
        }
        if (bits & UI_EVT_COMMAND) {
            ui_cmd_t c;
            while (xQueueReceive(cmd_queue, &c, 0) == pdTRUE) {
                handle_command(&c);
                if (c.reply_to) {
                    /* Render the new screen first, so "OK" means "shown". */
                    lv_timer_handler();
                    xTaskNotifyGiveIndexed((TaskHandle_t)c.reply_to, 1);
                }
            }
        }
        if (bits & UI_EVT_PING) {
            update_ui_alive();
        }
        if ((bits & UI_EVT_BRIGHT) && display_on_flag) {
            /* DCS 0x51 (brightness), as in display_on(); DSI is used by this task only. */
            dsi_short_write(0x15, 0x51, (uint8_t)settings_get(SET_BRIGHTNESS));
        }
        if ((bits & UI_EVT_SETTINGS) && display_on_flag) {
            ui_goto(current);                    /* rebuild: language or direction may differ */
        }
        if (display_on_flag && screens[current]->on_event) {
            uint32_t data_bits = bits & (UI_EVT_SYSDATA | UI_EVT_SENSORS | UI_EVT_BT);
            if (data_bits) {
                screens[current]->on_event(data_bits);
            }
        }
    }
}
