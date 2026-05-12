#include "input.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#define DEBOUNCE_MS       20
#define LONG_PRESS_MS     450    /* press held this long → LONG (fires on release if no double) */
#define DOUBLE_TAP_MS     280    /* second tap within this window after a release → DOUBLE */
#define POLL_MS           5

static const char *TAG = "input";

typedef struct {
    int gpio;
    input_event_t tap_evt;
    input_event_t double_evt;
    input_event_t long_evt;

    /* state machine */
    bool level;              /* current debounced logical: true = pressed */
    bool raw_level;
    int64_t last_change_us;  /* for debounce */
    int64_t press_start_us;
    int64_t last_release_us;
    bool pending_tap;        /* a single tap is pending; fires on timeout if no second tap */
    bool long_fired;         /* long event already emitted in this hold */
} btn_state_t;

static btn_state_t btns[2];
static QueueHandle_t evt_queue;

static void emit(input_event_t e)
{
    xQueueSend(evt_queue, &e, 0);
}

static void poll_btn(btn_state_t *b, int64_t now_us)
{
    int raw = gpio_get_level(b->gpio);    /* button to GND, pulled-up: pressed = 0 */
    bool pressed = (raw == 0);

    /* Debounce */
    if (pressed != b->raw_level) {
        b->raw_level = pressed;
        b->last_change_us = now_us;
    }
    if ((now_us - b->last_change_us) < (DEBOUNCE_MS * 1000LL)) {
        /* still bouncing — but we can still time out pending taps */
    } else if (pressed != b->level) {
        b->level = pressed;
        if (pressed) {
            b->press_start_us = now_us;
            b->long_fired = false;
        } else {
            int64_t held_us = now_us - b->press_start_us;
            if (b->long_fired) {
                /* LONG already emitted on hold — release is silent. */
            } else if (held_us >= LONG_PRESS_MS * 1000LL) {
                /* shouldn't reach here normally; long fires while held. */
                emit(b->long_evt);
            } else {
                /* short release: check for double-tap */
                if (b->pending_tap &&
                    (now_us - b->last_release_us) <= DOUBLE_TAP_MS * 1000LL) {
                    emit(b->double_evt);
                    b->pending_tap = false;
                } else {
                    b->pending_tap = true;
                }
                b->last_release_us = now_us;
            }
        }
    }

    /* Fire LONG while still held */
    if (b->level && !b->long_fired &&
        (now_us - b->press_start_us) >= LONG_PRESS_MS * 1000LL) {
        emit(b->long_evt);
        b->long_fired = true;
        b->pending_tap = false; /* a long press cancels any pending tap */
    }

    /* Resolve pending single tap after double-tap window expires */
    if (b->pending_tap && !b->level &&
        (now_us - b->last_release_us) > DOUBLE_TAP_MS * 1000LL) {
        emit(b->tap_evt);
        b->pending_tap = false;
    }
}

static void input_task(void *arg)
{
    while (1) {
        int64_t now = esp_timer_get_time();
        poll_btn(&btns[0], now);
        poll_btn(&btns[1], now);
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}

void input_init(int btn1_gpio, int btn2_gpio)
{
    gpio_config_t cfg = {
        .intr_type = GPIO_INTR_DISABLE,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .pin_bit_mask = (1ULL << btn1_gpio) | (1ULL << btn2_gpio),
    };
    ESP_ERROR_CHECK(gpio_config(&cfg));

    btns[0] = (btn_state_t){
        .gpio = btn1_gpio,
        .tap_evt = INPUT_BTN1_TAP,
        .double_evt = INPUT_BTN1_DOUBLE,
        .long_evt = INPUT_BTN1_LONG,
    };
    btns[1] = (btn_state_t){
        .gpio = btn2_gpio,
        .tap_evt = INPUT_BTN2_TAP,
        .double_evt = INPUT_BTN2_DOUBLE,
        .long_evt = INPUT_BTN2_LONG,
    };

    evt_queue = xQueueCreate(16, sizeof(input_event_t));
    configASSERT(evt_queue);
    xTaskCreatePinnedToCore(input_task, "input", 3 * 1024, NULL, 5, NULL, 0);
    ESP_LOGI(TAG, "input ready: btn1=%d btn2=%d", btn1_gpio, btn2_gpio);
}

bool input_wait_event(input_event_t *out, uint32_t timeout_ms)
{
    TickType_t ticks = (timeout_ms == UINT32_MAX) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    return xQueueReceive(evt_queue, out, ticks) == pdTRUE;
}
