/* Millisecond time base built on LPTIM2, clocked from LSE (32.768 kHz) or,
 * if the crystal does not start, from LSI (32 kHz on the STM32L4+), divided
 * by 8 (CFGR.PRESC): 4096 ticks per second with LSE.
 *
 * The 16-bit counter wraps every 16 s and is extended to 32 bits with the
 * auto-reload match flag (ARRM): the LPTIM2 interrupt (IRQ 66) counts each
 * wrap, and time_ticks() also checks the flag itself, so the count stays
 * right with or without the interrupt enabled. Without the interrupt,
 * time_ticks() must be called at least every 16 s (every wait loop here
 * does); timebase_enable_irq() removes that limit (RTOS builds).
 *
 * Clock source: RCC_CCIPR.LPTIM2SEL resets to PCLK, which would count at
 * the bus clock; it is set to LSE (11) or LSI (01) here (RM0432 6.4.28).
 */
#include "timebase.h"
#include "regs.h"

#define LPTIM2_BASE   0x40009400u
#define LPTIM_IER(b)  REG32((b) + 0x08)
#define LPTIM_ARRM    (1u << 1)
#define IRQ_LPTIM2    66u

#define RCC_CCIPR     REG32(0x40021088u)
#define RCC_BDCR      REG32(0x40021090u)
#define RCC_CSR       REG32(0x40021094u)
#define PWR_CR1       REG32(0x40007000u)

#define PRESC_DIV     8u
#define CFGR_PRESC_8  (3u << 9)

static volatile uint32_t high;
static uint32_t hz = 32768u / PRESC_DIV;

uint32_t timebase_hz(void)
{
    return hz;
}

static void select_clock(void)
{
    RCC_APB1ENR1 |= (1u << 28);                 /* PWREN */
    PWR_CR1 |= (1u << 8);                       /* DBP: backup domain write access */
    RCC_BDCR |= 1u;                             /* LSEON */
    uint32_t t = 0;
    while (!(RCC_BDCR & 2u) && t < 2000000u) {  /* LSERDY; a crystal can take ~1 s */
        t++;
    }
    if (RCC_BDCR & 2u) {
        RCC_CCIPR = (RCC_CCIPR & ~(3u << 20)) | (3u << 20);   /* LPTIM2SEL = LSE */
        hz = 32768u / PRESC_DIV;
    } else {
        RCC_CSR |= 1u;                          /* LSION */
        for (t = 0; t < 100000u && !(RCC_CSR & 2u); t++) {
        }
        RCC_CCIPR = (RCC_CCIPR & ~(3u << 20)) | (1u << 20);   /* LPTIM2SEL = LSI */
        hz = 32000u / PRESC_DIV;
    }
}

void timebase_init(void)
{
    select_clock();
    RCC_APB1ENR2 |= (1u << 5);                  /* LPTIM2EN */
    LPTIM_CR(LPTIM2_BASE) = 0;
    LPTIM_CFGR(LPTIM2_BASE) = CFGR_PRESC_8;     /* CFGR is written while disabled */
    LPTIM_CR(LPTIM2_BASE) = 1u;                 /* ENABLE */
    LPTIM_ARR(LPTIM2_BASE) = 0xFFFFu;
    for (uint32_t t = 0; t < 100000u && !(LPTIM_ISR(LPTIM2_BASE) & (1u << 4)); t++) {
    }                                           /* ARROK */
    LPTIM_ICR(LPTIM2_BASE) = 0x7Fu;
    LPTIM_CR(LPTIM2_BASE) |= (1u << 2);         /* CNTSTRT: continuous */
    high = 0;
}

void timebase_enable_irq(unsigned priority_bits)
{
    *(volatile uint8_t *)(0xE000E400u + IRQ_LPTIM2) = (uint8_t)priority_bits;
    LPTIM_CR(LPTIM2_BASE) &= ~1u;               /* IER may only be written while disabled */
    LPTIM_IER(LPTIM2_BASE) = LPTIM_ARRM;
    LPTIM_CR(LPTIM2_BASE) |= 1u;
    LPTIM_CR(LPTIM2_BASE) |= (1u << 2);         /* CNTSTRT again after re-enabling */
    nvic_enable(IRQ_LPTIM2);
}

uint32_t timebase_lse(void)
{
    return hz == 32768u / PRESC_DIV;
}

/* The counter runs from an asynchronous clock: read until two reads agree. */
static uint16_t read_cnt(void)
{
    uint16_t a, b;
    int n = 0;
    do {
        a = (uint16_t)LPTIM_CNT(LPTIM2_BASE);
        b = (uint16_t)LPTIM_CNT(LPTIM2_BASE);
    } while (a != b && ++n < 8);
    return b;
}

/* Call with interrupts disabled. A wrap has happened when ARRM is set and
 * the counter has already restarted from 0 (it still reads 0xFFFF for one
 * tick right after the match). */
static void account_wrap(uint16_t cnt)
{
    if ((LPTIM_ISR(LPTIM2_BASE) & LPTIM_ARRM) && cnt < 0x8000u) {
        LPTIM_ICR(LPTIM2_BASE) = LPTIM_ARRM;
        high += 0x10000u;
    }
}

void LPTIM2_IRQHandler(void)
{
    uint32_t primask;
    __asm volatile ("mrs %0, primask\n cpsid i" : "=r" (primask) :: "memory");
    account_wrap(read_cnt());
    if ((LPTIM_ISR(LPTIM2_BASE) & LPTIM_ARRM) && read_cnt() >= 0x8000u) {
        /* Still at 0xFFFF: wait for the restart, at most one tick. */
        for (int i = 0; i < 1000 && read_cnt() >= 0x8000u; i++) {
        }
        account_wrap(read_cnt());
    }
    __asm volatile ("msr primask, %0" :: "r" (primask) : "memory");
}

uint32_t time_ticks(void)
{
    uint32_t primask;
    __asm volatile ("mrs %0, primask\n cpsid i" : "=r" (primask) :: "memory");
    uint16_t now = read_cnt();
    account_wrap(now);
    uint32_t t = high | now;
    __asm volatile ("msr primask, %0" :: "r" (primask) : "memory");
    return t;
}

uint32_t time_ms(void)
{
    return (uint32_t)((uint64_t)time_ticks() * 1000u / hz);
}

/* Busy wait; usable before an RTOS runs. */
void delay_ms_busy(uint32_t ms)
{
    uint32_t start = time_ticks();
    uint32_t need = (uint32_t)((uint64_t)ms * hz / 1000u) + 1u;
    /* Bounded: also stops after a large number of polls if the timer is dead. */
    for (uint32_t polls = 0; time_ticks() - start < need && polls < 50000000u; polls++) {
    }
}

/* Weak so an RTOS build can sleep the calling task instead of spinning. */
__attribute__((weak)) void delay_ms(uint32_t ms)
{
    delay_ms_busy(ms);
}
