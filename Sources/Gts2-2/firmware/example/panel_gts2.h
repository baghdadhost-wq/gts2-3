/*
 * GTS 2 AMOLED panel (lcdId 0x009190): DCS init sequence and timings,
 * recovered from stock firmware 4.4.1.1 and confirmed by capturing what the
 * unmodified firmware sends in emulation (see docs/DISPLAY.md).
 *
 * Send each entry with your DSI driver: type 0x05 = short write without
 * parameter, 0x15 = short write with one parameter, 0x39 = DCS long write
 * (cmd followed by len parameter bytes). Honour delay_ms after the command.
 */
#ifndef GTS2_PANEL_H
#define GTS2_PANEL_H

#include <stdint.h>

#define PANEL_WIDTH          348u
#define PANEL_HEIGHT         442u
#define PANEL_ID_EXPECTED    0x009190u   /* DA<<16 | DB<<8 | DC */

/* LTDC timing values as programmed by the stock firmware */
#define PANEL_HSYNC          1u
#define PANEL_VSYNC          1u
#define PANEL_ACC_HBP        2u
#define PANEL_ACC_VBP        2u
#define PANEL_ACC_ACTIVE_W   350u
#define PANEL_ACC_ACTIVE_H   444u
#define PANEL_TOTAL_W        351u
#define PANEL_TOTAL_H        445u

typedef struct {
    uint8_t type;        /* 0x05, 0x15 or 0x39 */
    uint8_t cmd;
    uint8_t len;         /* number of parameter bytes */
    uint8_t data[4];
    uint16_t delay_ms;
} panel_cmd_t;

/* Path A: panel ID1 == 0x00 (lcdId 0x009190) */
static const panel_cmd_t panel_init_0x009190[] = {
    { 0x15, 0xFE, 1, { 0x01 }, 0 },                     /* manufacturer page 1 */
    { 0x15, 0x28, 1, { 0x6A }, 0 },
    { 0x15, 0x0A, 1, { 0xF0 }, 0 },
    { 0x15, 0xFE, 1, { 0x00 }, 0 },                     /* user command set */
    { 0x15, 0x53, 1, { 0x20 }, 0 },                     /* WRCTRLD: brightness ctl on */
    { 0x39, 0x2A, 4, { 0x00, 0x06, 0x01, 0x61 }, 0 },   /* CASET 6..353 */
    { 0x39, 0x2B, 4, { 0x00, 0x00, 0x01, 0xB9 }, 0 },   /* RASET 0..441 */
    { 0x39, 0x31, 4, { 0x00, 0x07, 0x01, 0x60 }, 0 },   /* partial columns (vendor) */
    { 0x39, 0x30, 4, { 0x00, 0x01, 0x01, 0xB8 }, 0 },   /* PTLAR */
    { 0x05, 0x12, 0, { 0 }, 0 },                        /* PTLON */
    { 0x05, 0x11, 0, { 0 }, 120 },                      /* SLPOUT, wait >= 120 ms */
    { 0x15, 0x3A, 1, { 0x75 }, 0 },                     /* COLMOD */
    { 0x15, 0xFE, 1, { 0x00 }, 0 },
    { 0x39, 0x44, 2, { 0x00, 0x00 }, 0 },               /* STESL: TE scanline 0 */
    { 0x15, 0x35, 1, { 0x02 }, 0 },                     /* TEON */
    { 0x15, 0xFE, 1, { 0x00 }, 0 },
    { 0x15, 0x53, 1, { 0x20 }, 0 },                     /* WRCTRLD */
    { 0x15, 0x51, 1, { 0x99 }, 0 },                     /* brightness (stock boot value) */
};

/* Display on: brightness then DISPON */
static const panel_cmd_t panel_display_on[] = {
    { 0x15, 0x51, 1, { 0xFF }, 0 },                     /* brightness (0..0xFF) */
    { 0x05, 0x29, 0, { 0 }, 0 },                        /* DISPON */
};

/* Display off / sleep, as sent by the stock firmware at boot */
static const panel_cmd_t panel_display_off[] = {
    { 0x05, 0x28, 0, { 0 }, 0 },                        /* DISPOFF */
    { 0x05, 0x10, 0, { 0 }, 0 },                        /* SLPIN */
};

#define PANEL_COUNT(a) (sizeof(a) / sizeof((a)[0]))

#endif
