#ifndef INPUT_H
#define INPUT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Two-button gesture vocabulary, post-DAS rewrite:
 *
 *   INPUT_LEFT       — BTN1 tap, or DAS auto-repeat while BTN1 held alone
 *   INPUT_RIGHT      — BTN2 tap, or DAS auto-repeat while BTN2 held alone
 *   INPUT_ROTATE     — both buttons pressed within combo window, then released
 *   INPUT_HARD_DROP  — both buttons held together past long-press threshold
 */
typedef enum {
    INPUT_LEFT,
    INPUT_RIGHT,
    INPUT_ROTATE,
    INPUT_HARD_DROP,
} input_event_t;

void input_init(int btn1_gpio, int btn2_gpio);

bool input_wait_event(input_event_t *out, uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif /* INPUT_H */
