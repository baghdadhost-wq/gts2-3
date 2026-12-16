#include "bt.h"

#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "stream_buffer.h"
#include "task.h"
#include "lvgl.h"   /* lv_snprintf */

#include "board.h"
#include "regs.h"

#include "console.h"
#include "log.h"
#include "rtos_hooks.h"
#include "settings.h"
#include "ui/ui.h"

/* ---------------------------------------------------------------- USART2 */
#define BT_UART          USART2_BASE
#define USART_CR3(b)     REG32((b) + 0x08)
#define USART_RDR(b)     REG32((b) + 0x24)
#define USART_ICR(b)     REG32((b) + 0x20)
#define CR1_RE           (1u << 2)
#define CR1_RXNEIE       (1u << 5)
#define CR3_RTSE         (1u << 8)
#define CR3_CTSE         (1u << 9)
#define ISR_RXNE         (1u << 5)
#define ISR_ORE          (1u << 3)
#define ISR_TXE          (1u << 7)
#define IRQ_USART2       38u

/* ---------------------------------------------------------------- HCI */
#define H4_CMD           0x01
#define H4_EVT           0x04
#define EVT_CMD_COMPLETE 0x0E
#define EVT_CMD_STATUS   0x0F

#define OP_RESET              0x0C03
#define OP_READ_LOCAL_VERSION 0x1001
#define OP_READ_BD_ADDR       0x1009
#define OP_LE_READ_BUF_SIZE   0x2002
#define OP_LE_SET_ADV_PARAMS  0x2006
#define OP_LE_SET_ADV_DATA    0x2008
#define OP_LE_SET_ADV_ENABLE  0x200A

#define CMD_TIMEOUT_MS   500u

static StreamBufferHandle_t rx;
static SemaphoreHandle_t hci_lock;      /* one command at a time (bt task, console) */
static TaskHandle_t bt_handle;
static bt_info_t info;
static volatile int want_on = -1;
static uint8_t evt_buf[260];

static const char *const state_names[] = { "off", "starting", "ready", "advertising", "error" };

void USART2_IRQHandler(void)
{
    if (USART_ISR(BT_UART) & ISR_ORE) {
        USART_ICR(BT_UART) = ISR_ORE;
    }
    BaseType_t woken = pdFALSE;
    while (USART_ISR(BT_UART) & ISR_RXNE) {
        uint8_t c = (uint8_t)USART_RDR(BT_UART);
        if (rx) {
            xStreamBufferSendFromISR(rx, &c, 1, &woken);
        }
    }
    portYIELD_FROM_ISR(woken);
}

static void uart_setup(void)
{
    RCC_APB1ENR1 |= (1u << 17);                  /* USART2EN */
    USART_CR1(BT_UART) = 0;
    USART_BRR(BT_UART) = BOARD_SYSCLK_HZ / 115200u;
    USART_CR3(BT_UART) = CR3_RTSE | CR3_CTSE;    /* as the stock firmware (docs/HARDWARE.md) */
    USART_CR1(BT_UART) = USART_CR1_UE | USART_CR1_TE | CR1_RE | CR1_RXNEIE;
    rtos_irq_priority(IRQ_USART2, IRQ_PRIO_DRIVER);
    nvic_enable(IRQ_USART2);
}

static void uart_write(const uint8_t *p, int n)
{
    for (int i = 0; i < n; i++) {
        for (uint32_t t = 0; t < 200000u && !(USART_ISR(BT_UART) & ISR_TXE); t++) {
        }
        USART_TDR(BT_UART) = p[i];
    }
}

int hci_build_command(uint8_t *out, uint16_t opcode, const uint8_t *params, uint8_t len)
{
    out[0] = H4_CMD;
    out[1] = (uint8_t)opcode;
    out[2] = (uint8_t)(opcode >> 8);
    out[3] = len;
    if (len) {
        memcpy(&out[4], params, len);
    }
    return 4 + len;
}

int bt_build_adv_data(uint8_t *out, int max, const char *name)
{
    int n = 0;
    if (max < 3) {
        return 0;
    }
    out[n++] = 2;                                /* length */
    out[n++] = 0x01;                             /* AD type: flags */
    out[n++] = 0x06;                             /* LE general discoverable, BR/EDR not supported */
    int nl = (int)strlen(name);
    if (nl > max - n - 2) {
        nl = max - n - 2;
    }
    if (nl > 0) {
        out[n++] = (uint8_t)(nl + 1);
        out[n++] = 0x09;                         /* AD type: complete local name */
        memcpy(&out[n], name, (size_t)nl);
        n += nl;
    }
    return n;
}

/* Reads one H4 event into evt_buf (header + params). Returns its length. */
static int read_event(uint32_t timeout_ms)
{
    TickType_t to = pdMS_TO_TICKS(timeout_ms);
    uint8_t type;
    for (;;) {
        if (xStreamBufferReceive(rx, &type, 1, to) != 1) {
            return -1;
        }
        if (type == H4_EVT) {
            break;
        }
        /* ACL/SCO data is not handled yet: skip bytes until an event. */
    }
    if (xStreamBufferReceive(rx, evt_buf, 2, to) != 2) {
        return -2;
    }
    uint8_t plen = evt_buf[1];
    size_t got = 0;
    while (got < plen) {
        size_t r = xStreamBufferReceive(rx, evt_buf + 2 + got, plen - got, to);
        if (r == 0) {
            return -3;
        }
        got += r;
    }
    info.events++;
    return 2 + plen;
}

/* Sends a command and waits for its Command Complete (or Status). Returns
 * the status byte, or <0 on timeout. Return parameters stay in evt_buf+6. */
static int hci_command_locked(uint16_t opcode, const uint8_t *params, uint8_t len);

static int hci_command(uint16_t opcode, const uint8_t *params, uint8_t len)
{
    xSemaphoreTake(hci_lock, portMAX_DELAY);
    int rc = hci_command_locked(opcode, params, len);
    xSemaphoreGive(hci_lock);
    return rc;
}

static int hci_command_locked(uint16_t opcode, const uint8_t *params, uint8_t len)
{
    uint8_t pkt[4 + 255];
    int n = hci_build_command(pkt, opcode, params, len);
    xStreamBufferReset(rx);
    uart_write(pkt, n);
    info.commands++;
    uint32_t start = xTaskGetTickCount();
    while (xTaskGetTickCount() - start < pdMS_TO_TICKS(CMD_TIMEOUT_MS)) {
        int e = read_event(CMD_TIMEOUT_MS);
        if (e < 0) {
            break;
        }
        if (evt_buf[0] == EVT_CMD_COMPLETE && e >= 6 &&
            (uint16_t)(evt_buf[3] | (evt_buf[4] << 8)) == opcode) {
            return evt_buf[5];
        }
        if (evt_buf[0] == EVT_CMD_STATUS && e >= 6 &&
            (uint16_t)(evt_buf[4] | (evt_buf[5] << 8)) == opcode) {
            return evt_buf[2];
        }
    }
    info.errors++;
    LOGE("bt", "no answer to HCI command %04X", opcode);
    return -1;
}

static void set_state(bt_state_t s)
{
    info.state = s;
    log_event("GTS2:BT:%s", state_names[s]);
    ui_notify(UI_EVT_BT);
}

static int controller_up(void)
{
    set_state(BT_STARTING);
    if (hci_command(OP_RESET, NULL, 0) != 0) {
        return -1;
    }
    if (hci_command(OP_READ_LOCAL_VERSION, NULL, 0) != 0) {
        return -2;
    }
    const uint8_t *r = &evt_buf[6];
    info.hci_version = r[0];
    info.manufacturer = (uint16_t)(r[4] | (r[5] << 8));
    info.lmp_subversion = (uint16_t)(r[6] | (r[7] << 8));
    if (hci_command(OP_READ_BD_ADDR, NULL, 0) != 0) {
        return -3;
    }
    memcpy(info.addr, &evt_buf[6], 6);
    if (hci_command(OP_LE_READ_BUF_SIZE, NULL, 0) != 0) {
        return -4;
    }
    info.le_acl_len = (uint16_t)(evt_buf[6] | (evt_buf[7] << 8));
    info.le_acl_count = evt_buf[8];
    log_event("GTS2:BT:CONTROLLER hci=%u manufacturer=%04X sub=%04X addr=%02X:%02X:%02X:%02X:%02X:%02X",
              info.hci_version, info.manufacturer, info.lmp_subversion, info.addr[5], info.addr[4],
              info.addr[3], info.addr[2], info.addr[1], info.addr[0]);
    /* The CYW43012 patchram (.hcd) is not available to this project. */
    LOGW("bt", "patchram not loaded (no .hcd file): a real CYW43012 may need it");
    return 0;
}

static int advertise(int on)
{
    if (on) {
        /* 100 ms .. 200 ms interval (units of 0.625 ms), connectable undirected,
         * public address, all channels. */
        static const uint8_t params[15] = { 0xA0, 0x00, 0x40, 0x01, 0x00, 0x00, 0, 0, 0, 0, 0, 0, 0, 0x07, 0x00 };
        uint8_t data[32] = { 0 };
        data[0] = (uint8_t)bt_build_adv_data(&data[1], 31, "GTS2-OS");
        if (hci_command(OP_LE_SET_ADV_PARAMS, params, sizeof params) != 0 ||
            hci_command(OP_LE_SET_ADV_DATA, data, sizeof data) != 0) {
            return -1;
        }
    }
    uint8_t en = on ? 1 : 0;
    return hci_command(OP_LE_SET_ADV_ENABLE, &en, 1) == 0 ? 0 : -1;
}

void bt_get(bt_info_t *out)
{
    *out = info;
}

const char *bt_state_name(void)
{
    return state_names[info.state];
}

void bt_enable(int on)
{
    want_on = on;
    if (bt_handle) {
        xTaskNotifyGive(bt_handle);
    }
}

static void settings_changed(setting_key_t key, int32_t value)
{
    if (key == SET_BLUETOOTH) {
        bt_enable(value != 0);
    }
}

/* ---------------------------------------------------------------- console */

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static int cmd_bt(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "on") == 0) {
        settings_set(SET_BLUETOOTH, 1);
        settings_save();
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "off") == 0) {
        settings_set(SET_BLUETOOTH, 0);
        settings_save();
        return 0;
    }
    if (argc > 2 && strcmp(argv[1], "cmd") == 0) {
        /* Developer mode: "bt cmd <opcode hex> [params hex]" sends a raw HCI command. */
        if (!settings_get(SET_DEV_MODE)) {
            console_error("developer mode is off");
            return -1;
        }
        if (info.state != BT_READY && info.state != BT_ADVERTISING) {
            console_error("controller not ready");
            return -1;
        }
        uint16_t op = (uint16_t)strtoul(argv[2], NULL, 16);
        uint8_t params[64];
        int n = 0;
        if (argc > 3) {
            const char *h = argv[3];
            for (; h[0] && h[1] && n < 64; h += 2) {
                int a = hex_nibble(h[0]), b = hex_nibble(h[1]);
                if (a < 0 || b < 0) {
                    console_error("bad hex");
                    return -1;
                }
                params[n++] = (uint8_t)(a << 4 | b);
            }
        }
        int st = hci_command(op, params, (uint8_t)n);
        if (st < 0) {
            console_error("timeout");
            return -1;
        }
        char hex[80];
        int len = evt_buf[1] > 3 ? evt_buf[1] - 4 : 0;
        int k = 0;
        for (int i = 0; i < len && k < 76; i++) {
            k += lv_snprintf(hex + k, sizeof hex - (size_t)k, "%02X", evt_buf[6 + i]);
        }
        hex[k] = '\0';
        console_reply("status=%02X return=%s", st, hex);
        return 0;
    }
    console_reply("state=%s addr=%02X:%02X:%02X:%02X:%02X:%02X hci=%u manufacturer=%04X", state_names[info.state],
                  info.addr[5], info.addr[4], info.addr[3], info.addr[2], info.addr[1], info.addr[0],
                  info.hci_version, info.manufacturer);
    console_reply("commands=%u events=%u errors=%u le_acl=%ux%u", (unsigned)info.commands, (unsigned)info.events,
                  (unsigned)info.errors, info.le_acl_len, info.le_acl_count);
    return 0;
}

void bt_init(void)
{
    hci_lock = xSemaphoreCreateMutex();
    console_register("bt", "bt [on|off|cmd <op> [hex]]: Bluetooth controller", cmd_bt);
}

void bt_task(void *arg)
{
    (void)arg;
    bt_handle = xTaskGetCurrentTaskHandle();
    rx = xStreamBufferCreate(512, 1);
    settings_add_listener(settings_changed);
    uart_setup();
    int up = 0;
    want_on = settings_get(SET_BLUETOOTH);
    for (;;) {
        int on = want_on;
        if (on && !up) {
            int rc = controller_up();
            if (rc != 0) {
                LOGE("bt", "controller bring-up failed (%d)", rc);
                set_state(BT_ERROR);
            } else {
                up = 1;
                set_state(BT_READY);
            }
        }
        if (up && on && info.state == BT_READY) {
            if (advertise(1) == 0) {
                set_state(BT_ADVERTISING);
            } else {
                set_state(BT_ERROR);
            }
        } else if (up && !on && info.state == BT_ADVERTISING) {
            (void)advertise(0);
            set_state(BT_READY);
        }
        if (!on && info.state != BT_READY && info.state != BT_OFF) {
            set_state(BT_OFF);
        }
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }
}
