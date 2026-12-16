/* DSI host + LTDC + panel driver for the GTS 2. Every wait is bounded. */
#include "display.h"
#include "board.h"
#include "gpio.h"
#include "timebase.h"

display_stats_t display_stats;

/* Called from the DSI interrupt at the end of every refresh. Weak no-op
 * here; an RTOS build overrides it to wake the task waiting for the frame. */
__attribute__((weak)) void display_refresh_done_hook(void) {}
static uint16_t *framebuffer;

#define DSI_TIMEOUT        100000u

/* GPSR bits */
#define GPSR_CMDFE   (1u << 0)
#define GPSR_PWRFE   (1u << 2)
#define GPSR_PRDFE   (1u << 4)
/* WISR bits */
#define WISR_TEIF    (1u << 0)
#define WISR_ERIF    (1u << 1)
#define WISR_PLLLS   (1u << 8)
#define WISR_RRS     (1u << 12)
/* WCR bits */
#define WCR_LTDCEN   (1u << 2)
#define WCR_DSIEN    (1u << 3)

static int wait_set(volatile uint32_t *reg, uint32_t mask)
{
    for (uint32_t t = 0; t < DSI_TIMEOUT; t++) {
        if ((*reg & mask) == mask) {
            return 0;
        }
    }
    return -1;
}

/* ------------------------------------------------------------ DSI host */

int dsi_host_init(void)
{
    /*
     * LTDC pixel clock: the stock firmware sets PLLSAI2 M=12, N=25, R=/6
     * (RCC_PLLSAI2CFGR = 0x050019B0) and leaves RCC_CCIPR2 at reset; see
     * docs/DRIVERS.md. The DSI PLL below runs from HSE.
     */
    RCC_APB2ENR |= (1u << 26) | (1u << 27);            /* LTDCEN, DSIEN */

    DSI_WRPCR |= (1u << 24);                           /* REGEN */
    if (wait_set(&DSI_WISR, WISR_RRS) != 0) {
        return -1;
    }
    /*
     * Values as programmed by the stock firmware (register dump from the
     * emulator, docs/DRIVERS.md): DSI PLL from the 8 MHz HSE, NDIV = 108,
     * IDF = /2, ODF = /4 -> VCO 864 MHz, 216 Mbit/s on one data lane
     * (UIX4 = 18 in WPCR0 matches this rate).
     */
    DSI_WPCR0 = 0x02880012u;                           /* UIX4 = 18, as stock */
    DSI_WRPCR = (DSI_WRPCR & ~((0x7Fu << 2) | (0xFu << 11) | (3u << 16))) |
                (108u << 2) | (2u << 11) | (2u << 16);
    DSI_WRPCR |= 1u;                                   /* PLLEN */
    if (wait_set(&DSI_WISR, WISR_PLLLS) != 0) {
        return -2;
    }

    DSI_PCONFR = 0x700u;                               /* NL = 1 data lane, SW_TIME = 7 */
    DSI_CLCR = 3u;                                     /* DPCC | ACR (auto clock lane) */
    DSI_CCR = 0x102u;                                  /* TOCKDIV = 1, TXECKDIV = 2 */
    DSI_CLTCR = 0x001F001Fu;                           /* clock lane HS<->LP: 31 */
    DSI_DLTCR = 0x11190000u;                           /* data lane HS2LP 17, LP2HS 25 */
    DSI_LVCIDR = 0;
    DSI_LCOLCR = 0;                                    /* 16-bit RGB565 (config 1) */
    DSI_LPCR = 6u;                                     /* as stock (HSP | VSP) */
    DSI_MCR = 1u;                                      /* CMDM: command mode */
    DSI_LCCR = 0x1BAu;                                 /* max command size, as stock */
    /* WCFGR: DSIM=1 (adapted command), TESRC=1 (external pin), TEPOL=0, AR=0 */
    DSI_WCFGR = (1u << 0) | (1u << 4);
    DSI_CMCR = 0x00073F00u;                            /* short cmds/reads LP, long writes HS */
    DSI_PCR = (1u << 2);                               /* BTAE: bus turnaround (reads) */
    DSI_CR = 1u;                                       /* EN */
    DSI_WCR |= WCR_DSIEN;
    return 0;
}

static int wait_cmd_fifo(void)
{
    return wait_set(&DSI_GPSR, GPSR_CMDFE);
}

int dsi_short_write(uint8_t dt, uint8_t cmd, uint8_t param)
{
    if (wait_cmd_fifo() != 0) {
        return -1;
    }
    DSI_GHCR = dt | ((uint32_t)cmd << 8) | ((uint32_t)param << 16);
    return 0;
}

int dsi_long_write(uint8_t cmd, const uint8_t *data, uint8_t len)
{
    if (wait_cmd_fifo() != 0) {
        return -1;
    }
    /* Payload: cmd followed by len parameter bytes, packed little endian. */
    uint32_t total = (uint32_t)len + 1u;
    uint32_t word = cmd;
    unsigned shift = 8;
    for (uint32_t i = 0; i < len; i++) {
        word |= (uint32_t)data[i] << shift;
        shift += 8;
        if (shift == 32) {
            DSI_GPDR = word;
            word = 0;
            shift = 0;
        }
    }
    if (shift != 0) {
        DSI_GPDR = word;
    }
    DSI_GHCR = 0x39u | ((total & 0xFFu) << 8) | (((total >> 8) & 0xFFu) << 16);
    return 0;
}

int dsi_dcs_read(uint8_t cmd, uint8_t *value)
{
    /* Maximum return packet size = 1, then DCS read (DT 0x06). */
    if (dsi_short_write(0x37, 1, 0) != 0 || dsi_short_write(0x06, cmd, 0) != 0) {
        return -1;
    }
    for (uint32_t t = 0; t < DSI_TIMEOUT; t++) {
        if (!(DSI_GPSR & GPSR_PRDFE)) {               /* read FIFO not empty */
            *value = (uint8_t)DSI_GPDR;
            return 0;
        }
    }
    return -2;
}

int panel_send(const panel_cmd_t *seq, unsigned count)
{
    for (unsigned i = 0; i < count; i++) {
        int r;
        if (seq[i].type == 0x39) {
            r = dsi_long_write(seq[i].cmd, seq[i].data, seq[i].len);
        } else {
            r = dsi_short_write(seq[i].type, seq[i].cmd, seq[i].len ? seq[i].data[0] : 0);
        }
        if (r != 0) {
            return -(int)(i + 1);
        }
        if (seq[i].delay_ms) {
            delay_ms(seq[i].delay_ms);
        }
    }
    return 0;
}

int32_t display_read_id(void)
{
    uint8_t da = 0, db = 0, dc = 0;
    if (dsi_dcs_read(0xDA, &da) != 0 || dsi_dcs_read(0xDB, &db) != 0 || dsi_dcs_read(0xDC, &dc) != 0) {
        return -1;
    }
    return ((int32_t)da << 16) | ((int32_t)db << 8) | dc;
}

/* ------------------------------------------------------------ LTDC */

static void ltdc_init(uint16_t *fb)
{
    LTDC_SSCR = ((PANEL_HSYNC - 1u) << 16) | (PANEL_VSYNC - 1u);
    LTDC_BPCR = (PANEL_ACC_HBP << 16) | PANEL_ACC_VBP;
    LTDC_AWCR = (PANEL_ACC_ACTIVE_W << 16) | PANEL_ACC_ACTIVE_H;
    LTDC_TWCR = (PANEL_TOTAL_W << 16) | PANEL_TOTAL_H;
    LTDC_BCCR = 0;

    LTDC_L1WHPCR = ((PANEL_ACC_HBP + DISPLAY_W) << 16) | (PANEL_ACC_HBP + 1u);
    LTDC_L1WVPCR = ((PANEL_ACC_VBP + DISPLAY_H) << 16) | (PANEL_ACC_VBP + 1u);
    LTDC_L1PFCR = 2u;                                  /* RGB565 */
    LTDC_L1CACR = 0xFFu;
    LTDC_L1DCCR = 0;
    LTDC_L1BFCR = (4u << 8) | 5u;                      /* constant alpha blending */
    LTDC_L1CFBAR = (uint32_t)(uintptr_t)fb;
    LTDC_L1CFBLR = ((DISPLAY_W * 2u) << 16) | (DISPLAY_W * 2u + 3u);
    LTDC_L1CFBLNR = DISPLAY_H;
    LTDC_L1CR = 1u;                                    /* LEN */
    LTDC_SRCR = 1u;                                    /* IMR: reload now */
    LTDC_GCR |= 1u;                                    /* LTDCEN */
}

/* ------------------------------------------------------------ bring-up */

/* Panel reset on PB2, timing as in the stock firmware (0x0802E970):
 * low 15 ms, high, 20 ms before the first DCS command. */
static void panel_reset(void)
{
    gpio_output(PANEL_RST_PORT, PANEL_RST_PIN, 0);
    delay_ms(15);
    gpio_write(PANEL_RST_PORT, PANEL_RST_PIN, 1);
    delay_ms(20);
}

int display_init(uint16_t *fb)
{
    framebuffer = fb;
    display_stats.te_count = 0;
    display_stats.refresh_started = 0;
    display_stats.refresh_done = 0;
    display_stats.missed_te = 0;
    display_stats.busy = 0;
    display_stats.pending = 0;

    panel_reset();
    if (dsi_host_init() != 0) {
        return -1;
    }
    if (panel_send(panel_display_off, PANEL_COUNT(panel_display_off)) != 0) {
        return -2;
    }
    if (panel_send(panel_init_0x009190, PANEL_COUNT(panel_init_0x009190)) != 0) {
        return -3;
    }
    ltdc_init(fb);

    /* End of refresh (ERIF) on IRQ 78. */
    DSI_WIFCR = WISR_ERIF | WISR_TEIF;
    DSI_WIER = WISR_ERIF;
    nvic_enable(IRQ_DSI);

    /* Panel TE on PF11, rising edge, EXTI11 -> IRQ 40. */
    gpio_input(GPIOF_BASE, 11, GPIO_PULL_NONE);   /* stock: no pull */
    exti_setup(GPIOF_BASE, 11, 1, 0);
    nvic_enable(IRQ_EXTI15_10);
    return 0;
}

int display_on(uint8_t brightness)
{
    /* panel_display_on: brightness (0x51) then DISPON (0x29) */
    if (dsi_short_write(0x15, 0x51, brightness) != 0) {
        return -1;
    }
    return panel_send(&panel_display_on[1], 1);
}

int display_off(void)
{
    /* DISPOFF + SLPIN, then (stock 0x0802E8E2) 120 ms and reset low. */
    int rc = panel_send(panel_display_off, PANEL_COUNT(panel_display_off));
    delay_ms(120);
    gpio_write(PANEL_RST_PORT, PANEL_RST_PIN, 0);
    delay_ms(10);
    return rc;
}

uint16_t *display_framebuffer(void)
{
    return framebuffer;
}

void display_flush(void)
{
    display_stats.pending = 1;
}

int display_wait_idle(uint32_t timeout_ms)
{
    uint32_t start = time_ms();
    while (display_stats.pending || display_stats.busy) {
        if (time_ms() - start > timeout_ms) {
            return -1;
        }
    }
    return 0;
}

/* ------------------------------------------------------------ interrupts */

void display_te_isr(void)
{
    display_stats.te_count++;
    if (display_stats.busy) {
        display_stats.missed_te++;
        return;
    }
    if (display_stats.pending) {
        display_stats.pending = 0;
        display_stats.busy = 1;
        display_stats.refresh_started++;
        /* Start one frame transfer from the LTDC through the DSI wrapper. */
        DSI_WCR |= WCR_LTDCEN;
    }
}

void display_dsi_isr(void)
{
    uint32_t isr = DSI_WISR;
    if (isr & WISR_ERIF) {
        DSI_WIFCR = WISR_ERIF;
        display_stats.busy = 0;
        display_stats.refresh_done++;
        display_refresh_done_hook();
    }
    if (isr & WISR_TEIF) {
        DSI_WIFCR = WISR_TEIF;
    }
}
