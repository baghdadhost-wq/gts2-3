/*
 * GTS 2 display driver: DSI host in adapted command mode + LTDC layer 1 +
 * AMOLED panel lcdId 0x009190 (348x442, RGB565).
 *
 * Refresh flow (same as the stock firmware, see docs/DISPLAY.md):
 *   display_flush() marks a frame pending; the next TE rising edge on PF11
 *   (EXTI11, IRQ 40) starts the transfer by setting DSI_WCR.LTDCEN; the DSI
 *   raises WISR.ERIF at the end, handled on IRQ 78, which ends the refresh.
 */
#ifndef GTS2_DISPLAY_H
#define GTS2_DISPLAY_H

#include <stdint.h>
#include "panel_gts2.h"

#define DISPLAY_W        PANEL_WIDTH
#define DISPLAY_H        PANEL_HEIGHT
#define DISPLAY_FB_ADDR  0x60100000u      /* PSRAM, after the self-test area */

typedef struct {
    volatile uint32_t te_count;        /* TE edges seen */
    volatile uint32_t refresh_started;
    volatile uint32_t refresh_done;    /* end-of-refresh interrupts */
    volatile uint32_t missed_te;       /* TEs while a refresh was busy */
    volatile uint8_t  busy;
    volatile uint8_t  pending;
} display_stats_t;

extern display_stats_t display_stats;

/* Low level DSI */
int dsi_host_init(void);
int dsi_short_write(uint8_t dt, uint8_t cmd, uint8_t param);
int dsi_long_write(uint8_t cmd, const uint8_t *data, uint8_t len);
int dsi_dcs_read(uint8_t cmd, uint8_t *value);
int panel_send(const panel_cmd_t *seq, unsigned count);

/* Returns the panel ID (DA<<16 | DB<<8 | DC) or -1 on read error. */
int32_t display_read_id(void);

/* Full bring-up: DSI host, panel init, LTDC layer on fb, TE + IRQs. */
int display_init(uint16_t *fb);
int display_on(uint8_t brightness);
int display_off(void);

uint16_t *display_framebuffer(void);
void display_flush(void);
/* Waits (bounded, ms) until a pending flush has been transferred. */
int display_wait_idle(uint32_t timeout_ms);

/* IRQ hooks (called from irq.c) */
void display_te_isr(void);
void display_dsi_isr(void);
/* Weak hook called at the end of each refresh (from the DSI interrupt). */
void display_refresh_done_hook(void);

#endif
