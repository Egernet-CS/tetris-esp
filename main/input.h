#ifndef INPUT_H
#define INPUT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    INPUT_BTN1_TAP,        /* short press, single */
    INPUT_BTN1_DOUBLE,     /* two short presses inside the double-tap window */
    INPUT_BTN1_LONG,       /* held > long threshold */
    INPUT_BTN2_TAP,
    INPUT_BTN2_DOUBLE,
    INPUT_BTN2_LONG,
} input_event_t;

/* Initialize buttons on the given GPIOs and the event queue.
 * Events are pushed via FreeRTOS queue; use input_wait_event to consume. */
void input_init(int btn1_gpio, int btn2_gpio);

/* Block (up to timeout_ms) until an event is available.
 * Returns true if an event was dequeued. */
bool input_wait_event(input_event_t *out, uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif /* INPUT_H */
