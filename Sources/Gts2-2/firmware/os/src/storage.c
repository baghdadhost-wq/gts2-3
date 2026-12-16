#include "storage.h"

#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include "console.h"
#include "crc32.h"
#include "drivers/emmc.h"
#include "record.h"
#include "log.h"
#include "rtos_hooks.h"
#include "settings.h"

#define HEADER_MAGIC   "GTS2OSD1"
#define REC_MAGIC_SET  0x53455431u   /* "SET1" */
#define CRASH_MAGIC_ON_DISK 0x43525331u

typedef struct {
    char magic[8];
    uint32_t version;
    uint32_t region_sectors;
    uint32_t crash_next;     /* next crash ring index (kept up to date at boot) */
} header_t;

static SemaphoreHandle_t lock;
static int ready;
static uint32_t base;
static emmc_info_t info;
static uint32_t crash_next;

/* ------------------------------------------------------------ sectors */

static void take(void)
{
    if (lock && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        xSemaphoreTake(lock, portMAX_DELAY);
    }
}

static void give(void)
{
    if (lock && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        xSemaphoreGive(lock);
    }
}

int storage_ready(void)
{
    return ready;
}

uint32_t storage_base(void)
{
    return base;
}

int storage_read(uint32_t sector, void *buf, uint32_t count)
{
    if (!ready || sector + count > STORAGE_REGION_SECTORS) {
        return -1;
    }
    take();
    int rc = emmc_read(base + sector, buf, count);
    give();
    return rc;
}

int storage_write(uint32_t sector, const void *buf, uint32_t count)
{
    if (!ready || sector + count > STORAGE_REGION_SECTORS) {
        return -1;
    }
    take();
    int rc = emmc_write(base + sector, buf, count);
    give();
    return rc;
}

/* ------------------------------------------------------------ records (common/record.c) */

static int sec_read(uint32_t sector, void *buf)
{
    return emmc_read(base + sector, buf, 1);
}

static int sec_write(uint32_t sector, const void *buf)
{
    return emmc_write(base + sector, buf, 1);
}

int storage_record_read(uint32_t sector_a, uint32_t magic, void *data, uint32_t max, uint32_t *seq)
{
    if (!ready) {
        return -2;
    }
    take();
    int rc = record_read(sec_read, sector_a, magic, data, max, seq);
    give();
    return rc;
}

int storage_record_write(uint32_t sector_a, uint32_t magic, const void *data, uint32_t len)
{
    if (!ready) {
        return -2;
    }
    take();
    int rc = record_write(sec_read, sec_write, sector_a, magic, data, len);
    give();
    return rc;
}

/* ------------------------------------------------------------ settings backend */

void settings_mark_clean(void);

int settings_save(void)
{
    uint8_t buf[RECORD_MAX_DATA];
    int n = settings_serialize(buf, sizeof buf);
    int rc = storage_record_write(ST_SETTINGS, REC_MAGIC_SET, buf, (uint32_t)n);
    if (rc == 0) {
        settings_mark_clean();
    }
    return rc;
}

int settings_load(void)
{
    uint8_t buf[RECORD_MAX_DATA];
    uint32_t seq = 0;
    int n = storage_record_read(ST_SETTINGS, REC_MAGIC_SET, buf, sizeof buf, &seq);
    if (n < 0) {
        return -1;
    }
    int applied = settings_deserialize(buf, n);
    log_event("GTS2:OS:SETTINGS:LOADED seq=%u values=%d", (unsigned)seq, applied);
    return 0;
}

/* ------------------------------------------------------------ crash log */

typedef struct {
    uint32_t magic;
    uint32_t index;
    uint32_t len;
    uint32_t crc;
    uint8_t data[496];
} crash_sector_t;

void storage_crash_append_unlocked(const void *record, uint32_t len)
{
    if (!ready || len > sizeof(((crash_sector_t *)0)->data)) {
        return;
    }
    static crash_sector_t s;
    memset(&s, 0, sizeof s);
    s.magic = CRASH_MAGIC_ON_DISK;
    s.index = crash_next;
    s.len = len;
    memcpy(s.data, record, len);
    s.crc = crc32(s.data, len);
    /* Direct driver call: may run with interrupts off from the fault path.
     * If a transfer was in progress the write may fail; nothing else is lost. */
    (void)emmc_write(base + ST_CRASH_FIRST + crash_next % ST_CRASH_COUNT, &s, 1);
    crash_next++;
}

static int cmd_crashlog(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    static crash_sector_t s;
    int found = 0;
    for (uint32_t i = 0; i < ST_CRASH_COUNT; i++) {
        if (storage_read(ST_CRASH_FIRST + i, &s, 1) != 0) {
            console_error("read failed");
            return -1;
        }
        if (s.magic != CRASH_MAGIC_ON_DISK || s.len > sizeof s.data || crc32(s.data, s.len) != s.crc) {
            continue;
        }
        crash_record_t c;
        memcpy(&c, s.data, sizeof c < s.len ? sizeof c : s.len);
        console_reply("#%u %s file=%s line=%u task=%s uptime_ms=%u", (unsigned)s.index, c.what, c.file,
                      (unsigned)c.line, c.task, (unsigned)c.uptime_ms);
        found++;
    }
    console_reply("crashes=%d", found);
    return 0;
}

static int cmd_storage(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "wipe-settings") == 0) {
        static uint8_t zero[1024];
        return storage_write(ST_SETTINGS, zero, 2);
    }
    console_reply("ready=%d sectors=%u base=%u region=%u rev=%u cid=%08X", ready, (unsigned)info.sectors,
                  (unsigned)base, (unsigned)STORAGE_REGION_SECTORS, (unsigned)info.ext_csd_rev,
                  (unsigned)info.cid[0]);
    return 0;
}

/* ------------------------------------------------------------ init */

void storage_init(void)
{
    lock = xSemaphoreCreateMutex();
    console_register("storage", "storage [wipe-settings]: eMMC region info", cmd_storage);
    console_register("crashlog", "crashes saved on the eMMC", cmd_crashlog);
    int rc = emmc_init(&info);
    if (rc != 0 || info.sectors <= STORAGE_REGION_SECTORS) {
        log_event("GTS2:OS:STORAGE:FAIL rc=%d sectors=%u", rc, (unsigned)info.sectors);
        return;
    }
    base = info.sectors - STORAGE_REGION_SECTORS;
    ready = 1;

    static header_t h[16];                            /* one sector */
    if (emmc_read(base + ST_HEADER, h, 1) != 0) {
        ready = 0;
        log_event("GTS2:OS:STORAGE:FAIL read");
        return;
    }
    int fresh = memcmp(h[0].magic, HEADER_MAGIC, 8) != 0;
    if (fresh) {
        memset(h, 0, 512);
        memcpy(h[0].magic, HEADER_MAGIC, 8);
        h[0].version = 1;
        h[0].region_sectors = STORAGE_REGION_SECTORS;
        (void)emmc_write(base + ST_HEADER, h, 1);
    }
    /* Find the next free crash slot: one past the highest index found. */
    static crash_sector_t s;
    crash_next = 0;
    for (uint32_t i = 0; i < ST_CRASH_COUNT; i++) {
        if (emmc_read(base + ST_CRASH_FIRST + i, &s, 1) == 0 && s.magic == CRASH_MAGIC_ON_DISK &&
            s.index + 1 > crash_next) {
            crash_next = s.index + 1;
        }
    }
    log_event("GTS2:OS:STORAGE:READY sectors=%u base=%u %s", (unsigned)info.sectors, (unsigned)base,
              fresh ? "formatted" : "found");
}
