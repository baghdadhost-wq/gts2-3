/* CPU, memory and power statistics for the developer mode and the console. */
#ifndef GTS2_OS_SYSINFO_H
#define GTS2_OS_SYSINFO_H

#include <stdint.h>

#define OS_NAME    "GTS2-OS"
#define OS_VERSION "0.1.0"

typedef struct {
    uint32_t window_ms;          /* length of the last measurement window */
    uint32_t cpu_load_permille;  /* 1000 - idle share, 0..1000 */
    uint32_t sleeps;             /* tickless sleeps in the window */
    uint32_t heap_free, heap_min_free, heap_total;     /* FreeRTOS heap (SRAM) */
    uint32_t lv_free, lv_total, lv_used_pct, lv_frag_pct; /* LVGL heap (PSRAM) */
    uint32_t tasks;
    uint64_t uptime_ms;
} sysinfo_t;

/* Closes the current measurement window and fills *out. */
void sysinfo_sample(sysinfo_t *out);
uint32_t sysinfo_mcu_devid(void);
uint32_t sysinfo_mcu_revid(void);
void sysinfo_uid(uint32_t uid[3]);
/* Writes one line per task: "name state prio stack_free_words cpu_permille". */
int sysinfo_tasks(char *buf, int size);

#endif
