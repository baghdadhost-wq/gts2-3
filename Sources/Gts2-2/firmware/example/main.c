/*
 * GTS 2 example firmware: boots, prints a banner, runs a hardware self-test
 * and reports every result using the line protocol in docs/TEST_CONTRACT.md.
 * Your own firmware should print the same lines so the same hardware tests
 * apply to it.
 */
#include "board.h"
#include "clock.h"
#include "uart.h"
#include "i2c.h"
#include "timebase.h"
#include "display.h"
#include "gfx.h"
#include "touch.h"
#include "power.h"
#include "haptic.h"
#include "key.h"

/* 100 kHz I2C timing for a 120 MHz kernel clock (PRESC=11 -> 100 ns tick). */
#define I2C_TIMING_120MHZ_100K  0xB4022731u

#define SRAM_TEST_BASE   0x20050000u   /* inside SRAM3, away from stack/bss */
#define SRAM_TEST_WORDS  0x4000u       /* 64 KB */
#define PSRAM_TEST_WORDS 0x4000u       /* 64 KB */

static unsigned passed;
static unsigned failed;

static void result(const char *name, int ok, const char *detail, uint32_t value, int digits)
{
    uart_puts("GTS2:SELFTEST:");
    uart_puts(name);
    uart_puts(ok ? ":PASS " : ":FAIL ");
    uart_puts(detail);
    if (digits) {
        uart_puthex(value, digits);
    }
    uart_puts("\n");
    if (ok) {
        passed++;
    } else {
        failed++;
    }
}

static void report_id(const char *chip, int ok, uint32_t got, uint32_t expected, int digits)
{
    uart_puts("GTS2:SELFTEST:");
    uart_puts(chip);
    uart_puts(ok ? ":PASS id=" : ":FAIL id=");
    uart_puthex(got, digits);
    uart_puts(" expected=");
    uart_puthex(expected, digits);
    uart_puts("\n");
    if (ok) {
        passed++;
    } else {
        failed++;
    }
}

/* ---------------------------------------------------------------- core */

static void test_mcu_id(void)
{
    uint32_t dev = DBGMCU_IDCODE & 0xFFFu;
    result("MCU", dev == 0x470u, "dev_id=", dev, 3);
}

static int march(volatile uint32_t *mem, uint32_t words)
{
    for (uint32_t i = 0; i < words; i++) {
        mem[i] = (uint32_t)(uintptr_t)&mem[i] ^ 0xA5A5A5A5u;
    }
    for (uint32_t i = 0; i < words; i++) {
        if (mem[i] != ((uint32_t)(uintptr_t)&mem[i] ^ 0xA5A5A5A5u)) {
            return -1;
        }
        mem[i] = ~mem[i];
    }
    for (uint32_t i = 0; i < words; i++) {
        if (mem[i] != ~((uint32_t)(uintptr_t)&mem[i] ^ 0xA5A5A5A5u)) {
            return -1;
        }
    }
    return 0;
}

static void test_sram(void)
{
    int ok = march((volatile uint32_t *)SRAM_TEST_BASE, SRAM_TEST_WORDS) == 0;
    result("SRAM", ok, "bytes=", SRAM_TEST_WORDS * 4u, 8);
}

static void test_psram(void)
{
    /*
     * NOTE(real hardware): the FMC controller must be configured for the
     * PSRAM before this test (timings unknown). Without that, this access
     * raises a BusFault on the watch.
     */
    RCC_AHB3ENR |= (1u << 0);                  /* FMCEN */
    volatile uint32_t *mem = (volatile uint32_t *)PSRAM_BASE;
    int ok = march(mem, PSRAM_TEST_WORDS) == 0;
    /* Leave a signature the emulator test can read back. */
    mem[0] = 0x47545332u;                      /* "GTS2" */
    result("PSRAM", ok, "bytes=", PSRAM_TEST_WORDS * 4u, 8);
}

static void test_lptim(void)
{
    RCC_APB1ENR1 |= (1u << 31);                /* LPTIM1EN */
    LPTIM_CR(LPTIM1_BASE) = 0;
    LPTIM_CFGR(LPTIM1_BASE) = 0;
    LPTIM_CR(LPTIM1_BASE) = 1u;                /* ENABLE */
    LPTIM_ARR(LPTIM1_BASE) = 327u;             /* ~10 ms at 32.768 kHz */
    for (uint32_t t = 0; t < 100000u && !(LPTIM_ISR(LPTIM1_BASE) & (1u << 4)); t++) {
    }                                          /* ARROK */
    LPTIM_ICR(LPTIM1_BASE) = 0x7Fu;
    LPTIM_CR(LPTIM1_BASE) |= (1u << 2);        /* CNTSTRT */

    int ok = 0;
    for (uint32_t t = 0; t < 50000000u; t++) {
        if (LPTIM_ISR(LPTIM1_BASE) & (1u << 1)) {   /* ARRM */
            ok = 1;
            break;
        }
    }
    LPTIM_CR(LPTIM1_BASE) = 0;
    result("LPTIM1", ok, "arr=", 327u, 4);
}

static void test_rng(void)
{
    RCC_CRRCR |= 1u;                           /* HSI48ON */
    for (uint32_t t = 0; t < 100000u && !(RCC_CRRCR & 2u); t++) {
    }
    RCC_AHB2ENR |= (1u << 18);                 /* RNGEN clock */
    RNG_CR |= (1u << 2);                       /* RNGEN */

    uint32_t v[2] = {0, 0};
    int ok = 1;
    for (int n = 0; n < 2 && ok; n++) {
        uint32_t t = 0;
        while (!(RNG_SR & 1u) && t < 100000u) {
            t++;
        }
        ok = (RNG_SR & 1u) && !(RNG_SR & 0x6u);  /* DRDY, no CECS/SECS */
        v[n] = RNG_DR;
    }
    ok = ok && v[0] != v[1];
    result("RNG", ok, "sample=", v[1], 8);
}

/* ---------------------------------------------------------------- I2C chips */

static void check_id8(uint32_t bus, const char *chip, uint8_t addr, uint8_t reg, uint8_t expected)
{
    uint8_t id = 0;
    i2c_status_t st = i2c_read_regs(bus, addr, reg, &id, 1);
    report_id(chip, st == I2C_OK && id == expected, id, expected, 2);
}

static void check_ak09918(void)
{
    uint8_t wia[2] = {0, 0};
    i2c_status_t st = i2c_read_regs(BOARD_SENSOR_I2C, AK09918_ADDR, 0x00, wia, 2);
    uint32_t got = ((uint32_t)wia[0] << 8) | wia[1];
    report_id("AK09918", st == I2C_OK && wia[0] == 0x48 && wia[1] == 0x0C, got, 0x480C, 4);
}

/* Chips whose ID is not known yet: PASS means the bus transaction completed. */
static void check_present(uint32_t bus, const char *chip, uint8_t addr, uint8_t reg, uint8_t len)
{
    uint8_t buf[2] = {0, 0};
    i2c_status_t st = i2c_read_regs(bus, addr, reg, buf, len);
    uint32_t v = len == 2 ? ((uint32_t)buf[1] << 8) | buf[0] : buf[0];
    result(chip, st == I2C_OK, "reg=", v, len * 2);
}

/* ---------------------------------------------------------------- power */

static void test_max1726x(void)
{
    battery_info_t b;
    int ok = battery_read(BOARD_I2C4, &b) == 0;
    report_id("MAX1726X", ok && b.devname == MAX1726X_DEVNAME, ok ? b.devname : 0,
              MAX1726X_DEVNAME, 4);
}

static void test_max14745(void)
{
    pmic_info_t p;
    int ok = pmic_read(BOARD_I2C4, &p) == 0;
    uint32_t got = ok ? ((uint32_t)p.chip_id << 8) | p.chip_rev : 0;
    report_id("MAX14745", ok && p.chip_id == MAX14745_CHIP_ID && p.chip_rev == MAX14745_CHIP_REV,
              got, (MAX14745_CHIP_ID << 8) | MAX14745_CHIP_REV, 4);
    if (ok) {
        uart_puts("GTS2:PMIC:status=");
        uart_puthex(((uint32_t)p.status_a << 16) | ((uint32_t)p.status_b << 8) | p.status_c, 6);
        uart_puts("\n");
    }
}

static void test_aw86225(void)
{
    uint8_t id = 0xFF;
    int ok = haptic_read_id(BOARD_I2C4, &id) == 0;
    report_id("AW86225", ok && id == AW86225_CHIP_ID, id, AW86225_CHIP_ID, 2);
}

/* Haptics: apply the stock configuration and read it back. Nothing is
 * played (no waveform library is loaded). */
static void test_haptic(void)
{
    uint8_t r[4] = {0, 0, 0, 0};
    int ok = haptic_config(BOARD_I2C4) == 0 &&
             i2c_read_regs(BOARD_I2C4, AW86225_ADDR, 0x45, r, 4) == I2C_OK;
    uint32_t got = ((uint32_t)r[0] << 24) | ((uint32_t)r[1] << 16) | ((uint32_t)r[2] << 8) | r[3];
    result("HAPTIC", ok && got == 0x05B2FFFFu, "cfg=", got, 8);
}

/* Battery: SOC 0..100 % and cell voltage 2.5..4.6 V are plausible. */
static void test_battery(void)
{
    battery_info_t b;
    int ok = battery_read(BOARD_I2C4, &b) == 0;
    uart_puts("GTS2:SELFTEST:BATTERY:");
    int plausible = ok && b.soc_percent <= 100 && b.vcell_mv >= 2500 && b.vcell_mv <= 4600;
    uart_puts(plausible ? "PASS soc=" : "FAIL soc=");
    uart_putdec(ok ? b.soc_percent : 0);
    uart_puts(" mv=");
    uart_putdec(ok ? b.vcell_mv : 0);
    uart_puts("\n");
    if (plausible) {
        passed++;
    } else {
        failed++;
    }
}

/* ---------------------------------------------------------------- display, touch, key */

/* Test pattern (checked by tests/gts2_hardware.robot on the captured frame):
 * four horizontal bars red/green/blue/white drawn with DMA2D, and a black
 * 40x40 square at (10,10) drawn by the CPU. */
#define BAR_H 110

static void test_display(void)
{
    uint16_t *fb = (uint16_t *)DISPLAY_FB_ADDR;
    int rc = display_init(fb);
    int32_t id = display_read_id();
    uart_puts("GTS2:SELFTEST:DISPLAY_ID:");
    uart_puts(rc == 0 && id == (int32_t)PANEL_ID_EXPECTED ? "PASS id=" : "FAIL id=");
    uart_puthex((uint32_t)id, 6);
    uart_puts(" init=");
    uart_putdec((uint32_t)(-rc));
    uart_puts("\n");
    if (rc == 0 && id == (int32_t)PANEL_ID_EXPECTED) {
        passed++;
    } else {
        failed++;
    }

    gfx_init(fb, DISPLAY_W, DISPLAY_H);
    int d = gfx_fill_rect_dma2d(0, 0, DISPLAY_W, BAR_H, COLOR_RED);
    d |= gfx_fill_rect_dma2d(0, BAR_H, DISPLAY_W, BAR_H, COLOR_GREEN);
    d |= gfx_fill_rect_dma2d(0, 2 * BAR_H, DISPLAY_W, BAR_H, COLOR_BLUE);
    d |= gfx_fill_rect_dma2d(0, 3 * BAR_H, DISPLAY_W, DISPLAY_H - 3 * BAR_H, COLOR_WHITE);
    int ok = d == 0 &&
             gfx_get_pixel(0, 0) == COLOR_RED && gfx_get_pixel(347, 109) == COLOR_RED &&
             gfx_get_pixel(0, 110) == COLOR_GREEN && gfx_get_pixel(200, 250) == COLOR_BLUE &&
             gfx_get_pixel(347, 441) == COLOR_WHITE;
    result("DMA2D", ok, "pixel=", gfx_get_pixel(200, 250), 4);

    gfx_fill_rect(10, 10, 40, 40, COLOR_BLACK);
    display_on(0xFF);
    display_flush();
    int idle = display_wait_idle(500);
    ok = idle == 0 && display_stats.refresh_done >= 1 && display_stats.te_count > 0;
    result("DISPLAY_FRAME", ok, "refreshes=", display_stats.refresh_done, 2);
}

static void test_touch(void)
{
    uint16_t vendor = 0;
    int rc = touch_init(&vendor);
    uart_puts("GTS2:SELFTEST:TOUCH:");
    uart_puts(rc == 0 ? "PASS vendor=" : "FAIL vendor=");
    uart_puthex(vendor, 4);
    uart_puts(" rc=");
    uart_putdec((uint32_t)(-rc));
    uart_puts("\n");
    if (rc == 0) {
        passed++;
    } else {
        failed++;
    }
}

static void test_key(void)
{
    key_init();
    /* Idle state: released (PF10 high through the pull-up). */
    result("KEY", !key_is_down(), "pf10=", (uint32_t)!key_is_down(), 1);
}

static void report_touch(const char *what, const touch_point_t *p)
{
    uart_puts("GTS2:TOUCH:");
    uart_puts(what);
    if (p) {
        uart_puts(" ");
        uart_putdec(p->x);
        uart_puts(",");
        uart_putdec(p->y);
    }
    uart_puts("\n");
}

/* Event loop after the self-test: prints input events and draws a white
 * dot where the finger is. */
__attribute__((noreturn)) static void event_loop(void)
{
    touch_point_t p = {0};
    for (;;) {
        touch_event_t ev = touch_poll(&p);
        if (ev == TOUCH_DOWN || ev == TOUCH_MOVE) {
            report_touch(ev == TOUCH_DOWN ? "DOWN" : "MOVE", &p);
            gfx_fill_rect((int)p.x - 4, (int)p.y - 4, 9, 9, COLOR_WHITE);
            display_flush();
        } else if (ev == TOUCH_UP) {
            report_touch("UP", 0);
        }
        key_event_t k = key_poll();
        if (k != KEY_EVT_NONE) {
            uart_puts(k == KEY_EVT_DOWN ? "GTS2:KEY:0:DOWN\n" : "GTS2:KEY:0:UP\n");
        }
    }
}

int main(void)
{
    int clk = clock_init_120mhz();
    uint32_t sysclk = clk == 0 ? BOARD_SYSCLK_HZ : BOARD_MSI_HZ;

    board_pins_init();
    uart_init(sysclk);
    uart_puts("\nGTS2:BOOT example-firmware v0.7\n");
    timebase_init();

    result("CLOCK", clk == 0, "sysclk=", sysclk, 8);
    test_mcu_id();
    test_sram();
    test_psram();
    test_lptim();
    test_rng();

    BOARD_IMU_I2C_EN();
    i2c_init(BOARD_IMU_I2C, I2C_TIMING_120MHZ_100K);
    check_id8(BOARD_IMU_I2C, "LSM6DSO", LSM6DSO_ADDR, 0x0F, 0x6C);

    BOARD_SENSOR_I2C_EN();
    i2c_init(BOARD_SENSOR_I2C, I2C_TIMING_120MHZ_100K);
    check_id8(BOARD_SENSOR_I2C, "LPS27HHW", LPS27HHW_ADDR, 0x0F, 0xB3);
    check_ak09918();
    check_present(BOARD_SENSOR_I2C, "CYTTSP5", CYTTSP5_ADDR, 0x00, 1);

    BOARD_I2C4_EN();
    i2c_init(BOARD_I2C4, I2C_TIMING_120MHZ_100K);
    test_max1726x();
    check_present(BOARD_I2C4, "I2C4_0x20", I2C4_DEV20_ADDR, 0x00, 1);
    check_present(BOARD_I2C4, "I2C4_0x21", I2C4_DEV21_ADDR, 0x00, 1);
    test_max14745();
    test_aw86225();
    test_haptic();
    test_battery();

    test_display();
    test_touch();
    test_key();

    uart_puts("GTS2:SELFTEST:DONE pass=");
    uart_putdec(passed);
    uart_puts(" fail=");
    uart_putdec(failed);
    uart_puts("\n");

    event_loop();
}
