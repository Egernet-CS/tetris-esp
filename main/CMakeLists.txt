idf_component_register(SRCS "main.c"
                            "tetris.c"
                            "tetris_render.c"
                            "input.c"
                       INCLUDE_DIRS "."
                       REQUIRES lvgl_setup lvgl driver esp_timer nvs_flash)
