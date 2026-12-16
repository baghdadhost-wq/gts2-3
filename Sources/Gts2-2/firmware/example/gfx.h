/* Minimal RGB565 drawing on the display framebuffer. */
#ifndef GTS2_GFX_H
#define GTS2_GFX_H

#include <stdint.h>

#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8u) << 8) | (((g) & 0xFCu) << 3) | ((b) >> 3)))
#define COLOR_BLACK  0x0000u
#define COLOR_WHITE  0xFFFFu
#define COLOR_RED    0xF800u
#define COLOR_GREEN  0x07E0u
#define COLOR_BLUE   0x001Fu

void gfx_init(uint16_t *fb, uint16_t width, uint16_t height);
/* CPU fill; clips to the screen. */
void gfx_fill_rect(int x, int y, int w, int h, uint16_t color);
/* DMA2D register-to-memory fill; returns 0 on success, <0 on timeout/error. */
int gfx_fill_rect_dma2d(int x, int y, int w, int h, uint16_t color);
uint16_t gfx_get_pixel(int x, int y);

#endif
