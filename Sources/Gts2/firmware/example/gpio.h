/* Small GPIO/EXTI helpers. */
#ifndef GTS2_GPIO_H
#define GTS2_GPIO_H

#include "regs.h"

#define GPIO_PULL_NONE 0u
#define GPIO_PULL_UP   1u
#define GPIO_PULL_DOWN 2u

static inline void gpio_clock_on(uint32_t port)
{
    RCC_AHB2ENR |= 1u << ((port - 0x48000000u) >> 10);    /* GPIOxEN */
}

static inline void gpio_input(uint32_t port, unsigned pin, uint32_t pull)
{
    gpio_clock_on(port);
    GPIO_MODER(port) &= ~(3u << (2 * pin));
    GPIO_PUPDR(port) = (GPIO_PUPDR(port) & ~(3u << (2 * pin))) | (pull << (2 * pin));
}

static inline void gpio_output(uint32_t port, unsigned pin, int level)
{
    gpio_clock_on(port);
    GPIO_BSRR(port) = level ? (1u << pin) : (1u << (pin + 16));
    GPIO_MODER(port) = (GPIO_MODER(port) & ~(3u << (2 * pin))) | (1u << (2 * pin));
}

static inline void gpio_write(uint32_t port, unsigned pin, int level)
{
    GPIO_BSRR(port) = level ? (1u << pin) : (1u << (pin + 16));
}

static inline int gpio_read(uint32_t port, unsigned pin)
{
    return (GPIO_IDR(port) >> pin) & 1u;
}

/* Route port pin to EXTI line `pin` and enable the requested edges. */
static inline void exti_setup(uint32_t port, unsigned pin, int rising, int falling)
{
    RCC_APB2ENR |= 1u;                                       /* SYSCFGEN */
    unsigned portnum = (port - 0x48000000u) >> 10;           /* A=0 .. I=8 */
    unsigned reg = pin >> 2, shift = (pin & 3u) * 4u;
    SYSCFG_EXTICR(reg) = (SYSCFG_EXTICR(reg) & ~(0xFu << shift)) | (portnum << shift);
    if (rising) {
        EXTI_RTSR1 |= 1u << pin;
    } else {
        EXTI_RTSR1 &= ~(1u << pin);
    }
    if (falling) {
        EXTI_FTSR1 |= 1u << pin;
    } else {
        EXTI_FTSR1 &= ~(1u << pin);
    }
    EXTI_PR1 = 1u << pin;
    EXTI_IMR1 |= 1u << pin;
}

#endif
