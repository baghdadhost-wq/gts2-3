/* System clock: PLL 120 MHz (RM0432 "range 1 boost" sequence).
 *
 * The stock firmware runs at 120 MHz from MSI 48 MHz (range 11) with
 * PLLM = /12, PLLN = 60, PLLR = /2 (RCC_PLLCFGR = 0x39003CB1). This code
 * reaches the same VCO (240 MHz) from MSI 4 MHz with PLLM = /1. When the
 * stock bootloader has already switched SYSCLK to the PLL, the PLL must not
 * be reprogrammed while it is in use, so the function returns early. */
#include "clock.h"
#include "regs.h"

#define WAIT_LIMIT 1000000u

static int wait_set(volatile uint32_t *reg, uint32_t mask, uint32_t value)
{
    for (uint32_t t = 0; t < WAIT_LIMIT; t++) {
        if ((*reg & mask) == value) {
            return 0;
        }
    }
    return -1;
}

int clock_init_120mhz(void)
{
    if ((RCC_CFGR & 0xCu) == 0xCu && (RCC_CR & (1u << 25))) {
        return 0;                                /* already on the PLL (bootloader) */
    }
    RCC_APB1ENR1 |= (1u << 28);                  /* PWREN */
    PWR_CR5 &= ~(1u << 8);                       /* R1MODE = 0: range 1 boost */

    FLASH_ACR = (FLASH_ACR & ~0xFu) | 5u;        /* 5 wait states */
    if ((FLASH_ACR & 0xFu) != 5u) {
        return -1;
    }

    /* PLLSRC = MSI, PLLM = /1, PLLN = 60, PLLR = /2, PLLREN */
    RCC_PLLCFGR = (1u << 0) | (0u << 4) | (60u << 8) | (0u << 25) | (1u << 24);
    RCC_CR |= (1u << 24);                        /* PLLON */
    if (wait_set(&RCC_CR, 1u << 25, 1u << 25)) { /* PLLRDY */
        return -2;
    }

    /* Above 80 MHz: switch with AHB /2, then restore /1 (RM0432 6.2.10). */
    RCC_CFGR = (RCC_CFGR & ~(0xFu << 4)) | (0x8u << 4);
    RCC_CFGR = (RCC_CFGR & ~0x3u) | 0x3u;        /* SW = PLL */
    if (wait_set(&RCC_CFGR, 0xCu, 0xCu)) {       /* SWS = PLL */
        return -3;
    }
    for (volatile uint32_t d = 0; d < 1000u; d++) {
    }
    RCC_CFGR &= ~(0xFu << 4);                    /* HPRE = /1 */
    return 0;
}
