#include <stdio.h>
#include "lvgl_setup.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_lcd_panel_ops.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

static const char *TAG = "lvgl_setup";

/* T-Display-S3 pin map (i80 8-bit parallel) */
#define LCD_PIXEL_CLOCK_HZ    (10 * 1000 * 1000)
#define LCD_BK_LIGHT_ON       1
#define PIN_NUM_DATA0         39
#define PIN_NUM_DATA1         40
#define PIN_NUM_DATA2         41
#define PIN_NUM_DATA3         42
#define PIN_NUM_DATA4         45
#define PIN_NUM_DATA5         46
#define PIN_NUM_DATA6         47
#define PIN_NUM_DATA7         48
#define PIN_NUM_PCLK          8
#define PIN_NUM_CS            6
#define PIN_NUM_DC            7
#define PIN_NUM_RST           5
#define PIN_NUM_BK_LIGHT      38
#define PIN_NUM_POWER         15
#define PIN_LCD_RD            9

#define LCD_CMD_BITS          8
#define LCD_PARAM_BITS        8
#define LVGL_TICK_PERIOD_MS   2
#define LVGL_BUF_LINES        40    /* draw buffer height in lines (~1/4 screen) */

static SemaphoreHandle_t lvgl_mux;

static bool notify_flush_ready(esp_lcd_panel_io_handle_t io,
                               esp_lcd_panel_io_event_data_t *edata,
                               void *user_ctx)
{
    lv_disp_drv_t *drv = (lv_disp_drv_t *)user_ctx;
    lv_disp_flush_ready(drv);
    return false;
}

static void lvgl_flush_cb(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_map)
{
    esp_lcd_panel_handle_t panel = (esp_lcd_panel_handle_t)drv->user_data;
    esp_lcd_panel_draw_bitmap(panel, area->x1, area->y1, area->x2 + 1, area->y2 + 1, color_map);
}

static void increase_lvgl_tick(void *arg)
{
    lv_tick_inc(LVGL_TICK_PERIOD_MS);
}

static void lvgl_task(void *arg)
{
    ESP_LOGI(TAG, "LVGL task running");
    while (1) {
        uint32_t delay_ms = 5;
        if (bsp_display_lock(0)) {
            delay_ms = lv_timer_handler();
            bsp_display_unlock();
        }
        if (delay_ms > 500) delay_ms = 500;
        if (delay_ms < 5)   delay_ms = 5;
        vTaskDelay(pdMS_TO_TICKS(delay_ms));
    }
}

void lvgl_setup(void)
{
    static lv_disp_draw_buf_t disp_buf;
    static lv_disp_drv_t disp_drv;

    /* Power rail for LCD on T-Display-S3 */
    gpio_config_t pwr_cfg = {
        .mode = GPIO_MODE_OUTPUT,
        .pin_bit_mask = 1ULL << PIN_NUM_POWER,
    };
    ESP_ERROR_CHECK(gpio_config(&pwr_cfg));
    gpio_set_level(PIN_NUM_POWER, LCD_BK_LIGHT_ON);

    /* RD pin must be pulled high while idle */
    gpio_config_t rd_cfg = {
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pin_bit_mask = 1ULL << PIN_LCD_RD,
    };
    ESP_ERROR_CHECK(gpio_config(&rd_cfg));

    /* Backlight on */
    gpio_config_t bk_cfg = {
        .mode = GPIO_MODE_OUTPUT,
        .pin_bit_mask = 1ULL << PIN_NUM_BK_LIGHT,
    };
    ESP_ERROR_CHECK(gpio_config(&bk_cfg));
    gpio_set_level(PIN_NUM_BK_LIGHT, LCD_BK_LIGHT_ON);

    ESP_LOGI(TAG, "Init i80 bus");
    esp_lcd_i80_bus_handle_t i80_bus = NULL;
    esp_lcd_i80_bus_config_t bus_cfg = {
        .clk_src = LCD_CLK_SRC_DEFAULT,
        .dc_gpio_num = PIN_NUM_DC,
        .wr_gpio_num = PIN_NUM_PCLK,
        .data_gpio_nums = {
            PIN_NUM_DATA0, PIN_NUM_DATA1, PIN_NUM_DATA2, PIN_NUM_DATA3,
            PIN_NUM_DATA4, PIN_NUM_DATA5, PIN_NUM_DATA6, PIN_NUM_DATA7,
        },
        .bus_width = 8,
        .max_transfer_bytes = DISP_H_RES * LVGL_BUF_LINES * sizeof(uint16_t) + 8,
    };
    ESP_ERROR_CHECK(esp_lcd_new_i80_bus(&bus_cfg, &i80_bus));

    esp_lcd_panel_io_handle_t io_handle = NULL;
    esp_lcd_panel_io_i80_config_t io_cfg = {
        .cs_gpio_num = PIN_NUM_CS,
        .pclk_hz = LCD_PIXEL_CLOCK_HZ,
        .trans_queue_depth = 10,
        .dc_levels = {
            .dc_idle_level = 0,
            .dc_cmd_level = 0,
            .dc_dummy_level = 0,
            .dc_data_level = 1,
        },
        .on_color_trans_done = notify_flush_ready,
        .user_ctx = &disp_drv,
        .lcd_cmd_bits = LCD_CMD_BITS,
        .lcd_param_bits = LCD_PARAM_BITS,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_i80(i80_bus, &io_cfg, &io_handle));

    ESP_LOGI(TAG, "Install ST7789 panel driver");
    esp_lcd_panel_handle_t panel = NULL;
    esp_lcd_panel_dev_config_t panel_cfg = {
        .reset_gpio_num = PIN_NUM_RST,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(io_handle, &panel_cfg, &panel));

    esp_lcd_panel_reset(panel);
    esp_lcd_panel_init(panel);
    esp_lcd_panel_invert_color(panel, true);
    /* Portrait orientation (170 wide x 320 tall), USB connector pointing down. */
    esp_lcd_panel_swap_xy(panel, false);
    esp_lcd_panel_mirror(panel, false, false);
    esp_lcd_panel_set_gap(panel, 35, 0);

    /* Gamma tweaks lifted from LilyGo example */
    esp_lcd_panel_io_tx_param(io_handle, 0xF2, (uint8_t[]){0}, 1);
    esp_lcd_panel_io_tx_param(io_handle, 0x26, (uint8_t[]){1}, 1);
    esp_lcd_panel_io_tx_param(io_handle, 0xE0,
        (uint8_t[]){0x0F,0x31,0x2B,0x0C,0x0E,0x08,0x4E,0xF1,0x37,0x07,0x10,0x03,0x0E,0x09,0x00}, 15);
    esp_lcd_panel_io_tx_param(io_handle, 0xE1,
        (uint8_t[]){0x00,0x0E,0x14,0x03,0x11,0x07,0x31,0xC1,0x48,0x08,0x0F,0x0C,0x31,0x36,0x0F}, 15);

    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));

    lv_init();
    lvgl_mux = xSemaphoreCreateMutex();
    assert(lvgl_mux);

    size_t buf_px = DISP_H_RES * LVGL_BUF_LINES;
    lv_color_t *buf1 = heap_caps_malloc(buf_px * sizeof(lv_color_t), MALLOC_CAP_DMA);
    lv_color_t *buf2 = heap_caps_malloc(buf_px * sizeof(lv_color_t), MALLOC_CAP_DMA);
    assert(buf1 && buf2);
    lv_disp_draw_buf_init(&disp_buf, buf1, buf2, buf_px);

    lv_disp_drv_init(&disp_drv);
    disp_drv.hor_res = DISP_H_RES;
    disp_drv.ver_res = DISP_V_RES;
    disp_drv.flush_cb = lvgl_flush_cb;
    disp_drv.draw_buf = &disp_buf;
    disp_drv.user_data = panel;
    lv_disp_drv_register(&disp_drv);

    const esp_timer_create_args_t tick_args = {
        .callback = &increase_lvgl_tick,
        .name = "lvgl_tick",
    };
    esp_timer_handle_t tick_timer = NULL;
    ESP_ERROR_CHECK(esp_timer_create(&tick_args, &tick_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(tick_timer, LVGL_TICK_PERIOD_MS * 1000));

    xTaskCreatePinnedToCore(lvgl_task, "lvgl", 6 * 1024, NULL, 4, NULL, 1);
}

bool bsp_display_lock(uint32_t timeout_ms)
{
    const TickType_t ticks = (timeout_ms == 0) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    return xSemaphoreTake(lvgl_mux, ticks) == pdTRUE;
}

void bsp_display_unlock(void)
{
    xSemaphoreGive(lvgl_mux);
}
