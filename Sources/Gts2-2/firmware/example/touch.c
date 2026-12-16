#include "touch.h"
#include "board.h"
#include "gpio.h"
#include "i2c.h"
#include "timebase.h"

#define TS_BUS         BOARD_SENSOR_I2C
#define REG_HID_DESC   0x0001u
#define REPORT_TOUCH   0x01u
#define MAX_REPORT     64u
#define CYTTSP5_VENDOR_ID 0x04B4u     /* Cypress / Parade */

static volatile uint32_t irq_count;
static volatile uint8_t irq_flag;
static uint8_t was_touching;

/* Weak hook: an RTOS build wakes the input task from here. */
__attribute__((weak)) void touch_irq_hook(void) {}

void touch_isr(void)
{
    irq_count++;
    irq_flag = 1;
    touch_irq_hook();
}

uint32_t touch_irq_count(void)
{
    return irq_count;
}

static int int_asserted(void)
{
    return gpio_read(TS_INT_PORT, TS_INT_PIN) == 0;     /* active low */
}

static int wait_int(uint32_t timeout_ms)
{
    uint32_t start = time_ms();
    while (!irq_flag && !int_asserted()) {
        if (time_ms() - start > timeout_ms) {
            return -1;
        }
    }
    return 0;
}

/* Reads one HID input report: 2-byte length first, then the whole report. */
static int read_report(uint8_t *buf, uint16_t *len)
{
    uint8_t hdr[2];
    if (i2c_read(TS_BUS, CYTTSP5_ADDR, hdr, 2) != I2C_OK) {
        return -1;
    }
    *len = (uint16_t)(hdr[0] | (hdr[1] << 8));
    if (*len == 0 || *len == 0xFFFFu) {
        return 0;                                        /* empty / sentinel */
    }
    if (*len > MAX_REPORT) {
        *len = MAX_REPORT;
    }
    if (i2c_read(TS_BUS, CYTTSP5_ADDR, buf, (uint8_t)*len) != I2C_OK) {
        return -1;
    }
    return 1;
}

int touch_init(uint16_t *vendor)
{
    /* GPIOG needs VDDIO2 on the L4+ (PWR_CR2.IOSV). */
    RCC_APB1ENR1 |= (1u << 28);                          /* PWREN */
    REG32(0x40007004u) |= (1u << 9);                     /* PWR_CR2.IOSV */

    gpio_input(TS_INT_PORT, TS_INT_PIN, GPIO_PULL_UP);
    exti_setup(TS_INT_PORT, TS_INT_PIN, 0, 1);           /* falling edge */
    irq_flag = 0;
    nvic_enable(IRQ_EXTI1);

    /* Hardware reset pulse on XRES (PF13): low >= 1 ms, then high. */
    gpio_output(TS_RST_PORT, TS_RST_PIN, 1);
    gpio_write(TS_RST_PORT, TS_RST_PIN, 0);
    delay_ms(2);
    gpio_write(TS_RST_PORT, TS_RST_PIN, 1);

    /* After reset the controller asserts INT with a 2-byte zero sentinel. */
    if (wait_int(200) != 0) {
        return -1;
    }
    irq_flag = 0;
    uint8_t buf[MAX_REPORT];
    uint16_t len;
    if (read_report(buf, &len) < 0) {
        return -2;
    }

    /* HID descriptor: write register 0x0001, read 32 bytes. */
    uint8_t reg[2] = { REG_HID_DESC & 0xFF, REG_HID_DESC >> 8 };
    uint8_t desc[32];
    if (i2c_write(TS_BUS, CYTTSP5_ADDR, reg, 2) != I2C_OK ||
        i2c_read(TS_BUS, CYTTSP5_ADDR, desc, sizeof desc) != I2C_OK) {
        return -3;
    }
    irq_flag = 0;
    uint16_t desc_len = (uint16_t)(desc[0] | (desc[1] << 8));
    /* CYTTSP5 layout (as Linux cyttsp5_hid_desc): length, packet id,
     * reserved, bcdVersion @4, ..., vendor id @22. */
    uint16_t bcd = (uint16_t)(desc[4] | (desc[5] << 8));
    *vendor = (uint16_t)(desc[22] | (desc[23] << 8));
    was_touching = 0;
    if (desc_len != 0x20 || bcd != 0x0100 || *vendor != CYTTSP5_VENDOR_ID) {
        return -4;
    }
    return 0;
}

touch_event_t touch_poll(touch_point_t *p)
{
    touch_event_t ev = TOUCH_NONE;
    /* Drain: one report per INT assertion; bounded number of reports. */
    for (int n = 0; n < 16 && (irq_flag || int_asserted()); n++) {
        irq_flag = 0;
        uint8_t buf[MAX_REPORT];
        uint16_t len;
        int r = read_report(buf, &len);
        if (r <= 0) {
            break;
        }
        if (len < 7 || buf[2] != REPORT_TOUCH) {
            continue;                                    /* not a touch report */
        }
        unsigned count = buf[5] & 0x1Fu;
        if (count == 0 || len < 17) {
            p->touching = 0;
            int up = was_touching;
            was_touching = 0;
            if (up) {
                ev = TOUCH_UP;
                break;
            }
            continue;
        }
        uint16_t raw_x = (uint16_t)(buf[9] | (buf[10] << 8));
        uint16_t raw_y = (uint16_t)(buf[11] | (buf[12] << 8));
        p->touching = 1;
        p->x = raw_y;
        p->y = (uint16_t)(raw_x <= 442u ? 442u - raw_x : 0u);
        ev = was_touching ? TOUCH_MOVE : TOUCH_DOWN;
        was_touching = 1;
        break;              /* one event per call: a quick tap gives DOWN, then UP */
    }
    return ev;
}
