/*
 * OS side of updates (docs/UPDATE.md):
 *   - receives a signed image (.gimg) into the eMMC staging slot,
 *   - checks it (header, CRC, Ed25519 signature, version) BEFORE asking the
 *     loader to install it (journal state PENDING), then reboots,
 *   - confirms a trial boot once the system has run for a while,
 *   - asks the loader for the backup image (rollback),
 *   - keeps the independent watchdog fed while the UI task answers.
 * The loader (firmware/boot) does the flash work and checks everything again.
 */
#include "update.h"

#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "timers.h"

#include "console.h"
#include "crc32.h"
#include "image.h"
#include "log.h"
#include "regs.h"
#include "settings.h"
#include "storage.h"
#include "sysinfo.h"
#include "ui/ui.h"

#define CONFIRM_AFTER_MS   10000u
#define WATCHDOG_PERIOD_MS 10000u
#define IWDG_KR            REG32(0x40003000u)

extern const gts2_image_header_t gts2_image_header;

static gts2_journal_t journal;
static int journal_ok;
static struct {
    int active;
    uint32_t size, got;
    uint8_t sector[512];
} rx;
static TimerHandle_t wd_timer, confirm_timer;
static volatile int ui_alive = 1;
static int wd_missed;

/* ---------------------------------------------------------------- journal */

static int journal_load(void)
{
    memset(&journal, 0, sizeof journal);
    journal_ok = storage_record_read(JOURNAL_SECTOR, JOURNAL_MAGIC, &journal, sizeof journal, NULL) ==
                 (int)sizeof journal;
    return journal_ok ? 0 : -1;
}

static int journal_save(void)
{
    return storage_record_write(JOURNAL_SECTOR, JOURNAL_MAGIC, &journal, sizeof journal);
}

const char *update_state_name(uint32_t s)
{
    static const char *const n[] = { "idle", "pending", "backed_up", "trial", "rollback", "rollback_saved" };
    return s < 6 ? n[s] : "?";
}

const char *update_result_name(uint32_t r)
{
    static const char *const n[] = { "none", "updated", "rolled_back", "rejected", "user_rollback", "recovered" };
    return r < 6 ? n[r] : "?";
}

int update_running_from_slot(void)
{
    return (uint32_t)(uintptr_t)&gts2_image_header == OS_BASE + IMAGE_HEADER_OFF;
}

/* ---------------------------------------------------------------- staging reader */

static int staging_read(void *ctx, uint32_t offset, uint8_t *buf, uint32_t len)
{
    (void)ctx;
    static uint8_t sec[512];
    while (len) {
        uint32_t s = offset / 512u, o = offset % 512u;
        if (s >= SLOT_SECTORS || storage_read(SLOT_STAGING + s, sec, 1) != 0) {
            return -1;
        }
        uint32_t n = 512u - o < len ? 512u - o : len;
        memcpy(buf, sec + o, n);
        buf += n;
        offset += n;
        len -= n;
    }
    return 0;
}

/* Checks the staged image and marks it for installation. */
static int stage_commit(uint32_t size, int force)
{
    gts2_image_header_t h;
    image_status_t s = image_verify(staging_read, NULL, SLOT_SECTORS * 512u, &h);
    if (s == IMG_OK && h.image_size + SIG_SIZE != size) {
        s = IMG_BAD_SIZE;
    }
    if (s != IMG_OK) {
        log_event("GTS2:UPDATE:REJECTED %s", image_status_name(s));
        console_error(image_status_name(s));
        return -1;
    }
    if (!force && h.version <= gts2_image_header.version) {
        log_event("GTS2:UPDATE:REJECTED version %u is not newer than %u", (unsigned)h.version,
                  (unsigned)gts2_image_header.version);
        console_error("not newer (use force)");
        return -1;
    }
    journal_load();
    journal.state = UPD_PENDING;
    journal.staged_size = size;
    journal.staged_version = h.version;
    journal.attempts = 0;
    if (journal_save() != 0) {
        console_error("journal write failed");
        return -1;
    }
    log_event("GTS2:UPDATE:STAGED version=%u size=%u", (unsigned)h.version, (unsigned)size);
    return 0;
}

/* ---------------------------------------------------------------- confirm, watchdog */

static void confirm_cb(TimerHandle_t t)
{
    (void)t;
    if (journal_load() != 0) {
        return;
    }
    if (journal.state == UPD_TRIAL && update_running_from_slot()) {
        journal.state = UPD_IDLE;
        journal.attempts = 0;
        journal.last_result = UPD_RESULT_UPDATED;
        journal.active_version = gts2_image_header.version;
        if (journal_save() == 0) {
            log_event("GTS2:UPDATE:CONFIRMED version=%u", (unsigned)gts2_image_header.version);
        }
    }
}

void update_ui_alive(void)
{
    ui_alive = 1;
}

static void watchdog_cb(TimerHandle_t t)
{
    (void)t;
    if (ui_alive) {
        IWDG_KR = 0xAAAAu;                         /* refresh (no effect if the loader did not start it) */
        ui_alive = 0;
        wd_missed = 0;
    } else if (++wd_missed == 2) {
        LOGE("os", "UI task does not answer: the watchdog will reset the watch");
    } else if (wd_missed < 2) {
        IWDG_KR = 0xAAAAu;                         /* one late answer is tolerated */
    }
    ui_notify(UI_EVT_PING);
}

/* ---------------------------------------------------------------- console */

static int hexval(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
         : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

static int cmd_update(int argc, char **argv)
{
    const char *sub = argc > 1 ? argv[1] : "status";
    if (strcmp(sub, "status") == 0) {
        journal_load();
        console_reply("running=%s version=%u build=%s slot=%d", OS_VERSION, (unsigned)gts2_image_header.version,
                      gts2_image_header.version_str, update_running_from_slot());
        console_reply("journal=%d state=%s attempts=%u last=%s", journal_ok, update_state_name(journal.state),
                      (unsigned)journal.attempts, update_result_name(journal.last_result));
        console_reply("staged=%u/%u backup=%u/%u", (unsigned)journal.staged_version, (unsigned)journal.staged_size,
                      (unsigned)journal.backup_version, (unsigned)journal.backup_size);
        return 0;
    }
    if (!settings_get(SET_DEV_MODE)) {
        console_error("developer mode is off");
        return -1;
    }
    if (strcmp(sub, "begin") == 0 && argc >= 3) {
        uint32_t size = (uint32_t)strtoul(argv[2], NULL, 10);
        if (size < 1024u || size > SLOT_SECTORS * 512u) {
            console_error("bad size");
            return -1;
        }
        rx.active = 1;
        rx.size = size;
        rx.got = 0;
        memset(rx.sector, 0xFF, sizeof rx.sector);
        return 0;
    }
    if (strcmp(sub, "data") == 0 && argc >= 3 && rx.active) {
        for (const char *h = argv[2]; h[0] && h[1]; h += 2) {
            int a = hexval(h[0]), b = hexval(h[1]);
            if (a < 0 || b < 0 || rx.got >= rx.size) {
                rx.active = 0;
                console_error("bad data");
                return -1;
            }
            rx.sector[rx.got % 512u] = (uint8_t)(a << 4 | b);
            rx.got++;
            if (rx.got % 512u == 0 || rx.got == rx.size) {
                if (storage_write(SLOT_STAGING + (rx.got - 1u) / 512u, rx.sector, 1) != 0) {
                    rx.active = 0;
                    console_error("write failed");
                    return -1;
                }
                memset(rx.sector, 0xFF, sizeof rx.sector);
            }
        }
        return 0;
    }
    if (strcmp(sub, "end") == 0 && rx.active) {
        rx.active = 0;
        if (rx.got != rx.size) {
            console_error("size mismatch");
            return -1;
        }
        return stage_commit(rx.size, argc > 2 && strcmp(argv[2], "force") == 0);
    }
    if (strcmp(sub, "apply") == 0 && argc >= 3) {
        /* The staging slot was filled by other means (another transport, or a test). */
        return stage_commit((uint32_t)strtoul(argv[2], NULL, 10), argc > 3 && strcmp(argv[3], "force") == 0);
    }
    if (strcmp(sub, "rollback") == 0) {
        journal_load();
        if (journal.backup_size == 0) {
            console_error("no backup image");
            return -1;
        }
        journal.state = UPD_ROLLBACK;
        if (journal_save() != 0) {
            console_error("journal write failed");
            return -1;
        }
        log_event("GTS2:UPDATE:ROLLBACK_REQUESTED to version=%u", (unsigned)journal.backup_version);
        return 0;
    }
    console_error("usage: update status | begin <size> | data <hex> | end [force] | apply <size> [force] | rollback");
    return -1;
}

void update_init(void)
{
    console_register("update", "update status|begin|data|end|apply|rollback", cmd_update);
}

void update_start(void)
{
    journal_load();
    if (journal_ok) {
        log_event("GTS2:UPDATE:BOOT state=%s attempts=%u last=%s version=%u", update_state_name(journal.state),
                  (unsigned)journal.attempts, update_result_name(journal.last_result),
                  (unsigned)gts2_image_header.version);
    }
    wd_timer = xTimerCreate("wd", pdMS_TO_TICKS(WATCHDOG_PERIOD_MS), pdTRUE, NULL, watchdog_cb);
    confirm_timer = xTimerCreate("confirm", pdMS_TO_TICKS(CONFIRM_AFTER_MS), pdFALSE, NULL, confirm_cb);
    xTimerStart(wd_timer, 0);
    xTimerStart(confirm_timer, 0);
}
