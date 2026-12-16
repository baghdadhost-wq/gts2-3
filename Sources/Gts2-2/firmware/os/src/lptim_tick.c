/*
 * FreeRTOS tick and tickless idle on LPTIM1 (32.768 kHz LSE), replacing
 * SysTick. The stock firmware also drives its RTOS tick from LPTIM1
 * (docs/HARDWARE.md, section 3a).
 *
 * Why: SysTick counts the 120 MHz core clock in 24 bits, so a tickless
 * sleep lasts at most 139 ms. LPTIM1 counts LSE / 8 = 4096 Hz in 16 bits,
 * 4 counts per RTOS tick (configTICK_RATE_HZ = 1024), so one sleep can
 * last ~16 s. LPTIM1 also keeps counting in Stop modes; SysTick does not.
 *
 * How: the counter runs freely (ARR = 0xFFFF). Each tick boundary is a
 * compare (CMP) value; the compare-match interrupt (CMPM, IRQ 65) moves CMP
 * to the next boundary and advances the kernel tick. For a tickless sleep
 * CMP is set to the expected wake-up boundary instead, and on wake-up the
 * elapsed whole ticks are stepped at once.
 *
 * NOTE(real hardware): the sleep is a plain WFI (Sleep mode). Stop 2 mode
 * would save much more but needs the wake-up sources (touch, key, UART,
 * DSI) checked on the watch first.
 * If LSE does not start, LPTIM1 runs from LSI (32 kHz): RTOS delays are
 * then 2.4 % long; wall time (uptime_ms) stays right (timebase_hz()).
 */
#include "FreeRTOS.h"
#include "task.h"

#include "regs.h"
#include "timebase.h"

#define LPT            0x40007C00u
#define LPT_ISR        REG32(LPT + 0x00)
#define LPT_ICR        REG32(LPT + 0x04)
#define LPT_IER        REG32(LPT + 0x08)
#define LPT_CFGR       REG32(LPT + 0x0C)
#define LPT_CR         REG32(LPT + 0x10)
#define LPT_CMP        REG32(LPT + 0x14)
#define LPT_ARR        REG32(LPT + 0x18)
#define LPT_CNT        REG32(LPT + 0x1C)
#define ISR_CMPM       (1u << 0)
#define ISR_CMPOK      (1u << 3)
#define ISR_ARROK      (1u << 4)
#define IRQ_LPTIM1     65u
#define RCC_CCIPR      REG32(0x40021088u)

#define CPT            4u                      /* counts per tick: 32768 / 8 / 1024 */
#define MAX_IDLE_TICKS 15000u                  /* 14.6 s: well inside the 16-bit counter */
#define CFGR_PRESC_8   (3u << 9)

#define NVIC_ISPR(n)   REG32(0xE000E200u + 4u * (n))
#define NVIC_ICPR_(n)  REG32(0xE000E280u + 4u * (n))
#define SCB_ICSR       REG32(0xE000ED04u)

static uint16_t tick_base;                     /* counter value at the last tick boundary */
static int cmp_written;

static uint16_t cnt(void)
{
    uint16_t a, b;
    int n = 0;
    do {
        a = (uint16_t)LPT_CNT;
        b = (uint16_t)LPT_CNT;
    } while (a != b && ++n < 8);
    return b;
}

/* Programs CMP = tick_base + offset (offset < 65536). Returns 0 when the
 * match is still ahead of the counter, -1 when the counter is already there. */
static int set_cmp(uint32_t offset)
{
    if (cmp_written) {
        for (uint32_t t = 0; t < 100000u && !(LPT_ISR & ISR_CMPOK); t++) {
        }
        LPT_ICR = ISR_CMPOK;
    }
    LPT_CMP = (uint16_t)(tick_base + offset);
    cmp_written = 1;
    uint16_t elapsed = (uint16_t)(cnt() - tick_base);
    return elapsed >= offset ? -1 : 0;
}

void vPortSetupTimerInterrupt(void)
{
    /* LPTIM1 clock: LSE if timebase_init() found it running, else LSI. */
    RCC_CCIPR = (RCC_CCIPR & ~(3u << 18)) | ((timebase_lse() ? 3u : 1u) << 18);
    RCC_APB1ENR1 |= (1u << 31);                /* LPTIM1EN */
    LPT_CR = 0;
    LPT_CFGR = CFGR_PRESC_8;                   /* CFGR and IER are written while disabled */
    LPT_IER = ISR_CMPM;
    LPT_CR = 1u;                               /* ENABLE */
    LPT_ARR = 0xFFFFu;
    for (uint32_t t = 0; t < 100000u && !(LPT_ISR & ISR_ARROK); t++) {
    }
    LPT_ICR = 0x7Fu;
    cmp_written = 0;
    tick_base = 0;
    (void)set_cmp(CPT);
    LPT_CR |= (1u << 2);                       /* CNTSTRT: continuous */
    *(volatile uint8_t *)(0xE000E400u + IRQ_LPTIM1) = configKERNEL_INTERRUPT_PRIORITY;
    nvic_enable(IRQ_LPTIM1);
}

/* Moves the compare to the next boundary after now; pends the interrupt
 * again if that boundary was already passed while we were writing. */
static void arm_next(void)
{
    if (set_cmp(CPT) != 0) {
        NVIC_ISPR(IRQ_LPTIM1 >> 5) = 1u << (IRQ_LPTIM1 & 31u);
    }
}

void LPTIM1_IRQHandler(void)
{
    if (LPT_ISR & ISR_CMPM) {
        LPT_ICR = ISR_CMPM;
    }
    uint16_t elapsed = (uint16_t)(cnt() - tick_base);
    uint32_t ticks = elapsed / CPT;
    if (ticks == 0) {
        arm_next();
        return;
    }
    tick_base = (uint16_t)(tick_base + ticks * CPT);
    arm_next();
    UBaseType_t s = portSET_INTERRUPT_MASK_FROM_ISR();
    int yield = 0;
    for (uint32_t i = 0; i < ticks; i++) {
        if (xTaskIncrementTick() != pdFALSE) {
            yield = 1;
        }
    }
    portCLEAR_INTERRUPT_MASK_FROM_ISR(s);
    if (yield) {
        SCB_ICSR = (1u << 28);                 /* PENDSVSET */
    }
}

void vPortSuppressTicksAndSleep(TickType_t expected)
{
    if (expected > MAX_IDLE_TICKS) {
        expected = MAX_IDLE_TICKS;
    }
    __asm volatile ("cpsid i" ::: "memory");
    /* Keep the compare below the counter wrap: CMP is never set to a value
     * smaller than CNT. In the emulator such a compare woke the CPU on every
     * tick until the counter wrapped (measured: ~1000 wake-ups/s for the last
     * 6 s of each 16 s period). It costs one extra wake-up per 16 s. */
    uint32_t to_wrap = (0xFFFFu - tick_base) / CPT;
    if (to_wrap == 0) {
        to_wrap = 1;
    }
    if (expected > to_wrap) {
        expected = to_wrap;
    }
    __asm volatile ("dsb\n isb" ::: "memory");
    if (eTaskConfirmSleepModeStatus() == eAbortSleep) {
        __asm volatile ("cpsie i" ::: "memory");
        return;
    }
    int passed = set_cmp(expected * CPT) != 0;
    if (!passed) {
        __asm volatile ("dsb" ::: "memory");
        __asm volatile ("wfi");
        __asm volatile ("isb" ::: "memory");
        configPOST_SLEEP_PROCESSING(expected);
    }

    /* Count what elapsed while asleep; the tick interrupt must not count it again. */
    uint16_t elapsed = (uint16_t)(cnt() - tick_base);
    uint32_t ticks = elapsed / CPT;
    if (ticks > expected) {
        ticks = expected;
    }
    LPT_ICR = ISR_CMPM;
    NVIC_ICPR_(IRQ_LPTIM1 >> 5) = 1u << (IRQ_LPTIM1 & 31u);
    tick_base = (uint16_t)(tick_base + ticks * CPT);
    arm_next();
    if (ticks) {
        vTaskStepTick(ticks);
    }
    __asm volatile ("cpsie i" ::: "memory");
}
