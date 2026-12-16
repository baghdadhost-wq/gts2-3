/*
 * Power-safe small records on a block device: two copies (sectors A and
 * A+1), each with a sequence number and a CRC-32. A write always replaces
 * the OLDER copy, so a power cut during a write leaves the newer copy
 * intact; a read takes the newest copy whose CRC is valid.
 */
#ifndef GTS2_RECORD_H
#define GTS2_RECORD_H

#include <stdint.h>

#define RECORD_MAX_DATA 492u          /* 512 - 20 header bytes */

typedef int (*sector_read_fn)(uint32_t sector, void *buf);         /* one 512-byte sector */
typedef int (*sector_write_fn)(uint32_t sector, const void *buf);

/* Returns the data length (>= 0) or < 0 when neither copy is valid. */
int record_read(sector_read_fn rd, uint32_t sector_a, uint32_t magic, void *data, uint32_t max, uint32_t *seq);
int record_write(sector_read_fn rd, sector_write_fn wr, uint32_t sector_a, uint32_t magic,
                 const void *data, uint32_t len);

#endif
