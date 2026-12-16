/* Minimal STM32L4R9 register definitions (RM0432). No vendor headers needed. */
#ifndef GTS2_REGS_H
#define GTS2_REGS_H

#include <stdint.h>

#define REG32(addr) (*(volatile uint32_t *)(uintptr_t)(addr))

/* RCC */
#define RCC_BASE        0x40021000u
#define RCC_CR          REG32(RCC_BASE + 0x00)
#define RCC_CFGR        REG32(RCC_BASE + 0x08)
#define RCC_PLLCFGR     REG32(RCC_BASE + 0x0C)
#define RCC_AHB1ENR     REG32(RCC_BASE + 0x48)
#define RCC_AHB2ENR     REG32(RCC_BASE + 0x4C)
#define RCC_AHB3ENR     REG32(RCC_BASE + 0x50)
#define RCC_CRRCR       REG32(RCC_BASE + 0x98)
#define RCC_APB1ENR1    REG32(RCC_BASE + 0x58)
#define RCC_APB1ENR2    REG32(RCC_BASE + 0x5C)
#define RCC_APB2ENR     REG32(RCC_BASE + 0x60)

/* PWR / FLASH interface */
#define PWR_CR5         REG32(0x40007000u + 0x80)
#define FLASH_ACR       REG32(0x40022000u + 0x00)

/* DBGMCU */
#define DBGMCU_IDCODE   REG32(0xE0042000u)

/* RNG */
#define RNG_CR          REG32(0x50060800u + 0x00)
#define RNG_SR          REG32(0x50060800u + 0x04)
#define RNG_DR          REG32(0x50060800u + 0x08)

/* LPTIM1 */
#define LPTIM1_BASE     0x40007C00u
#define LPTIM_ISR(b)    REG32((b) + 0x00)
#define LPTIM_ICR(b)    REG32((b) + 0x04)
#define LPTIM_CFGR(b)   REG32((b) + 0x0C)
#define LPTIM_CR(b)     REG32((b) + 0x10)
#define LPTIM_ARR(b)    REG32((b) + 0x18)
#define LPTIM_CNT(b)    REG32((b) + 0x1C)

/* GPIO */
#define DSI_LPCR        REG32(DSI_BASE + 0x14)
#define DSI_CLTCR       REG32(DSI_BASE + 0x98)
#define DSI_DLTCR       REG32(DSI_BASE + 0x9C)
#define DSI_WPCR0       REG32(DSI_BASE + 0x418)
#define GPIOB_BASE      0x48000400u
#define GPIOF_BASE      0x48001400u
#define GPIOG_BASE      0x48001800u
#define GPIO_MODER(b)   REG32((b) + 0x00)
#define GPIO_OTYPER(b)  REG32((b) + 0x04)
#define GPIO_PUPDR(b)   REG32((b) + 0x0C)
#define GPIO_IDR(b)     REG32((b) + 0x10)
#define GPIO_ODR(b)     REG32((b) + 0x14)
#define GPIO_BSRR(b)    REG32((b) + 0x18)
#define GPIO_AFRL(b)    REG32((b) + 0x20)
#define GPIO_AFRH(b)    REG32((b) + 0x24)

/* SYSCFG / EXTI (bank 1) */
#define SYSCFG_EXTICR(n) REG32(0x40010000u + 0x08 + 4u * (n))
#define EXTI_IMR1       REG32(0x40010400u + 0x00)
#define EXTI_RTSR1      REG32(0x40010400u + 0x08)
#define EXTI_FTSR1      REG32(0x40010400u + 0x0C)
#define EXTI_PR1        REG32(0x40010400u + 0x14)

/* NVIC */
#define NVIC_ISER(n)    REG32(0xE000E100u + 4u * (n))
#define NVIC_ICER(n)    REG32(0xE000E180u + 4u * (n))
#define NVIC_ICPR(n)    REG32(0xE000E280u + 4u * (n))

static inline void nvic_enable(unsigned irq)  { NVIC_ICPR(irq >> 5) = 1u << (irq & 31); NVIC_ISER(irq >> 5) = 1u << (irq & 31); }
static inline void nvic_disable(unsigned irq) { NVIC_ICER(irq >> 5) = 1u << (irq & 31); }

#define IRQ_EXTI1       7u
#define IRQ_EXTI15_10   40u
#define IRQ_DSI         78u   /* vector used by the stock firmware for DSI */
#define IRQ_DMA2D       90u
#define IRQ_LTDC        91u

/* LTDC */
#define LTDC_BASE       0x40016800u
#define LTDC_SSCR       REG32(LTDC_BASE + 0x08)
#define LTDC_BPCR       REG32(LTDC_BASE + 0x0C)
#define LTDC_AWCR       REG32(LTDC_BASE + 0x10)
#define LTDC_TWCR       REG32(LTDC_BASE + 0x14)
#define LTDC_GCR        REG32(LTDC_BASE + 0x18)
#define LTDC_SRCR       REG32(LTDC_BASE + 0x24)
#define LTDC_BCCR       REG32(LTDC_BASE + 0x2C)
#define LTDC_L1CR       REG32(LTDC_BASE + 0x84)
#define LTDC_L1WHPCR    REG32(LTDC_BASE + 0x88)
#define LTDC_L1WVPCR    REG32(LTDC_BASE + 0x8C)
#define LTDC_L1PFCR     REG32(LTDC_BASE + 0x94)
#define LTDC_L1CACR     REG32(LTDC_BASE + 0x98)
#define LTDC_L1DCCR     REG32(LTDC_BASE + 0x9C)
#define LTDC_L1BFCR     REG32(LTDC_BASE + 0xA0)
#define LTDC_L1CFBAR    REG32(LTDC_BASE + 0xAC)
#define LTDC_L1CFBLR    REG32(LTDC_BASE + 0xB0)
#define LTDC_L1CFBLNR   REG32(LTDC_BASE + 0xB4)

/* DSI host + wrapper */
#define DSI_BASE        0x40016C00u
#define DSI_CR          REG32(DSI_BASE + 0x004)
#define DSI_CCR         REG32(DSI_BASE + 0x008)
#define DSI_LVCIDR      REG32(DSI_BASE + 0x00C)
#define DSI_LCOLCR      REG32(DSI_BASE + 0x010)
#define DSI_PCR         REG32(DSI_BASE + 0x02C)
#define DSI_MCR         REG32(DSI_BASE + 0x034)
#define DSI_LCCR        REG32(DSI_BASE + 0x064)
#define DSI_CMCR        REG32(DSI_BASE + 0x068)
#define DSI_GHCR        REG32(DSI_BASE + 0x06C)
#define DSI_GPDR        REG32(DSI_BASE + 0x070)
#define DSI_GPSR        REG32(DSI_BASE + 0x074)
#define DSI_CLCR        REG32(DSI_BASE + 0x094)
#define DSI_PCONFR      REG32(DSI_BASE + 0x0A4)
#define DSI_WCFGR       REG32(DSI_BASE + 0x400)
#define DSI_WCR         REG32(DSI_BASE + 0x404)
#define DSI_WIER        REG32(DSI_BASE + 0x408)
#define DSI_WISR        REG32(DSI_BASE + 0x40C)
#define DSI_WIFCR       REG32(DSI_BASE + 0x410)
#define DSI_WRPCR       REG32(DSI_BASE + 0x430)

/* DMA2D (Chrom-ART) */
#define DMA2D_BASE      0x4002B000u
#define DMA2D_CR        REG32(DMA2D_BASE + 0x00)
#define DMA2D_ISR       REG32(DMA2D_BASE + 0x04)
#define DMA2D_IFCR      REG32(DMA2D_BASE + 0x08)
#define DMA2D_OPFCCR    REG32(DMA2D_BASE + 0x34)
#define DMA2D_OCOLR     REG32(DMA2D_BASE + 0x38)
#define DMA2D_OMAR      REG32(DMA2D_BASE + 0x3C)
#define DMA2D_OOR       REG32(DMA2D_BASE + 0x40)
#define DMA2D_NLR       REG32(DMA2D_BASE + 0x44)

/* Memories */
#define PSRAM_BASE      0x60000000u

/* Peripheral bases */
#define USART1_BASE     0x40013800u
#define USART2_BASE     0x40004400u
#define USART3_BASE     0x40004800u
#define UART4_BASE      0x40004C00u
#define LPUART1_BASE    0x40008000u
#define I2C1_BASE       0x40005400u
#define I2C2_BASE       0x40005800u
#define I2C3_BASE       0x40005C00u
#define I2C4_BASE       0x40008400u

/* USART (v2 IP) */
#define USART_CR1(b)    REG32((b) + 0x00)
#define USART_BRR(b)    REG32((b) + 0x0C)
#define USART_ISR(b)    REG32((b) + 0x1C)
#define USART_TDR(b)    REG32((b) + 0x28)
#define USART_CR1_UE    (1u << 0)
#define USART_CR1_TE    (1u << 3)
#define USART_ISR_TXE   (1u << 7)

/* I2C (v2 IP) */
#define I2C_CR1(b)      REG32((b) + 0x00)
#define I2C_CR2(b)      REG32((b) + 0x04)
#define I2C_TIMINGR(b)  REG32((b) + 0x10)
#define I2C_ISR(b)      REG32((b) + 0x18)
#define I2C_ICR(b)      REG32((b) + 0x1C)
#define I2C_RXDR(b)     REG32((b) + 0x24)
#define I2C_TXDR(b)     REG32((b) + 0x28)

#define I2C_CR1_PE      (1u << 0)
#define I2C_CR2_RD_WRN  (1u << 10)
#define I2C_CR2_START   (1u << 13)
#define I2C_CR2_STOP    (1u << 14)
#define I2C_CR2_AUTOEND (1u << 25)
#define I2C_ISR_TXIS    (1u << 1)
#define I2C_ISR_RXNE    (1u << 2)
#define I2C_ISR_NACKF   (1u << 4)
#define I2C_ISR_STOPF   (1u << 5)
#define I2C_ISR_TC      (1u << 6)
#define I2C_ISR_BUSY    (1u << 15)
#define I2C_ICR_NACKCF  (1u << 4)
#define I2C_ICR_STOPCF  (1u << 5)

/* System control block */
#define SCB_CPACR       REG32(0xE000ED88u)
#define SCB_VTOR        REG32(0xE000ED08u)

#endif
