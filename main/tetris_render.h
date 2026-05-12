#ifndef TETRIS_RENDER_H
#define TETRIS_RENDER_H

#include "tetris.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Build LVGL widgets on the active screen. Must be called with display lock held. */
void tetris_render_init(void);

/* Redraw board + UI from current game state. Must be called with display lock held. */
void tetris_render_update(const tetris_game_t *g);

#ifdef __cplusplus
}
#endif

#endif /* TETRIS_RENDER_H */
