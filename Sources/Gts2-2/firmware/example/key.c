#include "key.h"
#include "board.h"
#include "gpio.h"
#include "timebase.h"

static volatile uint8_t edge;
static volatile uint32_t edge_ms;
static uint8_t stable_down;

/* Weak hook: an RTOS build wakes the input task from here. */
__attribute__((weak)) void key_irq_hook(void) {}

void key_isr(void)
{
    edge = 1;
    edge_ms = time_ms();
    key_irq_hook();
}

void key_init(void)
{
    gpio_input(KEY0_PORT, KEY0_PIN, GPIO_PULL_UP);
    exti_setup(KEY0_PORT, KEY0_PIN, 1, 1);
    nvic_enable(IRQ_EXTI15_10);
    stable_down = (uint8_t)key_is_down();
    edge = 0;
}

int key_is_down(void)
{
    return gpio_read(KEY0_PORT, KEY0_PIN) == 0;
}

key_event_t key_poll(void)
{
    if (!edge || time_ms() - edge_ms < KEY_DEBOUNCE_MS) {
        return KEY_EVT_NONE;
    }
    edge = 0;
    uint8_t down = (uint8_t)key_is_down();
    if (down == stable_down) {
        return KEY_EVT_NONE;                 /* bounce: no net change */
    }
    stable_down = down;
    return down ? KEY_EVT_DOWN : KEY_EVT_UP;
}
