#ifndef GTS2_TIMEBASE_H
#define GTS2_TIMEBASE_H

#include <stdint.h>

/* Free-running 32.768 kHz time base on LPTIM2 (LPTIM1 stays free for the
 * self-test and the application). */
void timebase_init(void);
uint32_t time_ticks(void);              /* 32768 ticks per second, wraps */
uint32_t time_ms(void);
void delay_ms(uint32_t ms);

#endif
