/*
 * GTS 2 board configuration used by the example firmware.
 *
 * Values marked CONFIRMED were observed by running the stock firmware in the
 * emulator (docs/HARDWARE.md, section 3a). Values marked ASSUMED must match
 * emulator/platform/gts2.repl and still need checking on a real watch.
 */
#ifndef GTS2_BOARD_H
#define GTS2_BOARD_H

#include "regs.h"

#define BOARD_MSI_HZ          4000000u      /* MSI after reset */
#define BOARD_SYSCLK_HZ       120000000u    /* PLL target: MSI/1 * 60 / 2 */

/* Debug console (ASSUMED). USART2 is NOT available: it is the CYW43012
 * Bluetooth HCI link (CONFIRMED from the stock firmware). */
#define BOARD_DEBUG_UART      UART4_BASE
#define BOARD_DEBUG_UART_EN() (RCC_APB1ENR1 |= (1u << 19))
#define BOARD_DEBUG_BAUD      115200u

/* IMU on I2C1 (ASSUMED: the stock firmware never probed it over I2C, so the
 * real LSM6DSO is probably on SPI) */
#define BOARD_IMU_I2C         I2C1_BASE
#define BOARD_IMU_I2C_EN()    (RCC_APB1ENR1 |= (1u << 21))
#define LSM6DSO_ADDR          0x6Au

/* Sensor/touch bus I2C2 (CONFIRMED bus and addresses) */
#define BOARD_SENSOR_I2C      I2C2_BASE
#define BOARD_SENSOR_I2C_EN() (RCC_APB1ENR1 |= (1u << 22))
#define AK09918_ADDR          0x0Cu
#define LPS27HHW_ADDR         0x5Cu
#define CYTTSP5_ADDR          0x24u

/* Touch controller CYTTSP5 (CONFIRMED from the stock firmware) */
#define TS_INT_PORT           0x48001800u   /* GPIOG, pin 1, falling edge, pull-up */
#define TS_INT_PIN            1u
#define TS_RST_PORT           GPIOF_BASE    /* PF13, high = run */
#define TS_RST_PIN            13u

/* Panel reset (CONFIRMED from the stock firmware): PB2, active low */
#define PANEL_RST_PORT        GPIOB_BASE
#define PANEL_RST_PIN         2u

/* Button key 0 (CONFIRMED): PF10, active low, EXTI10 falling edge */
#define KEY0_PORT             GPIOF_BASE
#define KEY0_PIN              10u

/* Fuel gauge on I2C4 (CONFIRMED) */
#define MAX1726X_ADDR         0x36u

/* I2C4 on PF14 (SCL) / PF15 (SDA), AF4 (CONFIRMED bus, pins and addresses) */
#define BOARD_I2C4            I2C4_BASE
#define BOARD_I2C4_EN()       (RCC_APB1ENR2 |= (1u << 1))
#define I2C4_DEV20_ADDR       0x20u
#define I2C4_DEV21_ADDR       0x21u
#define MAX14745_ADDR         0x28u         /* PMIC */
#define AW86225_ADDR          0x58u         /* haptic driver */

static inline void board_pins_init(void)
{
    /* I2C4: PF14/PF15 alternate function 4, open-drain, pull-up. */
    RCC_AHB2ENR |= (1u << 5);                               /* GPIOF clock */
    GPIO_MODER(GPIOF_BASE) = (GPIO_MODER(GPIOF_BASE) & ~(0xFu << 28)) | (0xAu << 28);
    GPIO_OTYPER(GPIOF_BASE) |= (1u << 14) | (1u << 15);
    GPIO_PUPDR(GPIOF_BASE) = (GPIO_PUPDR(GPIOF_BASE) & ~(0xFu << 28)) | (0x5u << 28);
    GPIO_AFRH(GPIOF_BASE) = (GPIO_AFRH(GPIOF_BASE) & ~(0xFFu << 24)) | (0x44u << 24);

    /* I2C2 (touch, magnetometer, barometer): PF0 SDA / PF1 SCL, AF4,
     * open-drain, pull-up -- as configured by the stock firmware. */
    GPIO_MODER(GPIOF_BASE) = (GPIO_MODER(GPIOF_BASE) & ~0xFu) | 0xAu;
    GPIO_OTYPER(GPIOF_BASE) |= (1u << 0) | (1u << 1);
    GPIO_PUPDR(GPIOF_BASE) = (GPIO_PUPDR(GPIOF_BASE) & ~0xFu) | 0x5u;
    GPIO_AFRL(GPIOF_BASE) = (GPIO_AFRL(GPIOF_BASE) & ~0xFFu) | 0x44u;

    /* TODO(real hardware): debug UART pins and the I2C1 bus are unknown. */
}

#endif
