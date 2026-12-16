#include "record.h"

#include <string.h>

#include "crc32.h"

typedef struct {
    uint32_t magic;
    uint32_t seq;
    uint32_t len;
    uint32_t crc;            /* CRC-32 of seq, len and data */
    uint32_t reserved;
    uint8_t data[RECORD_MAX_DATA];
} record_t;

static record_t r[2];
static record_t out;

static int valid(const record_t *x, uint32_t magic)
{
    if (x->magic != magic || x->len > RECORD_MAX_DATA) {
        return 0;
    }
    uint32_t c = crc32_update(0, &x->seq, 8);
    return crc32_update(c, x->data, x->len) == x->crc;
}

/* Index of the newest valid copy, or -1. */
static int newest(sector_read_fn rd, uint32_t sector_a, uint32_t magic, int ok[2])
{
    ok[0] = rd(sector_a, &r[0]) == 0 && valid(&r[0], magic);
    ok[1] = rd(sector_a + 1, &r[1]) == 0 && valid(&r[1], magic);
    if (ok[0] && ok[1]) {
        return (int32_t)(r[1].seq - r[0].seq) > 0 ? 1 : 0;
    }
    return ok[0] ? 0 : ok[1] ? 1 : -1;
}

int record_read(sector_read_fn rd, uint32_t sector_a, uint32_t magic, void *data, uint32_t max, uint32_t *seq)
{
    int ok[2];
    int pick = newest(rd, sector_a, magic, ok);
    if (pick < 0) {
        return -1;
    }
    uint32_t n = r[pick].len < max ? r[pick].len : max;
    memcpy(data, r[pick].data, n);
    if (seq) {
        *seq = r[pick].seq;
    }
    return (int)n;
}

int record_write(sector_read_fn rd, sector_write_fn wr, uint32_t sector_a, uint32_t magic,
                 const void *data, uint32_t len)
{
    if (len > RECORD_MAX_DATA) {
        return -1;
    }
    int ok[2];
    int pick = newest(rd, sector_a, magic, ok);
    uint32_t seq = pick >= 0 ? r[pick].seq : 0;
    int target = pick < 0 ? 0 : 1 - pick;            /* the older (or damaged) copy */
    memset(&out, 0, sizeof out);
    out.magic = magic;
    out.seq = seq + 1;
    out.len = len;
    memcpy(out.data, data, len);
    uint32_t c = crc32_update(0, &out.seq, 8);
    out.crc = crc32_update(c, out.data, len);
    return wr(sector_a + (uint32_t)target, &out);
}
