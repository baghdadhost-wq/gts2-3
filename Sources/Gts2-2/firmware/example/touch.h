/*
 * CYTTSP5 (Parade/Cypress TrueTouch Gen5) touch controller on I2C2 0x24,
 * HID-over-I2C. INT = PG1 (active low, EXTI1), XRES = PF13.
 * The panel is mounted rotated: screen_x = raw_y, screen_y = 442 - raw_x
 * (same mapping as the stock driver at 0x080EADDC).
 */
#ifndef GTS2_TOUCH_H
#define GTS2_TOUCH_H

#include <stdint.h>

typedef struct {
    uint8_t  touching;   /* 1 = finger down */
    uint16_t x, y;       /* screen pixels */
} touch_point_t;

typedef enum {
    TOUCH_NONE = 0,
    TOUCH_DOWN,
    TOUCH_MOVE,
    TOUCH_UP,
} touch_event_t;

/* Reset + HID descriptor check. Returns 0 when the controller answered with
 * a valid descriptor; *vendor receives the HID vendor ID (0x04B4 Cypress). */
int touch_init(uint16_t *vendor);
/* Reads pending reports until one gives an event (TOUCH_NONE if none);
 * call again while it returns an event. */
touch_event_t touch_poll(touch_point_t *p);
/* Number of INT falling edges seen (for diagnostics). */
uint32_t touch_irq_count(void);

void touch_isr(void);
void touch_irq_hook(void);   /* weak, called from touch_isr() */

#endif
