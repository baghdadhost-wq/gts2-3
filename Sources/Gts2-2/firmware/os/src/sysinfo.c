#include "sysinfo.h"

#include "FreeRTOS.h"
#include "task.h"
#include "lvgl.h"

#include "regs.h"
#include "timebase.h"
#include "wallclock.h"

static volatile uint32_t sleep_count;
static uint32_t last_total, last_idle, last_sleeps;

void gts2_sleep_count(void)
{
    sleep_count++;
}

static uint32_t lv_heap_ready;

void sysinfo_sample(sysinfo_t *out)
{
    uint32_t total = portGET_RUN_TIME_COUNTER_VALUE();
    uint32_t idle = ulTaskGetIdleRunTimeCounter();
    uint32_t dt = total - last_total;
    uint32_t di = idle - last_idle;
    last_total = total;
    last_idle = idle;

    out->window_ms = (uint32_t)((uint64_t)dt * 1000u / timebase_hz());
    out->cpu_load_permille = dt ? 1000u - (uint32_t)((uint64_t)di * 1000u / dt) : 0;
    if (out->cpu_load_permille > 1000u) {
        out->cpu_load_permille = 0;
    }
    uint32_t s = sleep_count;
    out->sleeps = s - last_sleeps;
    last_sleeps = s;

    out->heap_free = xPortGetFreeHeapSize();
    out->heap_min_free = xPortGetMinimumEverFreeHeapSize();
    out->heap_total = configTOTAL_HEAP_SIZE;

    lv_heap_ready = lv_is_initialized();
    if (lv_heap_ready) {
        lv_mem_monitor_t m;
        lv_mem_monitor(&m);
        out->lv_free = m.free_size;
        out->lv_total = m.total_size;
        out->lv_used_pct = m.used_pct;
        out->lv_frag_pct = m.frag_pct;
    } else {
        out->lv_free = out->lv_total = out->lv_used_pct = out->lv_frag_pct = 0;
    }
    out->tasks = uxTaskGetNumberOfTasks();
    out->uptime_ms = uptime_ms();
}

uint32_t sysinfo_mcu_devid(void)
{
    return DBGMCU_IDCODE & 0xFFFu;
}

uint32_t sysinfo_mcu_revid(void)
{
    return DBGMCU_IDCODE >> 16;
}

void sysinfo_uid(uint32_t uid[3])
{
    /* 96-bit unique device ID (RM0432 section 59.1). */
    const volatile uint32_t *p = (const volatile uint32_t *)0x1FFF7590u;
    uid[0] = p[0];
    uid[1] = p[1];
    uid[2] = p[2];
}

int sysinfo_tasks(char *buf, int size)
{
    static TaskStatus_t st[12];
    static uint32_t prev_rt[12];
    static TaskHandle_t prev_h[12];
    static uint32_t prev_total;
    uint32_t total;
    UBaseType_t n = uxTaskGetSystemState(st, 12, &total);
    uint32_t dt = total - prev_total;
    prev_total = total;
    static const char states[] = "XRBSDI";     /* running, ready, blocked, suspended, deleted, invalid */
    int len = 0;
    for (UBaseType_t i = 0; i < n && len < size - 48; i++) {
        uint32_t prev = 0;
        for (int j = 0; j < 12; j++) {
            if (prev_h[j] == st[i].xHandle) {
                prev = prev_rt[j];
            }
        }
        uint32_t used = st[i].ulRunTimeCounter - prev;
        uint32_t pm = dt ? (uint32_t)((uint64_t)used * 1000u / dt) : 0;
        len += lv_snprintf(buf + len, (size_t)(size - len), "%s %c %u %u %u\n",
                           st[i].pcTaskName, states[st[i].eCurrentState < 6 ? st[i].eCurrentState : 5],
                           (unsigned)st[i].uxCurrentPriority, (unsigned)st[i].usStackHighWaterMark,
                           (unsigned)pm);
    }
    for (UBaseType_t i = 0; i < 12; i++) {
        prev_h[i] = i < n ? st[i].xHandle : 0;
        prev_rt[i] = i < n ? st[i].ulRunTimeCounter : 0;
    }
    return len;
}
