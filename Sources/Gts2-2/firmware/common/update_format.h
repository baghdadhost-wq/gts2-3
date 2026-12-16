/*
 * Formats shared by GTS2-OS and its loader (gts2-boot): flash layout,
 * signed OS image, eMMC slots and the update journal. docs/UPDATE.md
 * explains the whole update and recovery flow.
 *
 * Internal flash (2 MB):
 *   0x08000000  stock bootloader, 68 KB           never written
 *   0x08011000  gts2-boot, 64 KB                  written only by SWD
 *   0x08021000  OS image slot, up to 1916 KB      written by gts2-boot
 *
 * OS image (.gimg) = the bytes for the OS slot, then a 64-byte Ed25519
 * signature:
 *   +0x000  vector table
 *   +0x200  gts2_image_header_t
 *   ...     code and data, image_size bytes in all (header included)
 *   +image_size  Ed25519 signature over bytes [0, image_size)
 * header.crc32 is the CRC-32 of [0, image_size) with the crc32 field read
 * as zero; it is checked at every boot (fast), the signature at every
 * install (slow).
 */
#ifndef GTS2_UPDATE_FORMAT_H
#define GTS2_UPDATE_FORMAT_H

#include <stdint.h>

#define LOADER_BASE        0x08011000u
#define LOADER_SIZE        0x10000u
#define OS_BASE            0x08021000u
#define OS_SLOT_SIZE       (0x08200000u - OS_BASE)       /* 1916 KB */
#define IMAGE_HEADER_OFF   0x200u
#define SIG_SIZE           64u

#define IMAGE_MAGIC        "GTS2IMG1"

typedef struct {
    char magic[8];
    uint32_t header_version;   /* 1 */
    uint32_t image_size;       /* bytes from the vector table to the signature */
    uint32_t crc32;            /* see above */
    uint32_t version;          /* build number, increases with every release */
    char version_str[24];      /* e.g. "0.2.0" */
    uint32_t reserved[4];
} gts2_image_header_t;          /* 64 bytes */

/* eMMC slots, in sectors from the GTS2-OS region base (storage.h). */
#define SLOT_STAGING       2048u
#define SLOT_BACKUP        10240u
#define SLOT_SECTORS       8192u      /* 4 MB */
#define JOURNAL_SECTOR     24u        /* two copies: 24, 25 */
#define JOURNAL_MAGIC      0x4A524E31u /* "JRN1" */

typedef enum {
    UPD_IDLE = 0,
    UPD_PENDING = 1,       /* staging holds a verified image: install it */
    UPD_BACKED_UP = 2,     /* active image copied to backup: (re)program from staging */
    UPD_TRIAL = 3,         /* new image installed, not confirmed by the OS yet */
    UPD_ROLLBACK = 4,      /* user asked for the backup image */
    UPD_ROLLBACK_SAVED = 5,/* ...and the running image is saved in staging: program the backup */
} upd_state_t;

typedef enum {
    UPD_RESULT_NONE = 0,
    UPD_RESULT_UPDATED = 1,       /* new image confirmed by the OS */
    UPD_RESULT_ROLLED_BACK = 2,   /* trial failed, backup restored */
    UPD_RESULT_REJECTED = 3,      /* staged image failed its checks */
    UPD_RESULT_USER_ROLLBACK = 4, /* rollback on request */
    UPD_RESULT_RECOVERED = 5,     /* active image was damaged, backup restored */
} upd_result_t;

#define UPD_MAX_TRIALS     3

typedef struct {
    uint32_t state;            /* upd_state_t */
    uint32_t attempts;         /* boots of the trial image so far */
    uint32_t staged_size;      /* .gimg bytes in the staging slot (0 = none) */
    uint32_t staged_version;
    uint32_t backup_size;      /* .gimg bytes in the backup slot (0 = none) */
    uint32_t backup_version;
    uint32_t last_result;      /* upd_result_t */
    uint32_t active_version;
} gts2_journal_t;

#endif
