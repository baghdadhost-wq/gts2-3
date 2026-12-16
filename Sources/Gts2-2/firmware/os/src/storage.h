/*
 * Persistent storage on the eMMC.
 *
 * GTS2-OS keeps its data in a 128 MB region at the END of the eMMC, away
 * from the partition table and FAT metadata the stock firmware writes at
 * the start (MBR at LBA 36864, docs/EMULATOR.md). Layout, in sectors from
 * the region base (docs/OS.md, "eMMC layout"):
 *
 *     0            region header "GTS2OSD1"
 *     16, 17       settings record, copies A/B
 *     24, 25       update journal, copies A/B          (update.c)
 *     32 .. 63     crash log ring, one crash per sector
 *     1024 .. 1279 app store directory and packages    (sdk/)
 *     2048 ..      update staging slot, 4 MB            (update.c)
 *     10240 ..     backup slot (previous image), 4 MB  (update.c)
 *
 * A "record" is written as two copies with a sequence number and CRC-32.
 * A save always overwrites the OLDER copy, so a power cut during a write
 * leaves the newer one intact; a load takes the newest copy whose CRC is
 * valid.
 */
#ifndef GTS2_OS_STORAGE_H
#define GTS2_OS_STORAGE_H

#include <stdint.h>

#define STORAGE_REGION_SECTORS  262144u      /* 128 MB */
#define ST_HEADER       0u
#define ST_SETTINGS     16u
#define ST_JOURNAL      24u                  /* = JOURNAL_SECTOR (update_format.h) */
#define ST_CRASH_FIRST  32u
#define ST_CRASH_COUNT  32u
#define ST_APPS         1024u
#define ST_APPS_SECTORS 1024u
#define ST_STAGING      2048u
#define ST_BACKUP       10240u
#define ST_SLOT_SECTORS 8192u                /* 4 MB per image slot */

#include "record.h"                          /* RECORD_MAX_DATA */
#include "crc32.h"

void storage_init(void);
int storage_ready(void);
uint32_t storage_base(void);                 /* absolute LBA of the region */

/* Sector access relative to the region (mutex protected). */
int storage_read(uint32_t sector, void *buf, uint32_t count);
int storage_write(uint32_t sector, const void *buf, uint32_t count);

/* Two-copy records (see above). Return 0 / bytes read, <0 on error. */
int storage_record_write(uint32_t sector_a, uint32_t magic, const void *data, uint32_t len);
int storage_record_read(uint32_t sector_a, uint32_t magic, void *data, uint32_t max, uint32_t *seq);

/* Crash log: called from the fault path, no locks, interrupts off. */
void storage_crash_append_unlocked(const void *record, uint32_t len);


#endif
