#include "console.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "stream_buffer.h"
#include "task.h"

#include "board.h"
#include "regs.h"
#include "lvgl.h"

#include "log.h"
#include "rtos_hooks.h"
#include "settings.h"
#include "sysinfo.h"
#include "ui/ui.h"
#include "wallclock.h"

#define MAX_COMMANDS 32
#define MAX_ARGS     8
#define LINE_MAX     160

#define USART_CR1_RE     (1u << 2)
#define USART_CR1_RXNEIE (1u << 5)
#define USART_ISR_RXNE   (1u << 5)
#define USART_ISR_ORE    (1u << 3)
#define USART_RDR(b)     REG32((b) + 0x24)
#define USART_ICR(b)     REG32((b) + 0x20)
#define IRQ_UART4        52u

static struct {
    const char *name, *help;
    console_fn_t fn;
} commands[MAX_COMMANDS];
static int command_count;
static const char *error_msg;
static StreamBufferHandle_t rx;

/* ------------------------------------------------------------ UART RX */

void UART4_IRQHandler(void)
{
    uint32_t isr = USART_ISR(BOARD_DEBUG_UART);
    if (isr & USART_ISR_ORE) {
        USART_ICR(BOARD_DEBUG_UART) = USART_ISR_ORE;
    }
    BaseType_t woken = pdFALSE;
    while (USART_ISR(BOARD_DEBUG_UART) & USART_ISR_RXNE) {
        uint8_t c = (uint8_t)USART_RDR(BOARD_DEBUG_UART);
        if (rx) {
            xStreamBufferSendFromISR(rx, &c, 1, &woken);
        }
    }
    portYIELD_FROM_ISR(woken);
}

/* ------------------------------------------------------------ output */

void console_reply(const char *fmt, ...)
{
    char line[200];
    int n = lv_snprintf(line, sizeof line, "GTS2:CON:");
    va_list ap;
    va_start(ap, fmt);
    lv_vsnprintf(line + n, sizeof line - (size_t)n, fmt, ap);
    va_end(ap);
    size_t len = strlen(line);
    if (len < sizeof line - 1) {
        line[len++] = '\n';
        line[len] = '\0';
    }
    log_write_raw(line);
}

void console_error(const char *msg)
{
    error_msg = msg;
}

void console_register(const char *name, const char *help, console_fn_t fn)
{
    if (command_count < MAX_COMMANDS) {
        commands[command_count].name = name;
        commands[command_count].help = help;
        commands[command_count].fn = fn;
        command_count++;
    }
}

void console_execute(char *line)
{
    char *argv[MAX_ARGS];
    int argc = 0;
    char *p = line;
    while (*p && argc < MAX_ARGS) {
        while (*p == ' ') {
            p++;
        }
        if (!*p) {
            break;
        }
        argv[argc++] = p;
        /* The last argument of "ui text" and "set" may contain spaces: a
         * leading quote takes the rest of the line. */
        if (*p == '"') {
            argv[argc - 1] = ++p;
            char *q = strrchr(p, '"');
            if (q) {
                *q = '\0';
            }
            break;
        }
        while (*p && *p != ' ') {
            p++;
        }
        if (*p) {
            *p++ = '\0';
        }
    }
    if (argc == 0) {
        return;
    }
    for (int i = 0; i < command_count; i++) {
        if (strcmp(commands[i].name, argv[0]) == 0) {
            error_msg = 0;
            int rc = commands[i].fn(argc, argv);
            if (rc == 0) {
                console_reply("OK");
            } else {
                console_reply("ERR %s", error_msg ? error_msg : "failed");
            }
            return;
        }
    }
    console_reply("ERR unknown command %s", argv[0]);
}

/* ------------------------------------------------------------ built-in commands */

static int cmd_help(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    for (int i = 0; i < command_count; i++) {
        console_reply("%s - %s", commands[i].name, commands[i].help);
    }
    return 0;
}

static int cmd_info(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    uint32_t uid[3];
    sysinfo_uid(uid);
    console_reply("os=%s version=%s", OS_NAME, OS_VERSION);
    console_reply("mcu=0x%03X rev=0x%04X uid=%08X%08X%08X", (unsigned)sysinfo_mcu_devid(),
                  (unsigned)sysinfo_mcu_revid(), (unsigned)uid[2], (unsigned)uid[1], (unsigned)uid[0]);
    console_reply("display=%s screen=%d", ui_display_is_on() ? "on" : "off", (int)ui_current());
    return 0;
}

static int cmd_stats(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    sysinfo_t si;
    sysinfo_sample(&si);
    console_reply("uptime_ms=%u window_ms=%u load_permille=%u sleeps=%u", (unsigned)si.uptime_ms,
                  (unsigned)si.window_ms, (unsigned)si.cpu_load_permille, (unsigned)si.sleeps);
    console_reply("rtos_ticks=%u tick_hz=%u", (unsigned)xTaskGetTickCount(), (unsigned)configTICK_RATE_HZ);
    console_reply("heap_free=%u heap_min=%u heap_total=%u", (unsigned)si.heap_free,
                  (unsigned)si.heap_min_free, (unsigned)si.heap_total);
    console_reply("lv_free=%u lv_total=%u lv_used=%u%% lv_frag=%u%% tasks=%u frames=%u",
                  (unsigned)si.lv_free, (unsigned)si.lv_total, (unsigned)si.lv_used_pct,
                  (unsigned)si.lv_frag_pct, (unsigned)si.tasks, (unsigned)ui_frames());
    return 0;
}

static int cmd_ps(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    static char buf[600];
    sysinfo_tasks(buf, sizeof buf);
    char *line = buf;
    for (char *p = buf; *p; p++) {
        if (*p == '\n') {
            *p = '\0';
            console_reply("%s", line);
            line = p + 1;
        }
    }
    return 0;
}

static int cmd_log(int argc, char **argv)
{
    static char buf[2048];
    size_t want = argc > 1 ? (size_t)atoi(argv[1]) : 1024u;
    if (want == 0 || want >= sizeof buf) {
        want = sizeof buf - 1;
    }
    log_snapshot(buf, want + 1);
    char *line = buf;
    for (char *p = buf; *p; p++) {
        if (*p == '\n') {
            *p = '\0';
            /* Re-printed lines are prefixed so a test never mistakes them for new events. */
            console_reply("| %s", line);
            line = p + 1;
        }
    }
    return 0;
}

static int cmd_get(int argc, char **argv)
{
    for (int k = 1; k < SET_KEY_COUNT; k++) {
        if (argc < 2 || strcmp(argv[1], settings_name((setting_key_t)k)) == 0) {
            console_reply("%s=%d", settings_name((setting_key_t)k), (int)settings_get((setting_key_t)k));
        }
    }
    return 0;
}

static int cmd_set(int argc, char **argv)
{
    if (argc < 3) {
        console_error("usage: set <name> <value>");
        return -1;
    }
    int k = settings_find(argv[1]);
    if (k < 0) {
        console_error("unknown setting");
        return -1;
    }
    int32_t v = settings_set((setting_key_t)k, atoi(argv[2]));
    console_reply("%s=%d", argv[1], (int)v);
    if (settings_save() != 0) {
        console_reply("not saved (no storage)");
    }
    return 0;
}

static int cmd_time(int argc, char **argv)
{
    if (argc >= 3) {
        char buf[32];
        lv_snprintf(buf, sizeof buf, "%s %s", argv[1], argv[2]);
        uint32_t t;
        if (wallclock_parse(buf, &t) != 0) {
            console_error("format: time YYYY-MM-DD HH:MM[:SS]");
            return -1;
        }
        wallclock_set(t);
        ui_notify(UI_EVT_SYSDATA);              /* the watch face redraws and re-arms its minute timer */
    }
    datetime_t d;
    wallclock_split(wallclock_now(), &d);
    console_reply("time=%04d-%02d-%02d %02d:%02d:%02d wday=%d", d.year, d.month, d.day, d.hour, d.min,
                  d.sec, d.wday);
    return 0;
}

static const char *const screen_names[] = {
    "watchface", "launcher", "settings", "sensors", "battery", "about", "developer",
    "dev_sysinfo", "dev_logs", "dev_display", "dev_touch", "dev_monitor", "dev_apps", "text_test",
};

static int cmd_ui(int argc, char **argv)
{
    ui_cmd_t c;
    memset(&c, 0, sizeof c);
    if (argc >= 3 && strcmp(argv[1], "goto") == 0) {
        for (unsigned i = 0; i < sizeof screen_names / sizeof screen_names[0]; i++) {
            if (strcmp(argv[2], screen_names[i]) == 0) {
                c.type = UI_CMD_GOTO;
                c.arg = (int32_t)i;
                return ui_command_sync(&c);
            }
        }
        console_error("unknown screen");
        return -1;
    }
    if (argc >= 3 && strcmp(argv[1], "text") == 0) {
        c.type = UI_CMD_TEXT;
        strncpy(c.text, argv[2], sizeof c.text - 1);
        return ui_command_sync(&c);
    }
    if (argc >= 3 && strcmp(argv[1], "texthex") == 0) {
        /* UTF-8 given as hex digits: safe over any serial tool. */
        c.type = UI_CMD_TEXT;
        size_t n = strlen(argv[2]) / 2;
        if (n >= sizeof c.text) {
            n = sizeof c.text - 1;
        }
        for (size_t i = 0; i < n; i++) {
            char h[3] = { argv[2][2 * i], argv[2][2 * i + 1], 0 };
            c.text[i] = (char)strtoul(h, NULL, 16);
        }
        return ui_command_sync(&c);
    }
    if (argc >= 2) {
        if (strcmp(argv[1], "key") == 0) {
            c.type = UI_CMD_KEY;
        } else if (strcmp(argv[1], "wake") == 0) {
            c.type = UI_CMD_WAKE;
        } else if (strcmp(argv[1], "sleep") == 0) {
            c.type = UI_CMD_SLEEP;
        } else if (strcmp(argv[1], "items") == 0) {
            c.type = UI_CMD_ITEMS;
        } else if (strcmp(argv[1], "framelog") == 0 && argc >= 3) {
            c.type = UI_CMD_FRAMELOG;
            c.arg = atoi(argv[2]);
        } else {
            console_error("usage: ui goto <screen> | text \"...\" | key | wake | sleep | items");
            return -1;
        }
        return ui_command_sync(&c);
    }
    console_error("usage: ui goto <screen> | text \"...\" | key | wake | sleep | items");
    return -1;
}

static int cmd_crash(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "clear") == 0) {
        crash_record_clear();
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "test") == 0) {
        /* Deliberate fault, to test the crash record (developer mode). */
        if (!settings_get(SET_DEV_MODE)) {
            console_error("developer mode is off");
            return -1;
        }
        configASSERT(0);
    }
    if (!crash_record_valid()) {
        console_reply("crash=none");
        return 0;
    }
    console_reply("crash=%s file=%s line=%u task=%s uptime_ms=%u count=%u", crash_record.what,
                  crash_record.file, (unsigned)crash_record.line, crash_record.task,
                  (unsigned)crash_record.uptime_ms, (unsigned)crash_record.count);
    return 0;
}

static int __attribute__((noreturn)) cmd_reboot(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    console_reply("rebooting");
    settings_save();
    vTaskDelay(pdMS_TO_TICKS(20));
    REG32(0xE000ED0Cu) = 0x05FA0004u;          /* SCB_AIRCR: SYSRESETREQ */
    for (;;) {
    }
}

void console_init(void)
{
    console_register("help", "list commands", cmd_help);
    console_register("info", "OS version and hardware IDs", cmd_info);
    console_register("stats", "CPU load, sleeps, memory", cmd_stats);
    console_register("ps", "tasks: name state prio stack_free cpu_permille", cmd_ps);
    console_register("log", "log [bytes]: recent system log", cmd_log);
    console_register("get", "get [name]: settings", cmd_get);
    console_register("set", "set <name> <value>", cmd_set);
    console_register("time", "time [YYYY-MM-DD HH:MM[:SS]]", cmd_time);
    console_register("ui", "ui goto <screen> | text \"...\" | key | wake | sleep | items | framelog 0|1 | texthex <utf8 hex>", cmd_ui);
    console_register("crash", "crash [clear|test]: last fatal error", cmd_crash);
    console_register("reboot", "save settings and reset", cmd_reboot);
}

void console_task(void *arg)
{
    (void)arg;
    rx = xStreamBufferCreate(256, 1);
    rtos_irq_priority(IRQ_UART4, IRQ_PRIO_DRIVER);
    USART_CR1(BOARD_DEBUG_UART) |= USART_CR1_RE | USART_CR1_RXNEIE;
    nvic_enable(IRQ_UART4);

    static char line[LINE_MAX];
    int len = 0;
    for (;;) {
        uint8_t c;
        if (xStreamBufferReceive(rx, &c, 1, portMAX_DELAY) != 1) {
            continue;
        }
        if (c == '\r' || c == '\n') {
            if (len > 0) {
                line[len] = '\0';
                console_execute(line);
                len = 0;
            }
        } else if (len < LINE_MAX - 1) {
            line[len++] = (char)c;
        }
    }
}
