/* Startup code and vector table for STM32L4R9 (16 system + 95 IRQ vectors). */
#include <stdint.h>
#include "regs.h"
#include "uart.h"

extern uint32_t _estack;
extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss;

int main(void);

void Reset_Handler(void);
void Default_Handler(void);

/* Weak hook: an OS can record the fault (for example in a crash log that
 * survives the reset) before the message below is printed. */
__attribute__((weak)) void fault_hook(const char *name) { (void)name; }

static void fault(const char *name)
{
    fault_hook(name);
    uart_puts("\nGTS2:FAULT:");
    uart_puts(name);
    uart_puts("\n");
    for (;;) {
    }
}

void NMI_Handler(void)        { fault("NMI"); }
void HardFault_Handler(void)  { fault("HARDFAULT"); }
void MemManage_Handler(void)  { fault("MEMMANAGE"); }
void BusFault_Handler(void)   { fault("BUSFAULT"); }
void UsageFault_Handler(void) { fault("USAGEFAULT"); }
void Default_Handler(void)    { fault("UNEXPECTED_IRQ"); }

void SVC_Handler(void)        __attribute__((weak, alias("Default_Handler")));
void DebugMon_Handler(void)   __attribute__((weak, alias("Default_Handler")));
void PendSV_Handler(void)     __attribute__((weak, alias("Default_Handler")));
void SysTick_Handler(void)    __attribute__((weak, alias("Default_Handler")));

/* Peripheral handlers used by the drivers (irq.c); weak so a firmware
 * without them still links. */
void EXTI1_IRQHandler(void)     __attribute__((weak, alias("Default_Handler")));
void EXTI15_10_IRQHandler(void) __attribute__((weak, alias("Default_Handler")));
void DSI_IRQHandler(void)       __attribute__((weak, alias("Default_Handler")));
void USART2_IRQHandler(void)    __attribute__((weak, alias("Default_Handler")));
void UART4_IRQHandler(void)     __attribute__((weak, alias("Default_Handler")));
void LPTIM1_IRQHandler(void)    __attribute__((weak, alias("Default_Handler")));
void LPTIM2_IRQHandler(void)    __attribute__((weak, alias("Default_Handler")));

#define NUM_IRQS 95

typedef void (*vector_t)(void);

__attribute__((section(".isr_vector"), used))
const vector_t vector_table[16 + NUM_IRQS] = {
    (vector_t)(uintptr_t)&_estack,
    Reset_Handler,
    NMI_Handler,
    HardFault_Handler,
    MemManage_Handler,
    BusFault_Handler,
    UsageFault_Handler,
    0, 0, 0, 0,
    SVC_Handler,
    DebugMon_Handler,
    0,
    PendSV_Handler,
    SysTick_Handler,
    /* IRQ numbers: EXTI1 = 7, USART2 = 38, EXTI15_10 = 40, UART4 = 52, LPTIM1 = 65,
     * LPTIM2 = 66,
     * DSI = 78 (the vector the stock firmware uses for the DSI host).
     * Ranges are split so no entry is initialised twice. */
    [16 ... 16 + 6]              = Default_Handler,
    [16 + 7]                     = EXTI1_IRQHandler,
    [16 + 8 ... 16 + 37]         = Default_Handler,
    [16 + 38]                    = USART2_IRQHandler,
    [16 + 39]                    = Default_Handler,
    [16 + 40]                    = EXTI15_10_IRQHandler,
    [16 + 41 ... 16 + 51]        = Default_Handler,
    [16 + 52]                    = UART4_IRQHandler,
    [16 + 53 ... 16 + 64]        = Default_Handler,
    [16 + 65]                    = LPTIM1_IRQHandler,
    [16 + 66]                    = LPTIM2_IRQHandler,
    [16 + 67 ... 16 + 77]        = Default_Handler,
    [16 + 78]                    = DSI_IRQHandler,
    [16 + 79 ... 16 + NUM_IRQS - 1] = Default_Handler,
};

void Reset_Handler(void)
{
    uint32_t *src = &_sidata;
    for (uint32_t *dst = &_sdata; dst < &_edata;) {
        *dst++ = *src++;
    }
    for (uint32_t *dst = &_sbss; dst < &_ebss;) {
        *dst++ = 0;
    }

    SCB_VTOR = (uint32_t)vector_table;   /* 0x08000000 or 0x08011000 (app image) */
    SCB_CPACR |= (0xFu << 20);   /* enable FPU (CP10/CP11) */

    main();
    for (;;) {
    }
}

/* Header the stock bootloader is expected to look for (see
 * docs/BOOTLOADER.md). Only used by linker_app.ld; with linker.ld the
 * section is placed after the vector table and is harmless. */
__attribute__((section(".boot_header"), used))
const uint32_t gts2_boot_header[2] = {
    0x87654321u,                    /* magic, as in the stock application */
    0u,                             /* length word: see BOOTLOADER.md (meaning unconfirmed) */
};
