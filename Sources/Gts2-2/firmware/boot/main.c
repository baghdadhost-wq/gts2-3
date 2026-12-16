/*
 * gts2-boot: the GTS2-OS loader. The stock bootloader starts it at
 * 0x08011000 (where the stock application used to be); it installs updates
 * from the eMMC, rolls back failed ones, restores a damaged OS, and starts
 * the OS at 0x08021000. docs/UPDATE.md describes every state.
 *
 * Every step that changes something is recorded in the update journal
 * (two-copy record on the eMMC) BEFORE the next step starts, and every step
 * can be repeated, so a power cut at any point is finished on the next boot.
 *
 * Messages on UART4: "GTS2:BOOT:<event> ..." (docs/TEST_CONTRACT.md).
 */
#include <stdint.h>
#include <string.h>

#include "board.h"
#include "clock.h"
#include "regs.h"
#include "timebase.h"
#include "uart.h"

#include "crc32.h"
#include "drivers/emmc.h"
#include "flash.h"
#include "image.h"
#include "record.h"
#include "update_format.h"

#define BOOT_VERSION    "1.0"
#define REGION_SECTORS  262144u        /* = STORAGE_REGION_SECTORS (os/src/storage.h) */
#define IWDG_KR         REG32(0x40003000u)
#define IWDG_PR         REG32(0x40003004u)
#define IWDG_RLR        REG32(0x40003008u)
#define IWDG_SR         REG32(0x4000300Cu)

static emmc_info_t emmc;
static uint32_t base;
static int emmc_ok;
static gts2_journal_t j;

/* ---------------------------------------------------------------- output */

static void put(const char *s)
{
    uart_puts(s);
}

static void putu(uint32_t v)
{
    uart_putdec(v);
}

static void event(const char *what)
{
    put("GTS2:BOOT:");
    put(what);
    put("\n");
}

/* ---------------------------------------------------------------- watchdog */

/* LSI 32 kHz / 256 = 125 Hz, reload 4095: 32.8 s. The OS feeds it. */
static void iwdg_start(void)
{
    IWDG_KR = 0xCCCCu;
    IWDG_KR = 0x5555u;
    IWDG_PR = 6u;
    IWDG_RLR = 4095u;
    for (uint32_t t = 0; t < 100000u && (IWDG_SR & 7u); t++) {
    }
    IWDG_KR = 0xAAAAu;
}

static void iwdg_feed(void)
{
    IWDG_KR = 0xAAAAu;
}

/* ---------------------------------------------------------------- journal */

static int sec_read(uint32_t sector, void *buf)
{
    return emmc_read(base + sector, buf, 1);
}

static int sec_write(uint32_t sector, const void *buf)
{
    return emmc_write(base + sector, buf, 1);
}

static void journal_load(void)
{
    memset(&j, 0, sizeof j);
    if (emmc_ok) {
        (void)record_read(sec_read, JOURNAL_SECTOR, JOURNAL_MAGIC, &j, sizeof j, NULL);
    }
}

static void journal_save(void)
{
    if (emmc_ok && record_write(sec_read, sec_write, JOURNAL_SECTOR, JOURNAL_MAGIC, &j, sizeof j) != 0) {
        event("ERROR journal write");
    }
}

/* ---------------------------------------------------------------- image sources */

typedef struct {
    uint32_t sector;           /* slot start, relative to the region */
} slot_ctx_t;

static int slot_read(void *ctx, uint32_t offset, uint8_t *buf, uint32_t len)
{
    static uint8_t sec[512];
    slot_ctx_t *s = ctx;
    while (len) {
        uint32_t n = offset / 512u, o = offset % 512u;
        if (n >= SLOT_SECTORS || emmc_read(base + s->sector + n, sec, 1) != 0) {
            return -1;
        }
        uint32_t k = 512u - o < len ? 512u - o : len;
        memcpy(buf, sec + o, k);
        buf += k;
        offset += k;
        len -= k;
        iwdg_feed();
    }
    return 0;
}

static int flash_read(void *ctx, uint32_t offset, uint8_t *buf, uint32_t len)
{
    (void)ctx;
    if (offset + len > OS_SLOT_SIZE) {
        return -1;
    }
    memcpy(buf, (const void *)(OS_BASE + offset), len);
    iwdg_feed();
    return 0;
}

/* Active image in flash: header + CRC (fast; checked at every boot). */
static int active_ok(gts2_image_header_t *h)
{
    return image_read_header(flash_read, NULL, OS_SLOT_SIZE, h) == IMG_OK &&
           image_check_crc(flash_read, NULL, h) == IMG_OK;
}

/* Image in an eMMC slot: header, CRC and signature (before it is installed). */
static image_status_t slot_verify(uint32_t sector, uint32_t expected_size, gts2_image_header_t *h)
{
    if (!emmc_ok || expected_size == 0) {
        return IMG_READ_ERROR;
    }
    slot_ctx_t c = { sector };
    image_status_t s = image_verify(slot_read, &c, SLOT_SECTORS * 512u, h);
    if (s == IMG_OK && h->image_size + SIG_SIZE != expected_size) {
        s = IMG_BAD_SIZE;
    }
    return s;
}

/* Copies the active image (and its signature) from flash to a slot. */
static int save_active_to(uint32_t sector, const gts2_image_header_t *h)
{
    uint32_t total = h->image_size + SIG_SIZE;
    static uint8_t sec[512];
    for (uint32_t off = 0; off < total; off += 512u) {
        uint32_t n = total - off < 512u ? total - off : 512u;
        memset(sec, 0xFF, sizeof sec);
        memcpy(sec, (const void *)(OS_BASE + off), n);
        if (emmc_write(base + sector + off / 512u, sec, 1) != 0) {
            return -1;
        }
        iwdg_feed();
    }
    return 0;
}

/* Erases the OS slot pages that the image needs and programs it from a slot. */
static int program_from(uint32_t sector, uint32_t total)
{
    if (flash_unlock() != 0) {
        event("ERROR flash locked");
        return -1;
    }
    uint32_t page = flash_page_size();
    uint32_t npages = (total + page - 1u) / page;
    put("GTS2:BOOT:ERASE pages=");
    putu(npages);
    put("\n");
    for (uint32_t p = 0; p < npages; p++) {
        if (flash_erase_page(OS_BASE + p * page) != 0) {
            flash_lock();
            event("ERROR erase");
            return -2;
        }
        iwdg_feed();
    }
    static uint8_t sec[512];
    for (uint32_t off = 0; off < total; off += 512u) {
        if (emmc_read(base + sector + off / 512u, sec, 1) != 0) {
            flash_lock();
            return -3;
        }
        uint32_t n = total - off < 512u ? total - off : 512u;
        n = (n + 7u) & ~7u;
        if (flash_program(OS_BASE + off, sec, n) != 0) {
            flash_lock();
            event("ERROR program");
            return -4;
        }
        if ((off / 512u) % 64u == 0) {
            put("GTS2:BOOT:PROGRAM offset=");
            putu(off);
            put("\n");
        }
        iwdg_feed();
    }
    flash_lock();
    return 0;
}

/* Programs a slot and checks the result in flash. */
static int install(uint32_t sector, uint32_t total)
{
    for (int attempt = 0; attempt < 2; attempt++) {
        gts2_image_header_t h;
        if (program_from(sector, total) == 0 && active_ok(&h)) {
            return 0;
        }
        event("ERROR install check failed");
    }
    return -1;
}

/* ---------------------------------------------------------------- start the OS */

static void __attribute__((noreturn)) start_os(const gts2_image_header_t *h)
{
    put("GTS2:BOOT:START version=");
    putu(h->version);
    put(" ");
    put(h->version_str);
    put("\n");
    for (volatile uint32_t d = 0; d < 20000u; d++) {
    }                                           /* let the UART drain */
    const uint32_t *vec = (const uint32_t *)OS_BASE;
    __asm volatile ("cpsid i" ::: "memory");
    SCB_VTOR = OS_BASE;
    __asm volatile ("msr msp, %0\n cpsie i\n bx %1" :: "r" (vec[0]), "r" (vec[1]) : "memory");
    for (;;) {
    }
}

static void __attribute__((noreturn)) recovery(void)
{
    /* No image can be started. Stay here (feeding the watchdog) so the
     * watch can be repaired over SWD. */
    for (;;) {
        event("RECOVERY no valid OS image: flash one over SWD (docs/UPDATE.md)");
        for (uint32_t i = 0; i < 50; i++) {
            iwdg_feed();
            delay_ms(100);
        }
    }
}

/* ---------------------------------------------------------------- update steps */

static void do_pending(void)
{
    gts2_image_header_t staged, active;
    image_status_t s = slot_verify(SLOT_STAGING, j.staged_size, &staged);
    if (s != IMG_OK) {
        put("GTS2:BOOT:REJECTED ");
        put(image_status_name(s));
        put("\n");
        j.state = UPD_IDLE;
        j.last_result = UPD_RESULT_REJECTED;
        j.staged_size = 0;
        journal_save();
        return;
    }
    if (active_ok(&active)) {
        event("BACKUP saving the running image");
        if (save_active_to(SLOT_BACKUP, &active) != 0) {
            event("ERROR backup write");
            return;                         /* state stays PENDING: retried next boot */
        }
        j.backup_size = active.image_size + SIG_SIZE;
        j.backup_version = active.version;
    }
    j.state = UPD_BACKED_UP;
    journal_save();
}

static void do_backed_up(void)
{
    event("INSTALL programming the new image");
    if (install(SLOT_STAGING, j.staged_size) != 0) {
        /* Could not program the new image: put the old one back. */
        gts2_image_header_t b;
        if (slot_verify(SLOT_BACKUP, j.backup_size, &b) == IMG_OK && install(SLOT_BACKUP, j.backup_size) == 0) {
            j.state = UPD_IDLE;
            j.last_result = UPD_RESULT_ROLLED_BACK;
            j.active_version = b.version;
            journal_save();
        }
        return;
    }
    j.state = UPD_TRIAL;
    j.attempts = 0;
    j.active_version = j.staged_version;
    journal_save();
}

static void do_trial(void)
{
    if (j.attempts < UPD_MAX_TRIALS) {
        j.attempts++;
        journal_save();
        put("GTS2:BOOT:TRIAL attempt=");
        putu(j.attempts);
        put("\n");
        return;                             /* start it; the OS confirms */
    }
    event("ROLLBACK the new image never confirmed");
    gts2_image_header_t b;
    if (slot_verify(SLOT_BACKUP, j.backup_size, &b) != IMG_OK || install(SLOT_BACKUP, j.backup_size) != 0) {
        event("ERROR no usable backup: keeping the new image");
        j.state = UPD_IDLE;
        journal_save();
        return;
    }
    j.state = UPD_IDLE;
    j.attempts = 0;
    j.last_result = UPD_RESULT_ROLLED_BACK;
    j.active_version = b.version;
    journal_save();
}

static void do_rollback(void)
{
    gts2_image_header_t b, a;
    if (slot_verify(SLOT_BACKUP, j.backup_size, &b) != IMG_OK) {
        event("ERROR rollback: backup image invalid");
        j.state = UPD_IDLE;
        journal_save();
        return;
    }
    if (j.state == UPD_ROLLBACK) {
        /* Keep the running image in staging, so it can be applied again. */
        if (active_ok(&a)) {
            if (save_active_to(SLOT_STAGING, &a) != 0) {
                return;
            }
            j.staged_size = a.image_size + SIG_SIZE;
            j.staged_version = a.version;
        }
        j.state = UPD_ROLLBACK_SAVED;
        journal_save();
    }
    event("ROLLBACK installing the backup image");
    if (install(SLOT_BACKUP, j.backup_size) != 0) {
        return;                             /* retried next boot */
    }
    j.state = UPD_IDLE;
    j.attempts = 0;
    j.last_result = UPD_RESULT_USER_ROLLBACK;
    j.active_version = b.version;
    journal_save();
}

/* ---------------------------------------------------------------- main */

int main(void)
{
    int clk = clock_init_120mhz();
    board_pins_init();
    uart_init(clk == 0 ? BOARD_SYSCLK_HZ : BOARD_MSI_HZ);
    put("\nGTS2:BOOT:LOADER gts2-boot " BOOT_VERSION "\n");
    timebase_init();
    iwdg_start();

    int rc = emmc_init(&emmc);
    emmc_ok = rc == 0 && emmc.sectors > REGION_SECTORS;
    if (emmc_ok) {
        base = emmc.sectors - REGION_SECTORS;
    } else {
        event("ERROR eMMC not available: updates disabled");
    }
    journal_load();
    put("GTS2:BOOT:JOURNAL state=");
    putu(j.state);
    put(" attempts=");
    putu(j.attempts);
    put("\n");

    /* Run the update state machine until it settles. Each step moves the
     * state forward (or back to IDLE), so this ends. */
    for (int guard = 0; guard < 8; guard++) {
        uint32_t before = j.state;
        switch (j.state) {
        case UPD_PENDING:        do_pending(); break;
        case UPD_BACKED_UP:      do_backed_up(); break;
        case UPD_ROLLBACK:
        case UPD_ROLLBACK_SAVED: do_rollback(); break;
        case UPD_TRIAL:          do_trial(); guard = 8; break;
        default:                 guard = 8; break;
        }
        if (j.state == before && guard < 8) {
            break;                          /* a step failed: do not loop */
        }
    }

    gts2_image_header_t h;
    if (active_ok(&h)) {
        start_os(&h);
    }

    /* The OS in flash is damaged: restore from the eMMC. */
    event("DAMAGED the OS image in flash fails its check");
    gts2_image_header_t b;
    if (slot_verify(SLOT_BACKUP, j.backup_size, &b) == IMG_OK && install(SLOT_BACKUP, j.backup_size) == 0) {
        j.state = UPD_IDLE;
        j.last_result = UPD_RESULT_RECOVERED;
        j.active_version = b.version;
        journal_save();
    } else if (slot_verify(SLOT_STAGING, j.staged_size, &b) == IMG_OK && install(SLOT_STAGING, j.staged_size) == 0) {
        j.state = UPD_IDLE;
        j.last_result = UPD_RESULT_RECOVERED;
        j.active_version = b.version;
        journal_save();
    }
    if (active_ok(&h)) {
        start_os(&h);
    }
    recovery();
}
