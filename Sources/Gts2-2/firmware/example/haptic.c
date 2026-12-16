/* AW86225 haptic driver; sequences from the stock firmware (haptic.h). */
#include "haptic.h"
#include "board.h"
#include "i2c.h"
#include "timebase.h"

static int wr(uint32_t bus, uint8_t reg, uint8_t val)
{
    return i2c_write_reg(bus, AW86225_ADDR, reg, val) == I2C_OK ? 0 : -1;
}

static int rd(uint32_t bus, uint8_t reg, uint8_t *val)
{
    return i2c_read_regs(bus, AW86225_ADDR, reg, val, 1) == I2C_OK ? 0 : -1;
}

/* Read-modify-write: new = (old & keep) | set, as the stock write_bits(). */
static int rmw(uint32_t bus, uint8_t reg, uint8_t keep, uint8_t set)
{
    uint8_t v;
    if (rd(bus, reg, &v)) {
        return -1;
    }
    return wr(bus, reg, (uint8_t)((v & keep) | set));
}

int haptic_stop(uint32_t bus)
{
    if (wr(bus, 0x09, 0x02)) {                       /* PLAYCFG4: STOP */
        return -1;
    }
    for (int tries = 100; tries > 0; tries--) {
        uint8_t st;
        if (rd(bus, 0x3F, &st)) {                    /* GLBRD5: state */
            return -1;
        }
        st &= 0x0F;
        if (st == 0x0 || st == 0xA) {                /* standby */
            return 0;
        }
        delay_ms(2);
    }
    /* Not in standby after 200 ms: pulse bit 6 of 0x44, as stock does. */
    if (rmw(bus, 0x44, 0xBF, 0x40) || rmw(bus, 0x44, 0xBF, 0x00)) {
        return -1;
    }
    return 1;
}

int haptic_ram_load(uint32_t bus, const uint8_t *data, uint32_t len)
{
    int rc = haptic_stop(bus) < 0;
    rc |= rmw(bus, 0x43, 0xF7, 0x08);                /* RAM init on */
    rc |= rmw(bus, 0x2D, 0xEF, 0x10);
    rc |= rmw(bus, 0x2D, 0xDF, 0x20);
    rc |= rmw(bus, 0x2D, 0xF0, 0x00);                /* base address 0x000 */
    rc |= wr(bus, 0x2E, 0x00);
    rc |= rmw(bus, 0x40, 0xC0, 0x00);                /* RAM address 0x000 */
    rc |= wr(bus, 0x41, 0x00);
    for (uint32_t i = 0; i < len && !rc; i++) {
        rc |= wr(bus, 0x42, data[i]);                /* RAMDATA, auto-increment */
    }
    rc |= rmw(bus, 0x43, 0xF7, 0x00);                /* RAM init off */
    return rc ? -1 : 0;
}

int haptic_config(uint32_t bus)
{
    int rc = haptic_stop(bus) < 0;
    rc |= rmw(bus, 0x44, 0xFC, 0x02);
    rc |= wr(bus, 0x45, 0x05);
    rc |= wr(bus, 0x46, 0xB2);
    rc |= wr(bus, 0x47, 0xFF);
    rc |= wr(bus, 0x48, 0xFF);
    rc |= rmw(bus, 0x3A, 0xE7, 0x10);
    rc |= rmw(bus, 0x77, 0xBF, 0xC0);
    rc |= rmw(bus, 0x49, 0xF8, 0x07);
    rc |= rmw(bus, 0x24, 0x0F, 0x60);
    rc |= rmw(bus, 0x24, 0xF0, 0x02);
    rc |= wr(bus, 0x21, 0x0E);
    rc |= rmw(bus, 0x1C, 0xF0, 0x0C);
    rc |= rmw(bus, 0x43, 0x7F, 0x80);
    return rc ? -1 : 0;
}

int haptic_play(uint32_t bus, uint8_t wave_id, uint8_t gain)
{
    if (gain > HAPTIC_GAIN_MAX) {
        gain = HAPTIC_GAIN_MAX;
    }
    int rc = wr(bus, 0x0A, wave_id);                 /* WAVCFG1: first wave */
    rc |= wr(bus, 0x0B, 0x00);                       /* WAVCFG2: end of sequence */
    rc |= rmw(bus, 0x08, 0xFB, 0x04);
    rc |= wr(bus, 0x16, 0x0F);
    rc |= haptic_stop(bus) < 0;
    rc |= rmw(bus, 0x43, 0xF7, 0x08);                /* stock: battery-voltage */
    rc |= rmw(bus, 0x52, 0xFD, 0x02);                /* detection around here  */
    rc |= rmw(bus, 0x43, 0xF7, 0x00);
    rc |= wr(bus, 0x07, gain);                       /* PLAYCFG2: gain */
    rc |= rmw(bus, 0x08, 0xFC, 0x00);                /* play mode: RAM */
    rc |= rmw(bus, 0x09, 0xFE, 0x01);                /* GO */
    return rc ? -1 : 0;
}
