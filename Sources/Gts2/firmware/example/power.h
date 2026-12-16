/* PMIC (MAX14745), fuel gauge (MAX1726x) and haptic driver (AW86225) on I2C4.
 *
 * Chip IDs are the ones the stock firmware checks (docs/DRIVERS.md):
 *   MAX14745 ChipId 0x00 = 0x04, ChipRev 0x01 = 0x00
 *   MAX1726x DevName 0x21 = 0x4031
 *   AW86225  register 0x00 = 0x00
 * Nothing here writes to the PMIC or the haptic driver: read-only access is
 * safe on real hardware whatever the configuration of the rails.
 */
#ifndef GTS2_POWER_H
#define GTS2_POWER_H

#include <stdint.h>

#define MAX14745_CHIP_ID     0x04u
#define MAX14745_CHIP_REV    0x00u
#define MAX1726X_DEVNAME     0x4031u
#define AW86225_CHIP_ID      0x00u

typedef struct {
    uint8_t chip_id, chip_rev;
    uint8_t status_a, status_b, status_c;   /* registers 0x02..0x04 */
    uint8_t int_a, int_b;                   /* 0x05, 0x06 (clear on read) */
} pmic_info_t;

typedef struct {
    uint16_t devname;
    uint16_t soc_raw;        /* RepSOC (0x06), 1/256 % per bit */
    uint16_t vcell_raw;      /* VCell (0x09), 78.125 uV per bit */
    uint16_t soc_percent;    /* rounded down */
    uint16_t vcell_mv;
} battery_info_t;

int pmic_read(uint32_t bus, pmic_info_t *out);          /* 0 = ok, <0 = bus error */
int battery_read(uint32_t bus, battery_info_t *out);    /* 0 = ok, <0 = bus error */
int haptic_read_id(uint32_t bus, uint8_t *id);          /* 0 = ok, <0 = bus error */

#endif
