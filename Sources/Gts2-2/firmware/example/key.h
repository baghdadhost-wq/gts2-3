/* Button key 0 on PF10 (active low, EXTI10 both edges), debounced. */
#ifndef GTS2_KEY_H
#define GTS2_KEY_H

#include <stdint.h>

#define KEY_DEBOUNCE_MS 20u

typedef enum { KEY_EVT_NONE = 0, KEY_EVT_DOWN, KEY_EVT_UP } key_event_t;

void key_init(void);
int key_is_down(void);
/* Call from the main loop: returns a debounced edge, at most one per call. */
key_event_t key_poll(void);

void key_isr(void);
void key_irq_hook(void);     /* weak, called from key_isr() */

#endif
