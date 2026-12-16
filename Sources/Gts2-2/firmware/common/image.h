/* Checks of a signed OS image (update_format.h), reading it through a
 * callback so the image can be in flash or on the eMMC. */
#ifndef GTS2_IMAGE_H
#define GTS2_IMAGE_H

#include <stdint.h>
#include "update_format.h"

/* Reads len bytes at offset of the image; returns 0 on success. */
typedef int (*image_read_fn)(void *ctx, uint32_t offset, uint8_t *buf, uint32_t len);

typedef enum {
    IMG_OK = 0,
    IMG_READ_ERROR = -1,
    IMG_BAD_MAGIC = -2,
    IMG_BAD_SIZE = -3,
    IMG_BAD_CRC = -4,
    IMG_BAD_SIGNATURE = -5,
} image_status_t;

/* The release public key (Ed25519), built into the loader and the OS. */
extern const uint8_t gts2_update_public_key[32];

image_status_t image_read_header(image_read_fn rd, void *ctx, uint32_t max_size, gts2_image_header_t *out);
image_status_t image_check_crc(image_read_fn rd, void *ctx, const gts2_image_header_t *h);
image_status_t image_check_signature(image_read_fn rd, void *ctx, const gts2_image_header_t *h,
                                     const uint8_t public_key[32]);
/* Header, CRC and signature. */
image_status_t image_verify(image_read_fn rd, void *ctx, uint32_t max_size, gts2_image_header_t *out);
const char *image_status_name(image_status_t s);

#endif
