#ifndef GTS2_CRC32_H
#define GTS2_CRC32_H

#include <stdint.h>

/* CRC-32 as zlib.crc32(); crc32_update(0, ...) starts a new one. */
uint32_t crc32_update(uint32_t crc, const void *data, uint32_t len);
uint32_t crc32(const void *data, uint32_t len);

#endif
