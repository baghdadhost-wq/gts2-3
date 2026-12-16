/*
 * eMMC on SDMMC1 (STM32L4R9 SDMMC v2, RM0432 chapter 55), polling mode,
 * 1-bit bus, 512-byte sectors.
 *
 * Pins (CONFIRMED from the stock firmware, docs/DRIVERS.md): PC8 D0,
 * PC12 CK, PD2 CMD (AF12); the other data lines are configured too so the
 * bus can be widened later.
 * NOTE(real hardware): the eMMC supply rail is not known; the stock
 * bootloader is expected to leave it on.
 */
#ifndef GTS2_OS_EMMC_H
#define GTS2_OS_EMMC_H

#include <stdint.h>

typedef struct {
    uint32_t sectors;        /* EXT_CSD SEC_COUNT */
    uint32_t cid[4];
    uint16_t rca;
    uint8_t ext_csd_rev;
} emmc_info_t;

int emmc_init(emmc_info_t *info);          /* 0 = card in TRAN state */
int emmc_read(uint32_t lba, void *buf, uint32_t count);
int emmc_write(uint32_t lba, const void *buf, uint32_t count);
int emmc_ready(void);

#endif
