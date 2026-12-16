/* Polling driver for the STM32 I2C v2 peripheral. Every wait is bounded. */
#include "i2c.h"
#include "regs.h"

#define I2C_TIMEOUT 200000u

static int wait_flag(uint32_t base, uint32_t flag)
{
    for (uint32_t t = 0; t < I2C_TIMEOUT; t++) {
        uint32_t isr = I2C_ISR(base);
        if (isr & I2C_ISR_NACKF) {
            I2C_ICR(base) = I2C_ICR_NACKCF;
            return -2;
        }
        if (isr & flag) {
            return 0;
        }
    }
    return -1;
}

static i2c_status_t fail(uint32_t base, int code)
{
    /* Software reset: PE low then high, and request STOP to release the bus. */
    I2C_CR2(base) |= I2C_CR2_STOP;
    I2C_CR1(base) &= ~I2C_CR1_PE;
    I2C_CR1(base) |= I2C_CR1_PE;
    return code == -2 ? I2C_ERR_NACK : I2C_ERR_TIMEOUT;
}

__attribute__((weak)) void i2c_lock(uint32_t base)   { (void)base; }
__attribute__((weak)) void i2c_unlock(uint32_t base) { (void)base; }

void i2c_init(uint32_t base, uint32_t timingr)
{
    I2C_CR1(base) = 0;
    I2C_TIMINGR(base) = timingr;
    I2C_CR1(base) = I2C_CR1_PE;
}

static i2c_status_t read_regs_raw(uint32_t base, uint8_t addr7, uint8_t reg, uint8_t *buf, uint8_t len)
{
    int r;

    for (uint32_t t = 0; (I2C_ISR(base) & I2C_ISR_BUSY); t++) {
        if (t > I2C_TIMEOUT) {
            return I2C_ERR_BUSY;
        }
    }

    /* Phase 1: write the register address, no AUTOEND (repeated start follows). */
    I2C_CR2(base) = ((uint32_t)addr7 << 1) | (1u << 16) | I2C_CR2_START;
    if ((r = wait_flag(base, I2C_ISR_TXIS)) != 0) {
        return fail(base, r);
    }
    I2C_TXDR(base) = reg;
    if ((r = wait_flag(base, I2C_ISR_TC)) != 0) {
        return fail(base, r);
    }

    /* Phase 2: read `len` bytes, AUTOEND generates STOP. */
    I2C_CR2(base) = ((uint32_t)addr7 << 1) | ((uint32_t)len << 16) |
                    I2C_CR2_RD_WRN | I2C_CR2_AUTOEND | I2C_CR2_START;
    for (uint8_t i = 0; i < len; i++) {
        if ((r = wait_flag(base, I2C_ISR_RXNE)) != 0) {
            return fail(base, r);
        }
        buf[i] = (uint8_t)I2C_RXDR(base);
    }
    if ((r = wait_flag(base, I2C_ISR_STOPF)) != 0) {
        return fail(base, r);
    }
    I2C_ICR(base) = I2C_ICR_STOPCF;
    return I2C_OK;
}

static i2c_status_t write_reg_raw(uint32_t base, uint8_t addr7, uint8_t reg, uint8_t value)
{
    int r;

    I2C_CR2(base) = ((uint32_t)addr7 << 1) | (2u << 16) | I2C_CR2_AUTOEND | I2C_CR2_START;
    if ((r = wait_flag(base, I2C_ISR_TXIS)) != 0) {
        return fail(base, r);
    }
    I2C_TXDR(base) = reg;
    if ((r = wait_flag(base, I2C_ISR_TXIS)) != 0) {
        return fail(base, r);
    }
    I2C_TXDR(base) = value;
    if ((r = wait_flag(base, I2C_ISR_STOPF)) != 0) {
        return fail(base, r);
    }
    I2C_ICR(base) = I2C_ICR_STOPCF;
    return I2C_OK;
}

static i2c_status_t write_raw(uint32_t base, uint8_t addr7, const uint8_t *buf, uint8_t len)
{
    int r;

    I2C_CR2(base) = ((uint32_t)addr7 << 1) | ((uint32_t)len << 16) | I2C_CR2_AUTOEND | I2C_CR2_START;
    for (uint8_t i = 0; i < len; i++) {
        if ((r = wait_flag(base, I2C_ISR_TXIS)) != 0) {
            return fail(base, r);
        }
        I2C_TXDR(base) = buf[i];
    }
    if ((r = wait_flag(base, I2C_ISR_STOPF)) != 0) {
        return fail(base, r);
    }
    I2C_ICR(base) = I2C_ICR_STOPCF;
    return I2C_OK;
}

static i2c_status_t read_raw(uint32_t base, uint8_t addr7, uint8_t *buf, uint8_t len)
{
    int r;

    I2C_CR2(base) = ((uint32_t)addr7 << 1) | ((uint32_t)len << 16) |
                    I2C_CR2_RD_WRN | I2C_CR2_AUTOEND | I2C_CR2_START;
    for (uint8_t i = 0; i < len; i++) {
        if ((r = wait_flag(base, I2C_ISR_RXNE)) != 0) {
            return fail(base, r);
        }
        buf[i] = (uint8_t)I2C_RXDR(base);
    }
    if ((r = wait_flag(base, I2C_ISR_STOPF)) != 0) {
        return fail(base, r);
    }
    I2C_ICR(base) = I2C_ICR_STOPCF;
    return I2C_OK;
}

/* Public API: one locked transaction each. */
i2c_status_t i2c_read_regs(uint32_t base, uint8_t addr7, uint8_t reg, uint8_t *buf, uint8_t len)
{
    i2c_lock(base);
    i2c_status_t st = read_regs_raw(base, addr7, reg, buf, len);
    i2c_unlock(base);
    return st;
}

i2c_status_t i2c_write_reg(uint32_t base, uint8_t addr7, uint8_t reg, uint8_t value)
{
    i2c_lock(base);
    i2c_status_t st = write_reg_raw(base, addr7, reg, value);
    i2c_unlock(base);
    return st;
}

i2c_status_t i2c_write(uint32_t base, uint8_t addr7, const uint8_t *buf, uint8_t len)
{
    i2c_lock(base);
    i2c_status_t st = write_raw(base, addr7, buf, len);
    i2c_unlock(base);
    return st;
}

i2c_status_t i2c_read(uint32_t base, uint8_t addr7, uint8_t *buf, uint8_t len)
{
    i2c_lock(base);
    i2c_status_t st = read_raw(base, addr7, buf, len);
    i2c_unlock(base);
    return st;
}
