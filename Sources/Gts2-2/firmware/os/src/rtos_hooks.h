#ifndef GTS2_OS_RTOS_HOOKS_H
#define GTS2_OS_RTOS_HOOKS_H

#include <stdint.h>

/* Interrupt priority used by every driver interrupt that talks to the
 * kernel (must be >= configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY). */
#define IRQ_PRIO_DRIVER 6u

void rtos_bus_locks_init(void);
void rtos_irq_priority(unsigned irq, unsigned prio);

/* Last fatal error, in a RAM section the startup code does not clear.
 * On the STM32 SRAM keeps its content over a system reset; whether the
 * emulator keeps it depends on how the reset is modelled. */
#define CRASH_MAGIC 0x43525348u   /* "CRSH" */
typedef struct {
    uint32_t magic;
    uint32_t count;
    uint32_t line;
    uint32_t uptime_ms;
    char what[16];
    char file[32];
    char task[16];
} crash_record_t;

extern crash_record_t crash_record;
int crash_record_valid(void);
void crash_record_clear(void);

#endif
