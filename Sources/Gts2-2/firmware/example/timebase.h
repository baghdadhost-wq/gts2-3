#ifndef GTS2_TIMEBASE_H
#define GTS2_TIMEBASE_H

#include <stdint.h>

/* Free-running time base on LPTIM2 at 32.768 kHz (LSE) or 32 kHz (LSI
 * fallback) divided by 8; LPTIM1 stays free for the self-test and the
 * application. */
void timebase_init(void);
uint32_t timebase_hz(void);             /* 4096 (LSE) or 4000 (LSI) */
uint32_t timebase_lse(void);            /* 1 when running from LSE */
/* Counts counter wraps (every 16 s) in the LPTIM2 interrupt (IRQ 66) so
 * long sleeps lose no time. priority_bits: the NVIC priority byte. */
void timebase_enable_irq(unsigned priority_bits);
uint32_t time_ticks(void);              /* timebase_hz() ticks per second, wraps */
uint32_t time_ms(void);
void delay_ms(uint32_t ms);             /* weak: an RTOS may override it */
void delay_ms_busy(uint32_t ms);        /* always spins */

#endif
