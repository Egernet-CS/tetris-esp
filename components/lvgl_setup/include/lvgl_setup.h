#ifndef LVGL_SETUP_H
#define LVGL_SETUP_H

#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DISP_H_RES 170
#define DISP_V_RES 320

void lvgl_setup(void);
bool bsp_display_lock(uint32_t timeout_ms);
void bsp_display_unlock(void);

#ifdef __cplusplus
}
#endif

#endif /* LVGL_SETUP_H */
