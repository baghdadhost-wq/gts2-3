#ifndef GTS2_I2C_H
#define GTS2_I2C_H

#include <stdint.h>

typedef enum {
    I2C_OK = 0,
    I2C_ERR_BUSY,
    I2C_ERR_NACK,
    I2C_ERR_TIMEOUT,
} i2c_status_t;

/* Bus lock hooks, weak no-ops here; an RTOS build overrides them so that
 * one transaction at a time runs on each bus. */
void i2c_lock(uint32_t base);
void i2c_unlock(uint32_t base);

void i2c_init(uint32_t base, uint32_t timingr);
i2c_status_t i2c_read_regs(uint32_t base, uint8_t addr7, uint8_t reg, uint8_t *buf, uint8_t len);
i2c_status_t i2c_write_reg(uint32_t base, uint8_t addr7, uint8_t reg, uint8_t value);

/* Raw transfers (no register byte), for devices such as HID-over-I2C. */
i2c_status_t i2c_write(uint32_t base, uint8_t addr7, const uint8_t *buf, uint8_t len);
i2c_status_t i2c_read(uint32_t base, uint8_t addr7, uint8_t *buf, uint8_t len);

#endif
