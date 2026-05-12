#include "input.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#define DEBOUNCE_MS         8
#define COMBO_WINDOW_MS     60      /* both pressed within this → combo */
#define DAS_INITIAL_MS      200     /* first auto-repeat after this delay */
#define DAS_INTERVAL_MS     60      /* repeat period afterwards */
#define COMBO_LONG_MS       250     /* both held this long → hard drop */
#define POLL_MS             5

static const char *TAG = "input";

typedef struct {
    int gpio;
    input_event_t move_evt;
    bool pressed;
    bool raw;
    int64_t last_change_us;
    int64_t press_us;
    int64_t next_repeat_us;
    bool first_move_done;
    bool consumed;          /* press has been resolved (single move or combo) */
} btn_t;

static btn_t btns[2];
static QueueHandle_t evt_queue;

static bool combo_active;
static int64_t combo_start_us;
static bool combo_hard_drop_fired;

static void emit(input_event_t e)
{
    xQueueSend(evt_queue, &e, 0);
}

static void update_btn(btn_t *b, int64_t now)
{
    int raw_level = gpio_get_level(b->gpio);
    bool raw_pressed = (raw_level == 0);

    if (raw_pressed != b->raw) {
        b->raw = raw_pressed;
        b->last_change_us = now;
    }
    if ((now - b->last_change_us) < (DEBOUNCE_MS * 1000LL)) return;

    if (raw_pressed != b->pressed) {
        b->pressed = raw_pressed;
        if (raw_pressed) {
            b->press_us = now;
            b->first_move_done = false;
            b->consumed = false;
            b->next_repeat_us = 0;
        } else {
            b->next_repeat_us = 0;
        }
    }
}

static void poll(void)
{
    int64_t now = esp_timer_get_time();
    update_btn(&btns[0], now);
    update_btn(&btns[1], now);

    bool b0 = btns[0].pressed;
    bool b1 = btns[1].pressed;

    /* Detect combo activation: both pressed within COMBO_WINDOW_MS */
    if (!combo_active && b0 && b1) {
        int64_t p0 = btns[0].press_us;
        int64_t p1 = btns[1].press_us;
        int64_t delta = (p0 > p1) ? (p0 - p1) : (p1 - p0);
        if (delta <= COMBO_WINDOW_MS * 1000LL &&
            !btns[0].consumed && !btns[1].consumed) {
            combo_active = true;
            combo_start_us = (p0 > p1) ? p0 : p1;
            combo_hard_drop_fired = false;
            btns[0].consumed = true;
            btns[1].consumed = true;
            btns[0].first_move_done = true;
            btns[1].first_move_done = true;
        }
    }

    /* Combo held → hard drop */
    if (combo_active && !combo_hard_drop_fired &&
        (now - combo_start_us) >= COMBO_LONG_MS * 1000LL) {
        emit(INPUT_HARD_DROP);
        combo_hard_drop_fired = true;
    }

    /* Combo released → rotate (unless hard-drop already fired) */
    if (combo_active && !(b0 && b1)) {
        if (!combo_hard_drop_fired) {
            emit(INPUT_ROTATE);
        }
        combo_active = false;
        combo_hard_drop_fired = false;
        /* Any button still held after combo: suppress its DAS until release */
        if (b0) btns[0].consumed = true;
        if (b1) btns[1].consumed = true;
    }

    if (combo_active) return;

    /* Single-button per-button logic */
    for (int i = 0; i < 2; i++) {
        btn_t *b = &btns[i];
        btn_t *o = &btns[1 - i];

        if (b->pressed && !b->consumed) {
            if (!b->first_move_done) {
                int64_t held = now - b->press_us;
                if (held >= COMBO_WINDOW_MS * 1000LL && !o->pressed) {
                    /* Combo window passed and other button never joined → fire */
                    emit(b->move_evt);
                    b->first_move_done = true;
                    b->next_repeat_us = now + DAS_INITIAL_MS * 1000LL;
                }
            } else {
                /* Auto-repeat (DAS) */
                if (now >= b->next_repeat_us) {
                    emit(b->move_evt);
                    b->next_repeat_us = now + DAS_INTERVAL_MS * 1000LL;
                }
            }
        } else if (!b->pressed && !b->consumed) {
            /* Released before combo window expired and no first move emitted —
             * if the other button wasn't pressed during this press, treat as
             * a quick single tap. */
            int64_t held = now - b->press_us;
            if (!b->first_move_done && held < COMBO_WINDOW_MS * 1000LL && !o->pressed) {
                emit(b->move_evt);
            }
            b->consumed = true;
            b->first_move_done = true;
        }
    }
}

static void input_task(void *arg)
{
    while (1) {
        poll();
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

    btns[0] = (btn_t){
        .gpio = btn1_gpio,
        .move_evt = INPUT_LEFT,
        .consumed = true,
    };
    btns[1] = (btn_t){
        .gpio = btn2_gpio,
        .move_evt = INPUT_RIGHT,
        .consumed = true,
    };

    evt_queue = xQueueCreate(16, sizeof(input_event_t));
    configASSERT(evt_queue);
    xTaskCreatePinnedToCore(input_task, "input", 3 * 1024, NULL, 5, NULL, 0);
    ESP_LOGI(TAG, "input ready: btn1=%d (left) btn2=%d (right)", btn1_gpio, btn2_gpio);
}

bool input_wait_event(input_event_t *out, uint32_t timeout_ms)
{
    TickType_t ticks = (timeout_ms == UINT32_MAX) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    return xQueueReceive(evt_queue, out, ticks) == pdTRUE;
}
