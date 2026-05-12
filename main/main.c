#include <stdio.h>
#include <inttypes.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_random.h"
#include "nvs_flash.h"

#include "lvgl.h"
#include "lvgl_setup.h"

#include "tetris.h"
#include "tetris_render.h"
#include "input.h"

static const char *TAG = "tetris";

#define PIN_BUTTON_1   0     /* BOOT button on T-Display-S3 */
#define PIN_BUTTON_2   14    /* Side user button */

/*
 * Control mapping (2 buttons, 6 gestures):
 *   BTN1 short tap  -> move left
 *   BTN1 long press -> rotate CW
 *   BTN1 double tap -> hold piece
 *   BTN2 short tap  -> move right
 *   BTN2 long press -> hard drop
 *   BTN2 double tap -> soft drop step
 */
static tetris_input_t map_event(input_event_t e)
{
    switch (e) {
    case INPUT_BTN1_TAP:    return TETRIS_INPUT_LEFT;
    case INPUT_BTN1_LONG:   return TETRIS_INPUT_ROTATE_CW;
    case INPUT_BTN1_DOUBLE: return TETRIS_INPUT_HOLD;
    case INPUT_BTN2_TAP:    return TETRIS_INPUT_RIGHT;
    case INPUT_BTN2_LONG:   return TETRIS_INPUT_HARD_DROP;
    case INPUT_BTN2_DOUBLE: return TETRIS_INPUT_SOFT_DROP;
    }
    return TETRIS_INPUT_SOFT_DROP;
}

static void game_task(void *arg)
{
    tetris_game_t game;
    uint32_t seed = esp_random();
    tetris_init(&game, seed);

    if (bsp_display_lock(0)) {
        tetris_render_init();
        tetris_render_update(&game);
        bsp_display_unlock();
    }

    const uint32_t frame_ms = 33;   /* ~30 fps redraw cap */
    uint32_t last_draw = 0;

    while (1) {
        uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);

        /* Drain all pending input events without blocking */
        input_event_t ev;
        bool changed = false;
        while (input_wait_event(&ev, 0)) {
            tetris_input_t in = map_event(ev);
            if (tetris_input(&game, in, now)) {
                changed = true;
            }
        }

        uint32_t prev_score = game.score;
        uint32_t prev_lines = game.lines;
        tetris_tick(&game, now);
        if (game.score != prev_score || game.lines != prev_lines) changed = true;

        if (changed || (now - last_draw) >= frame_ms) {
            if (bsp_display_lock(20)) {
                tetris_render_update(&game);
                bsp_display_unlock();
                last_draw = now;
            }
        }

        /* Wait for next input or up to ~16ms to keep gravity smooth */
        input_event_t peek;
        if (input_wait_event(&peek, 16)) {
            tetris_input_t in = map_event(peek);
            uint32_t now2 = (uint32_t)(esp_timer_get_time() / 1000);
            tetris_input(&game, in, now2);
        }
    }
}

void app_main(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        nvs_flash_init();
    }

    ESP_LOGI(TAG, "Booting tetris-esp");

    lvgl_setup();
    input_init(PIN_BUTTON_1, PIN_BUTTON_2);

    xTaskCreatePinnedToCore(game_task, "game", 6 * 1024, NULL, 5, NULL, 0);
}
