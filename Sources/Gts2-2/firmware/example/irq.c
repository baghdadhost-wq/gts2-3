/* Interrupt handlers shared by several drivers. */
#include "regs.h"
#include "display.h"
#include "touch.h"
#include "key.h"

void EXTI1_IRQHandler(void)
{
    if (EXTI_PR1 & (1u << 1)) {
        EXTI_PR1 = 1u << 1;
        touch_isr();
    }
}

void EXTI15_10_IRQHandler(void)
{
    uint32_t pr = EXTI_PR1 & 0xFC00u;
    EXTI_PR1 = pr;
    if (pr & (1u << 10)) {
        key_isr();
    }
    if (pr & (1u << 11)) {
        display_te_isr();
    }
}

void DSI_IRQHandler(void)
{
    display_dsi_isr();
}
