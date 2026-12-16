/* Millisecond time base built on LPTIM2 counting LSE/LSI at 32.768 kHz.
 * The 16-bit counter is extended in software, so time_ticks() must be
 * called at least every 2 s (every wait loop here does). */
#include "timebase.h"
#include "regs.h"

#define LPTIM2_BASE 0x40009400u

static uint32_t high;
static uint16_t last;

void timebase_init(void)
{
    RCC_APB1ENR2 |= (1u << 5);                  /* LPTIM2EN */
    LPTIM_CR(LPTIM2_BASE) = 0;
    LPTIM_CFGR(LPTIM2_BASE) = 0;
    LPTIM_CR(LPTIM2_BASE) = 1u;                 /* ENABLE */
    LPTIM_ARR(LPTIM2_BASE) = 0xFFFFu;
    for (uint32_t t = 0; t < 100000u && !(LPTIM_ISR(LPTIM2_BASE) & (1u << 4)); t++) {
    }                                           /* ARROK */
    LPTIM_ICR(LPTIM2_BASE) = 0x7Fu;
    LPTIM_CR(LPTIM2_BASE) |= (1u << 2);         /* CNTSTRT: continuous */
    high = 0;
    last = 0;
}

uint32_t time_ticks(void)
{
    uint32_t primask;
    __asm volatile ("mrs %0, primask\n cpsid i" : "=r" (primask) :: "memory");
    uint16_t now = (uint16_t)LPTIM_CNT(LPTIM2_BASE);
    if (now < last) {
        high += 0x10000u;
    }
    last = now;
    uint32_t t = high | now;
    __asm volatile ("msr primask, %0" :: "r" (primask) : "memory");
    return t;
}

uint32_t time_ms(void)
{
    return (uint32_t)(((uint64_t)time_ticks() * 1000u) >> 15);
}

void delay_ms(uint32_t ms)
{
    uint32_t start = time_ticks();
    uint32_t need = (ms * 4096u) / 125u + 1u;          /* ms * 32768 / 1000, ms < 1e6 */
    /* Bounded: also stops after a large number of polls if the timer is dead. */
    for (uint32_t polls = 0; time_ticks() - start < need && polls < 50000000u; polls++) {
    }
}
