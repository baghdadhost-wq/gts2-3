#include "image.h"

#include <stddef.h>
#include <string.h>

#include "crc32.h"
#include "monocypher.h"
#include "optional/monocypher-ed25519.h"

#define CHUNK 512u

const char *image_status_name(image_status_t s)
{
    switch (s) {
    case IMG_OK: return "ok";
    case IMG_READ_ERROR: return "read error";
    case IMG_BAD_MAGIC: return "bad magic";
    case IMG_BAD_SIZE: return "bad size";
    case IMG_BAD_CRC: return "bad crc";
    case IMG_BAD_SIGNATURE: return "bad signature";
    }
    return "?";
}

image_status_t image_read_header(image_read_fn rd, void *ctx, uint32_t max_size, gts2_image_header_t *out)
{
    if (rd(ctx, IMAGE_HEADER_OFF, (uint8_t *)out, sizeof *out) != 0) {
        return IMG_READ_ERROR;
    }
    if (memcmp(out->magic, IMAGE_MAGIC, 8) != 0 || out->header_version != 1) {
        return IMG_BAD_MAGIC;
    }
    if (out->image_size < IMAGE_HEADER_OFF + sizeof *out || out->image_size + SIG_SIZE > max_size ||
        (out->image_size & 7u) != 0) {
        return IMG_BAD_SIZE;
    }
    return IMG_OK;
}

image_status_t image_check_crc(image_read_fn rd, void *ctx, const gts2_image_header_t *h)
{
    static uint8_t buf[CHUNK];
    const uint32_t crc_off = IMAGE_HEADER_OFF + (uint32_t)offsetof(gts2_image_header_t, crc32);
    uint32_t crc = 0;
    for (uint32_t off = 0; off < h->image_size; off += CHUNK) {
        uint32_t n = h->image_size - off < CHUNK ? h->image_size - off : CHUNK;
        if (rd(ctx, off, buf, n) != 0) {
            return IMG_READ_ERROR;
        }
        if (crc_off >= off && crc_off < off + n) {
            memset(&buf[crc_off - off], 0, 4);       /* the field reads as zero */
        }
        crc = crc32_update(crc, buf, n);
    }
    return crc == h->crc32 ? IMG_OK : IMG_BAD_CRC;
}

/* Ed25519 (RFC 8032) verification with the message streamed:
 *   h = SHA-512(R || A || M) mod L, then check [s]B = R + [h]A. */
image_status_t image_check_signature(image_read_fn rd, void *ctx, const gts2_image_header_t *h,
                                     const uint8_t public_key[32])
{
    static uint8_t buf[CHUNK];
    uint8_t sig[64], hash[64], reduced[32];
    if (rd(ctx, h->image_size, sig, sizeof sig) != 0) {
        return IMG_READ_ERROR;
    }
    crypto_sha512_ctx sha;
    crypto_sha512_init(&sha);
    crypto_sha512_update(&sha, sig, 32);            /* R */
    crypto_sha512_update(&sha, public_key, 32);     /* A */
    for (uint32_t off = 0; off < h->image_size; off += CHUNK) {
        uint32_t n = h->image_size - off < CHUNK ? h->image_size - off : CHUNK;
        if (rd(ctx, off, buf, n) != 0) {
            return IMG_READ_ERROR;
        }
        crypto_sha512_update(&sha, buf, n);
    }
    crypto_sha512_final(&sha, hash);
    crypto_eddsa_reduce(reduced, hash);
    return crypto_eddsa_check_equation(sig, public_key, reduced) == 0 ? IMG_OK : IMG_BAD_SIGNATURE;
}

image_status_t image_verify(image_read_fn rd, void *ctx, uint32_t max_size, gts2_image_header_t *out)
{
    image_status_t s = image_read_header(rd, ctx, max_size, out);
    if (s == IMG_OK) {
        s = image_check_crc(rd, ctx, out);
    }
    if (s == IMG_OK) {
        s = image_check_signature(rd, ctx, out, gts2_update_public_key);
    }
    return s;
}
