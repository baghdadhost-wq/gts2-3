/* PMIC, fuel gauge and haptic driver: identification and status reads. */
#include "power.h"
#include "board.h"
#include "i2c.h"

int pmic_read(uint32_t bus, pmic_info_t *out)
{
    uint8_t r[7];
    if (i2c_read_regs(bus, MAX14745_ADDR, 0x00, r, sizeof r) != I2C_OK) {
        return -1;
    }
    out->chip_id = r[0];
    out->chip_rev = r[1];
    out->status_a = r[2];
    out->status_b = r[3];
    out->status_c = r[4];
    out->int_a = r[5];
    out->int_b = r[6];
    return 0;
}

static int read16(uint32_t bus, uint8_t reg, uint16_t *v)
{
    uint8_t b[2];
    if (i2c_read_regs(bus, MAX1726X_ADDR, reg, b, 2) != I2C_OK) {
        return -1;
    }
    *v = (uint16_t)(b[0] | (b[1] << 8));         /* little endian */
    return 0;
}

int battery_read(uint32_t bus, battery_info_t *out)
{
    if (read16(bus, 0x21, &out->devname) || read16(bus, 0x06, &out->soc_raw) ||
        read16(bus, 0x09, &out->vcell_raw)) {
        return -1;
    }
    out->soc_percent = out->soc_raw >> 8;
    /* 78.125 uV per bit = 5/64 mV */
    out->vcell_mv = (uint16_t)(((uint32_t)out->vcell_raw * 5u) / 64u);
    return 0;
}

int haptic_read_id(uint32_t bus, uint8_t *id)
{
    return i2c_read_regs(bus, AW86225_ADDR, 0x00, id, 1) == I2C_OK ? 0 : -1;
}
