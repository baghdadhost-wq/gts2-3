#include "gfx.h"
#include "regs.h"

static uint16_t *fb;
static int fb_w, fb_h;

void gfx_init(uint16_t *framebuffer, uint16_t width, uint16_t height)
{
    fb = framebuffer;
    fb_w = width;
    fb_h = height;
}

static int clip(int *x, int *y, int *w, int *h)
{
    if (*x < 0) { *w += *x; *x = 0; }
    if (*y < 0) { *h += *y; *y = 0; }
    if (*x + *w > fb_w) { *w = fb_w - *x; }
    if (*y + *h > fb_h) { *h = fb_h - *y; }
    return *w > 0 && *h > 0;
}

void gfx_fill_rect(int x, int y, int w, int h, uint16_t color)
{
    if (!clip(&x, &y, &w, &h)) {
        return;
    }
    for (int j = 0; j < h; j++) {
        volatile uint16_t *row = &fb[(y + j) * fb_w + x];
        for (int i = 0; i < w; i++) {
            row[i] = color;
        }
    }
}

int gfx_fill_rect_dma2d(int x, int y, int w, int h, uint16_t color)
{
    if (!clip(&x, &y, &w, &h)) {
        return 0;
    }
    RCC_AHB1ENR |= (1u << 17);                        /* DMA2DEN */
    DMA2D_CR = 3u << 16;                              /* MODE = register to memory */
    DMA2D_OPFCCR = 2u;                                /* RGB565 */
    DMA2D_OCOLR = color;
    DMA2D_OMAR = (uint32_t)(uintptr_t)&fb[y * fb_w + x];
    DMA2D_OOR = (uint32_t)(fb_w - w);
    DMA2D_NLR = ((uint32_t)w << 16) | (uint32_t)h;
    DMA2D_IFCR = 0x3Fu;
    DMA2D_CR |= 1u;                                   /* START */
    for (uint32_t t = 0; t < 2000000u; t++) {
        if (!(DMA2D_CR & 1u)) {
            uint32_t isr = DMA2D_ISR;
            DMA2D_IFCR = 0x3Fu;
            return (isr & 1u) ? -2 : 0;               /* TEIF = transfer error */
        }
    }
    DMA2D_CR |= (1u << 2);                            /* ABORT */
    return -1;
}

uint16_t gfx_get_pixel(int x, int y)
{
    if (x < 0 || y < 0 || x >= fb_w || y >= fb_h) {
        return 0;
    }
    return fb[y * fb_w + x];
}
