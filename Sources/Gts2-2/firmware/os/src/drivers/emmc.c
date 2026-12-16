#include "emmc.h"

#include <string.h>

#include "regs.h"
#include "gpio.h"
#include "timebase.h"

#define SDMMC1_BASE  0x50062400u
#define SD(off)      REG32(SDMMC1_BASE + (off))
#define SD_POWER     SD(0x00)
#define SD_CLKCR     SD(0x04)
#define SD_ARG       SD(0x08)
#define SD_CMD       SD(0x0C)
#define SD_RESP1     SD(0x14)
#define SD_RESP2     SD(0x18)
#define SD_RESP3     SD(0x1C)
#define SD_RESP4     SD(0x20)
#define SD_DTIMER    SD(0x24)
#define SD_DLEN      SD(0x28)
#define SD_DCTRL     SD(0x2C)
#define SD_STA       SD(0x34)
#define SD_ICR       SD(0x38)
#define SD_MASK      SD(0x3C)
#define SD_IDMACTRL  SD(0x50)
#define SD_FIFO      SD(0x80)

/* CMD register */
#define CMD_RESP_SHORT  (1u << 8)
#define CMD_RESP_LONG   (3u << 8)
#define CMD_TRANS       (1u << 6)
#define CMD_CPSMEN      (1u << 12)

/* STA register */
#define STA_CCRCFAIL  (1u << 0)
#define STA_DCRCFAIL  (1u << 1)
#define STA_CTIMEOUT  (1u << 2)
#define STA_DTIMEOUT  (1u << 3)
#define STA_TXUNDERR  (1u << 4)
#define STA_RXOVERR   (1u << 5)
#define STA_CMDREND   (1u << 6)
#define STA_CMDSENT   (1u << 7)
#define STA_DATAEND   (1u << 8)
#define STA_TXFIFOHE  (1u << 14)
#define STA_RXFIFOHF  (1u << 15)
#define STA_RXFIFOE   (1u << 19)
#define STA_ERRORS    (STA_DCRCFAIL | STA_DTIMEOUT | STA_TXUNDERR | STA_RXOVERR)
#define ICR_ALL       0x1FE00FFFu

#define TIMEOUT_POLLS 2000000u

#define RCC_CCIPR2   REG32(0x4002109Cu)

static int ready;
static uint16_t rca = 1;

static void pins(void)
{
    /* AF12, high speed, pull-up on CMD and data. */
    static const struct { uint32_t port; uint8_t pin; } p[] = {
        { 0x48000800u, 8 }, { 0x48000800u, 9 }, { 0x48000800u, 10 }, { 0x48000800u, 11 },
        { 0x48000800u, 12 }, { 0x48000800u, 6 }, { 0x48000800u, 7 },
        { 0x48000400u, 8 }, { 0x48000400u, 9 }, { 0x48000C00u, 2 },
    };
    for (unsigned i = 0; i < sizeof p / sizeof p[0]; i++) {
        uint32_t port = p[i].port;
        unsigned pin = p[i].pin;
        gpio_clock_on(port);
        GPIO_MODER(port) = (GPIO_MODER(port) & ~(3u << (2 * pin))) | (2u << (2 * pin));
        REG32(port + 0x08) |= 3u << (2 * pin);                         /* OSPEEDR: very high */
        uint32_t pull = (port == 0x48000800u && pin == 12) ? 0u : 1u;  /* no pull on CK */
        GPIO_PUPDR(port) = (GPIO_PUPDR(port) & ~(3u << (2 * pin))) | (pull << (2 * pin));
        if (pin < 8) {
            GPIO_AFRL(port) = (GPIO_AFRL(port) & ~(0xFu << (4 * pin))) | (12u << (4 * pin));
        } else {
            GPIO_AFRH(port) = (GPIO_AFRH(port) & ~(0xFu << (4 * (pin - 8)))) | (12u << (4 * (pin - 8)));
        }
    }
}

static int command(uint32_t index, uint32_t arg, uint32_t resp, uint32_t extra)
{
    SD_ICR = ICR_ALL;
    SD_ARG = arg;
    SD_CMD = index | resp | extra | CMD_CPSMEN;
    uint32_t done = resp ? STA_CMDREND : STA_CMDSENT;
    for (uint32_t t = 0; t < TIMEOUT_POLLS; t++) {
        uint32_t s = SD_STA;
        if (s & STA_CTIMEOUT) {
            return -1;
        }
        /* R3 (CMD1) has no valid CRC: CCRCFAIL is expected there. */
        if (s & STA_CCRCFAIL) {
            return index == 1 ? 0 : -2;
        }
        if (s & done) {
            return 0;
        }
    }
    return -3;
}

static int wait_tran(void)
{
    for (uint32_t t = 0; t < 100000u; t++) {
        if (command(13, (uint32_t)rca << 16, CMD_RESP_SHORT, 0) != 0) {
            return -1;
        }
        uint32_t r = SD_RESP1;
        uint32_t state = (r >> 9) & 0xF;
        if ((r & (1u << 8)) && state == 4) {          /* READY_FOR_DATA, TRAN */
            return 0;
        }
    }
    return -2;
}

static int read_data(uint32_t *words, uint32_t nwords)
{
    uint32_t got = 0;
    for (uint32_t t = 0; t < TIMEOUT_POLLS && got < nwords; t++) {
        uint32_t s = SD_STA;
        if (s & STA_ERRORS) {
            return -1;
        }
        while (!(SD_STA & STA_RXFIFOE) && got < nwords) {
            words[got++] = SD_FIFO;
        }
    }
    if (got < nwords) {
        return -2;
    }
    for (uint32_t t = 0; t < TIMEOUT_POLLS; t++) {
        uint32_t s = SD_STA;
        if (s & STA_ERRORS) {
            return -3;
        }
        if (s & STA_DATAEND) {
            return 0;
        }
    }
    return -4;
}

static int write_data(const uint32_t *words, uint32_t nwords)
{
    uint32_t sent = 0;
    for (uint32_t t = 0; t < TIMEOUT_POLLS && sent < nwords; t++) {
        uint32_t s = SD_STA;
        if (s & STA_ERRORS) {
            return -1;
        }
        if (s & STA_TXFIFOHE) {
            for (int i = 0; i < 8 && sent < nwords; i++) {
                SD_FIFO = words[sent++];
            }
        }
    }
    if (sent < nwords) {
        return -2;
    }
    for (uint32_t t = 0; t < TIMEOUT_POLLS; t++) {
        uint32_t s = SD_STA;
        if (s & STA_ERRORS) {
            return -3;
        }
        if (s & STA_DATAEND) {
            return 0;
        }
    }
    return -4;
}

static void data_setup(uint32_t bytes, int to_host)
{
    SD_DTIMER = 0xFFFFFFFFu;
    SD_DLEN = bytes;
    SD_DCTRL = (9u << 4) | (to_host ? (1u << 1) : 0u);   /* DBLOCKSIZE = 512, DTDIR */
}

int emmc_init(emmc_info_t *info)
{
    ready = 0;
    memset(info, 0, sizeof *info);

    /* Kernel clock: CLK48 from HSI48 (CCIPR.CLK48MSEL = 00, CCIPR2.SDMMCSEL = 0). */
    RCC_CRRCR |= 1u;
    for (uint32_t t = 0; t < 100000u && !(RCC_CRRCR & 2u); t++) {
    }
    RCC_CCIPR2 &= ~(1u << 14);
    RCC_AHB2ENR |= (1u << 22);                       /* SDMMC1EN */
    pins();

    SD_POWER = 0;
    SD_CLKCR = 60u;                                  /* 48 MHz / (2 * 60) = 400 kHz, 1-bit bus */
    SD_POWER = 3u;                                   /* PWRCTRL: power on */
    SD_MASK = 0;
    SD_IDMACTRL = 0;                                 /* FIFO (polling), no IDMA */
    delay_ms(2);

    if (command(0, 0, 0, 0) != 0) {
        return -1;
    }
    /* CMD1: sector mode, 2.7-3.6 V; repeat until the card is ready (bit 31). */
    uint32_t ocr = 0;
    for (int i = 0; i < 1000; i++) {
        if (command(1, 0x40FF8080u, CMD_RESP_SHORT, 0) != 0) {
            return -2;
        }
        ocr = SD_RESP1;
        if (ocr & 0x80000000u) {
            break;
        }
        delay_ms(1);
    }
    if (!(ocr & 0x80000000u)) {
        return -3;
    }
    if (command(2, 0, CMD_RESP_LONG, 0) != 0) {
        return -4;
    }
    info->cid[0] = SD_RESP1;
    info->cid[1] = SD_RESP2;
    info->cid[2] = SD_RESP3;
    info->cid[3] = SD_RESP4;
    rca = 1;
    if (command(3, (uint32_t)rca << 16, CMD_RESP_SHORT, 0) != 0) {   /* host assigns the RCA (eMMC) */
        return -5;
    }
    if (command(7, (uint32_t)rca << 16, CMD_RESP_SHORT, 0) != 0) {
        return -6;
    }
    SD_CLKCR = 1u;                                   /* 48 / 2 = 24 MHz (default speed <= 26 MHz) */

    static uint32_t ext_csd[128];
    data_setup(512, 1);
    if (command(8, 0, CMD_RESP_SHORT, CMD_TRANS) != 0 || read_data(ext_csd, 128) != 0) {
        return -7;
    }
    const uint8_t *e = (const uint8_t *)ext_csd;
    info->sectors = (uint32_t)e[212] | ((uint32_t)e[213] << 8) | ((uint32_t)e[214] << 16) |
                    ((uint32_t)e[215] << 24);
    info->ext_csd_rev = e[192];
    info->rca = rca;
    if (info->sectors == 0) {
        return -8;
    }
    if (command(16, 512, CMD_RESP_SHORT, 0) != 0) {
        return -9;
    }
    ready = 1;
    return 0;
}

int emmc_ready(void)
{
    return ready;
}

int emmc_read(uint32_t lba, void *buf, uint32_t count)
{
    if (!ready) {
        return -1;
    }
    for (uint32_t i = 0; i < count; i++) {
        uint32_t tmp[128];
        data_setup(512, 1);
        if (command(17, lba + i, CMD_RESP_SHORT, CMD_TRANS) != 0 || read_data(tmp, 128) != 0) {
            return -2;
        }
        memcpy((uint8_t *)buf + 512u * i, tmp, 512);
    }
    return 0;
}

int emmc_write(uint32_t lba, const void *buf, uint32_t count)
{
    if (!ready) {
        return -1;
    }
    for (uint32_t i = 0; i < count; i++) {
        uint32_t tmp[128];
        memcpy(tmp, (const uint8_t *)buf + 512u * i, 512);
        data_setup(512, 0);
        if (command(24, lba + i, CMD_RESP_SHORT, CMD_TRANS) != 0 || write_data(tmp, 128) != 0) {
            return -2;
        }
        if (wait_tran() != 0) {
            return -3;
        }
    }
    return 0;
}
