#include "tetris.h"
#include <string.h>

/* Each piece is encoded as four 4x4 rotation bitmaps.
 * Bit (y * 4 + x) is set when that cell is filled.
 * Pieces fit inside the 4x4 box with their natural SRS bounding. */
/* SRS-style 4x4 rotation bitmaps. Bit (y*4 + x) = filled.
 * Order: spawn, CW, 180, CCW. */
static const uint16_t PIECE_SHAPES[PIECE_COUNT][4] = {
    /* PIECE_EMPTY */ {0, 0, 0, 0},
    /* PIECE_I */ {0x00F0, 0x4444, 0x0F00, 0x2222},
    /* PIECE_O */ {0x0066, 0x0066, 0x0066, 0x0066},
    /* PIECE_T */ {0x0072, 0x0262, 0x0270, 0x0232},
    /* PIECE_S */ {0x0036, 0x0462, 0x0360, 0x0231},
    /* PIECE_Z */ {0x0063, 0x0264, 0x0630, 0x0132},
    /* PIECE_J */ {0x0071, 0x0226, 0x0470, 0x0322},
    /* PIECE_L */ {0x0074, 0x0622, 0x0170, 0x0223},
};

static inline bool shape_cell(uint16_t shape, int x, int y)
{
    if (x < 0 || x >= 4 || y < 0 || y >= 4) return false;
    return (shape >> (y * 4 + x)) & 1;
}

static uint16_t shape_of(tetris_piece_t p, uint8_t rot)
{
    return PIECE_SHAPES[p][rot & 3];
}

/* xorshift32 — small deterministic RNG, seeded once per run. */
static uint32_t rng_state;
static uint32_t rng_next(void)
{
    uint32_t x = rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng_state = x;
    return x;
}

static tetris_piece_t random_piece(void)
{
    return (tetris_piece_t)(PIECE_I + (rng_next() % 7));
}

static bool collides(const tetris_game_t *g, tetris_piece_t p, int x, int y, uint8_t rot)
{
    uint16_t s = shape_of(p, rot);
    for (int cy = 0; cy < 4; cy++) {
        for (int cx = 0; cx < 4; cx++) {
            if (!shape_cell(s, cx, cy)) continue;
            int bx = x + cx;
            int by = y + cy;
            if (bx < 0 || bx >= TETRIS_COLS) return true;
            if (by >= TETRIS_ROWS) return true;
            if (by < 0) continue; /* allow spawning partially above */
            if (g->cells[by][bx]) return true;
        }
    }
    return false;
}

static void lock_piece(tetris_game_t *g)
{
    uint16_t s = shape_of(g->current, g->cur_rot);
    for (int cy = 0; cy < 4; cy++) {
        for (int cx = 0; cx < 4; cx++) {
            if (!shape_cell(s, cx, cy)) continue;
            int bx = g->cur_x + cx;
            int by = g->cur_y + cy;
            if (by >= 0 && by < TETRIS_ROWS && bx >= 0 && bx < TETRIS_COLS) {
                g->cells[by][bx] = (uint8_t)g->current;
            }
        }
    }
}

static uint8_t clear_lines(tetris_game_t *g)
{
    uint8_t cleared = 0;
    for (int y = TETRIS_ROWS - 1; y >= 0; ) {
        bool full = true;
        for (int x = 0; x < TETRIS_COLS; x++) {
            if (g->cells[y][x] == 0) { full = false; break; }
        }
        if (full) {
            for (int yy = y; yy > 0; yy--) {
                memcpy(g->cells[yy], g->cells[yy - 1], TETRIS_COLS);
            }
            memset(g->cells[0], 0, TETRIS_COLS);
            cleared++;
        } else {
            y--;
        }
    }
    return cleared;
}

static void apply_score(tetris_game_t *g, uint8_t cleared)
{
    static const uint16_t base[5] = {0, 40, 100, 300, 1200};
    if (cleared > 4) cleared = 4;
    g->score += (uint32_t)base[cleared] * (g->level + 1);
    g->lines += cleared;
    g->level = (uint16_t)(g->lines / 10);
}

static void spawn_next(tetris_game_t *g)
{
    g->current = g->next;
    g->next = random_piece();
    g->cur_x = 3;
    g->cur_y = (g->current == PIECE_I) ? -1 : 0;
    g->cur_rot = 0;
    g->hold_used = false;
    if (collides(g, g->current, g->cur_x, g->cur_y, g->cur_rot)) {
        g->state = TETRIS_STATE_GAME_OVER;
    }
}

void tetris_init(tetris_game_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    rng_state = seed ? seed : 0xDEADBEEFu;
    g->hold = PIECE_EMPTY;
    g->next = random_piece();
    spawn_next(g);
    g->state = TETRIS_STATE_PLAYING;
    g->last_tick_ms = 0;
}

uint32_t tetris_gravity_ms(const tetris_game_t *g)
{
    /* Classic NES-ish curve: faster as level grows. */
    static const uint16_t table[] = {
        800, 720, 630, 550, 470, 380, 300, 220, 130, 100,
        80,  80,  80,  70,  70,  70,  50,  50,  50,  30,
    };
    uint16_t lvl = g->level;
    if (lvl >= (sizeof(table) / sizeof(table[0]))) lvl = (sizeof(table) / sizeof(table[0])) - 1;
    return table[lvl];
}

static void apply_gravity_step(tetris_game_t *g)
{
    if (!collides(g, g->current, g->cur_x, g->cur_y + 1, g->cur_rot)) {
        g->cur_y++;
    } else {
        lock_piece(g);
        uint8_t c = clear_lines(g);
        apply_score(g, c);
        spawn_next(g);
    }
}

void tetris_tick(tetris_game_t *g, uint32_t now_ms)
{
    if (g->state != TETRIS_STATE_PLAYING) return;
    if (g->last_tick_ms == 0) g->last_tick_ms = now_ms;
    uint32_t interval = tetris_gravity_ms(g);
    while ((uint32_t)(now_ms - g->last_tick_ms) >= interval) {
        g->last_tick_ms += interval;
        apply_gravity_step(g);
        if (g->state != TETRIS_STATE_PLAYING) return;
    }
}

bool tetris_input(tetris_game_t *g, tetris_input_t in, uint32_t now_ms)
{
    if (g->state != TETRIS_STATE_PLAYING) {
        if (in == TETRIS_INPUT_HARD_DROP) {
            tetris_init(g, now_ms ? now_ms : 1);
            return true;
        }
        return false;
    }

    switch (in) {
    case TETRIS_INPUT_LEFT:
        if (!collides(g, g->current, g->cur_x - 1, g->cur_y, g->cur_rot)) {
            g->cur_x--;
            return true;
        }
        return false;
    case TETRIS_INPUT_RIGHT:
        if (!collides(g, g->current, g->cur_x + 1, g->cur_y, g->cur_rot)) {
            g->cur_x++;
            return true;
        }
        return false;
    case TETRIS_INPUT_ROTATE_CW: {
        uint8_t r = (g->cur_rot + 1) & 3;
        /* simple wall-kick attempts */
        const int8_t kicks[5][2] = {{0,0},{-1,0},{1,0},{0,-1},{-2,0}};
        for (int i = 0; i < 5; i++) {
            int nx = g->cur_x + kicks[i][0];
            int ny = g->cur_y + kicks[i][1];
            if (!collides(g, g->current, nx, ny, r)) {
                g->cur_x = nx; g->cur_y = ny; g->cur_rot = r;
                return true;
            }
        }
        return false;
    }
    case TETRIS_INPUT_ROTATE_CCW: {
        uint8_t r = (g->cur_rot + 3) & 3;
        const int8_t kicks[5][2] = {{0,0},{1,0},{-1,0},{0,-1},{2,0}};
        for (int i = 0; i < 5; i++) {
            int nx = g->cur_x + kicks[i][0];
            int ny = g->cur_y + kicks[i][1];
            if (!collides(g, g->current, nx, ny, r)) {
                g->cur_x = nx; g->cur_y = ny; g->cur_rot = r;
                return true;
            }
        }
        return false;
    }
    case TETRIS_INPUT_SOFT_DROP:
        if (!collides(g, g->current, g->cur_x, g->cur_y + 1, g->cur_rot)) {
            g->cur_y++;
            g->score += 1;
            g->last_tick_ms = now_ms;
            return true;
        }
        return false;
    case TETRIS_INPUT_HARD_DROP: {
        uint8_t drop = 0;
        while (!collides(g, g->current, g->cur_x, g->cur_y + 1, g->cur_rot)) {
            g->cur_y++;
            drop++;
        }
        g->score += (uint32_t)drop * 2;
        lock_piece(g);
        uint8_t c = clear_lines(g);
        apply_score(g, c);
        spawn_next(g);
        g->last_tick_ms = now_ms;
        return true;
    }
    case TETRIS_INPUT_HOLD: {
        if (g->hold_used) return false;
        tetris_piece_t held = g->hold;
        g->hold = g->current;
        if (held == PIECE_EMPTY) {
            g->current = g->next;
            g->next = random_piece();
        } else {
            g->current = held;
        }
        g->cur_x = 3;
        g->cur_y = (g->current == PIECE_I) ? -1 : 0;
        g->cur_rot = 0;
        g->hold_used = true;
        if (collides(g, g->current, g->cur_x, g->cur_y, g->cur_rot)) {
            g->state = TETRIS_STATE_GAME_OVER;
        }
        return true;
    }
    }
    return false;
}

bool tetris_piece_cell(tetris_piece_t p, uint8_t rot, int x, int y)
{
    return shape_cell(shape_of(p, rot), x, y);
}

int tetris_ghost_y(const tetris_game_t *g)
{
    int y = g->cur_y;
    while (!collides(g, g->current, g->cur_x, y + 1, g->cur_rot)) {
        y++;
    }
    return y;
}
