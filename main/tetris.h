#ifndef TETRIS_H
#define TETRIS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TETRIS_COLS 10
#define TETRIS_ROWS 20

typedef enum {
    PIECE_EMPTY = 0,
    PIECE_I,
    PIECE_O,
    PIECE_T,
    PIECE_S,
    PIECE_Z,
    PIECE_J,
    PIECE_L,
    PIECE_COUNT
} tetris_piece_t;

typedef enum {
    TETRIS_INPUT_LEFT,
    TETRIS_INPUT_RIGHT,
    TETRIS_INPUT_ROTATE_CW,
    TETRIS_INPUT_ROTATE_CCW,
    TETRIS_INPUT_SOFT_DROP,
    TETRIS_INPUT_HARD_DROP,
    TETRIS_INPUT_HOLD,
} tetris_input_t;

typedef enum {
    TETRIS_STATE_PLAYING,
    TETRIS_STATE_GAME_OVER,
} tetris_state_t;

typedef struct {
    uint8_t cells[TETRIS_ROWS][TETRIS_COLS]; /* 0 = empty, else piece id */
    tetris_piece_t current;
    tetris_piece_t next;
    tetris_piece_t hold;
    bool hold_used;
    int8_t cur_x;
    int8_t cur_y;
    uint8_t cur_rot;        /* 0..3 */
    uint32_t score;
    uint32_t lines;
    uint16_t level;
    uint32_t last_tick_ms;
    tetris_state_t state;
} tetris_game_t;

void tetris_init(tetris_game_t *g, uint32_t seed);

/* Advance the game using current monotonic time in ms.
 * Applies gravity when due. */
void tetris_tick(tetris_game_t *g, uint32_t now_ms);

/* Apply a single input event. Returns true if state changed. */
bool tetris_input(tetris_game_t *g, tetris_input_t in, uint32_t now_ms);

/* Gravity interval (ms) for the current level. */
uint32_t tetris_gravity_ms(const tetris_game_t *g);

/* True if cell (x,y) inside the 4x4 bounding box of piece p in rotation rot is filled. */
bool tetris_piece_cell(tetris_piece_t p, uint8_t rot, int x, int y);

/* Ghost piece Y position (where the current piece would land). */
int tetris_ghost_y(const tetris_game_t *g);

#ifdef __cplusplus
}
#endif

#endif /* TETRIS_H */
