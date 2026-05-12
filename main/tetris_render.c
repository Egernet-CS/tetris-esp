#include "tetris_render.h"
#include "lvgl.h"
#include "esp_heap_caps.h"
#include <stdio.h>
#include <string.h>

/*
 * Portrait layout, 170 wide × 320 tall:
 *
 *   x: 0   5         125 130    170
 *   y: 0  +--+--------+---+------+
 *      5  |  | BOARD  |   |NEXT  |
 *         |  | 120x240|   |[==]  |
 *         |  |        |   |      |
 *         |  |        |   |HOLD  |
 *         |  |        |   |[==]  |
 *     245 +--+--------+---+------+
 *         | SCORE | LEVEL | LINES |
 *     320 +-------+-------+-------+
 */

#define BLOCK_PX        12
#define BOARD_W_PX      (TETRIS_COLS * BLOCK_PX)   /* 120 */
#define BOARD_H_PX      (TETRIS_ROWS * BLOCK_PX)   /* 240 */
#define BOARD_X         5
#define BOARD_Y         5

#define PREVIEW_BLOCK   7
#define PREVIEW_W_PX    (4 * PREVIEW_BLOCK)        /* 28 */
#define PREVIEW_H_PX    (4 * PREVIEW_BLOCK)        /* 28 */

#define SIDEBAR_X       130
#define BOTTOM_Y        250

static lv_obj_t *board_canvas;
static lv_obj_t *next_canvas;
static lv_obj_t *hold_canvas;
static lv_obj_t *score_label;
static lv_obj_t *level_label;
static lv_obj_t *lines_label;
static lv_obj_t *gameover_label;

static lv_color_t *board_buf;
static lv_color_t *next_buf;
static lv_color_t *hold_buf;

static lv_color_t piece_colors[PIECE_COUNT];
static lv_color_t color_bg;
static lv_color_t color_grid;
static lv_color_t color_ghost;

static void *alloc_canvas_buf(size_t px)
{
    size_t bytes = px * sizeof(lv_color_t);
    void *p = heap_caps_malloc(bytes, MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    if (!p) p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
    return p;
}

static void fill_rect(lv_obj_t *canvas, int x, int y, int w, int h, lv_color_t c)
{
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = c;
    dsc.bg_opa = LV_OPA_COVER;
    dsc.border_width = 0;
    lv_canvas_draw_rect(canvas, x, y, w, h, &dsc);
}

static void draw_block(lv_obj_t *canvas, int px, int py, int size, lv_color_t fill)
{
    fill_rect(canvas, px, py, size, size, fill);
    lv_color_t outline = lv_color_darken(fill, LV_OPA_40);
    fill_rect(canvas, px, py, size, 1, outline);
    fill_rect(canvas, px, py + size - 1, size, 1, outline);
    fill_rect(canvas, px, py, 1, size, outline);
    fill_rect(canvas, px + size - 1, py, 1, size, outline);
}

static void clear_canvas(lv_obj_t *canvas, lv_color_t c)
{
    lv_canvas_fill_bg(canvas, c, LV_OPA_COVER);
}

static void draw_preview(lv_obj_t *canvas, tetris_piece_t p)
{
    clear_canvas(canvas, color_bg);
    if (p == PIECE_EMPTY) return;
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            if (tetris_piece_cell(p, 0, x, y)) {
                draw_block(canvas, x * PREVIEW_BLOCK, y * PREVIEW_BLOCK,
                           PREVIEW_BLOCK, piece_colors[p]);
            }
        }
    }
}

void tetris_render_init(void)
{
    board_buf = alloc_canvas_buf(BOARD_W_PX * BOARD_H_PX);
    next_buf  = alloc_canvas_buf(PREVIEW_W_PX * PREVIEW_H_PX);
    hold_buf  = alloc_canvas_buf(PREVIEW_W_PX * PREVIEW_H_PX);
    LV_ASSERT(board_buf && next_buf && hold_buf);

    color_bg    = lv_color_hex(0x101820);
    color_grid  = lv_color_hex(0x1f2a36);
    color_ghost = lv_color_hex(0x40506a);

    piece_colors[PIECE_EMPTY] = color_bg;
    piece_colors[PIECE_I] = lv_color_hex(0x00e5e5);
    piece_colors[PIECE_O] = lv_color_hex(0xe5e500);
    piece_colors[PIECE_T] = lv_color_hex(0xa000c8);
    piece_colors[PIECE_S] = lv_color_hex(0x00c000);
    piece_colors[PIECE_Z] = lv_color_hex(0xe00000);
    piece_colors[PIECE_J] = lv_color_hex(0x2030d0);
    piece_colors[PIECE_L] = lv_color_hex(0xff8000);

    lv_obj_t *scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    /* Board */
    board_canvas = lv_canvas_create(scr);
    lv_canvas_set_buffer(board_canvas, board_buf, BOARD_W_PX, BOARD_H_PX, LV_IMG_CF_TRUE_COLOR);
    lv_obj_set_pos(board_canvas, BOARD_X, BOARD_Y);

    /* NEXT */
    lv_obj_t *next_lbl = lv_label_create(scr);
    lv_obj_set_style_text_color(next_lbl, lv_color_white(), 0);
    lv_obj_set_style_text_font(next_lbl, &lv_font_montserrat_14, 0);
    lv_label_set_text(next_lbl, "NEXT");
    lv_obj_set_pos(next_lbl, SIDEBAR_X, 6);

    next_canvas = lv_canvas_create(scr);
    lv_canvas_set_buffer(next_canvas, next_buf, PREVIEW_W_PX, PREVIEW_H_PX, LV_IMG_CF_TRUE_COLOR);
    lv_obj_set_pos(next_canvas, SIDEBAR_X, 22);

    /* HOLD */
    lv_obj_t *hold_lbl = lv_label_create(scr);
    lv_obj_set_style_text_color(hold_lbl, lv_color_white(), 0);
    lv_obj_set_style_text_font(hold_lbl, &lv_font_montserrat_14, 0);
    lv_label_set_text(hold_lbl, "HOLD");
    lv_obj_set_pos(hold_lbl, SIDEBAR_X, 70);

    hold_canvas = lv_canvas_create(scr);
    lv_canvas_set_buffer(hold_canvas, hold_buf, PREVIEW_W_PX, PREVIEW_H_PX, LV_IMG_CF_TRUE_COLOR);
    lv_obj_set_pos(hold_canvas, SIDEBAR_X, 86);

    /* Bottom stats — three columns spanning 170 wide */
    score_label = lv_label_create(scr);
    lv_obj_set_style_text_color(score_label, lv_color_white(), 0);
    lv_obj_set_style_text_font(score_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_align(score_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(score_label, "SCORE\n0");
    lv_obj_set_width(score_label, 56);
    lv_obj_set_pos(score_label, 2, BOTTOM_Y);

    level_label = lv_label_create(scr);
    lv_obj_set_style_text_color(level_label, lv_color_white(), 0);
    lv_obj_set_style_text_font(level_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_align(level_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(level_label, "LEVEL\n0");
    lv_obj_set_width(level_label, 56);
    lv_obj_set_pos(level_label, 58, BOTTOM_Y);

    lines_label = lv_label_create(scr);
    lv_obj_set_style_text_color(lines_label, lv_color_white(), 0);
    lv_obj_set_style_text_font(lines_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_align(lines_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(lines_label, "LINES\n0");
    lv_obj_set_width(lines_label, 56);
    lv_obj_set_pos(lines_label, 114, BOTTOM_Y);

    /* Game over overlay */
    gameover_label = lv_label_create(scr);
    lv_obj_set_style_text_color(gameover_label, lv_color_hex(0xff5050), 0);
    lv_obj_set_style_text_font(gameover_label, &lv_font_montserrat_20, 0);
    lv_label_set_text(gameover_label, "GAME\nOVER");
    lv_obj_set_style_text_align(gameover_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(gameover_label, 20, 100);
    lv_obj_add_flag(gameover_label, LV_OBJ_FLAG_HIDDEN);

    clear_canvas(board_canvas, color_bg);
    clear_canvas(next_canvas, color_bg);
    clear_canvas(hold_canvas, color_bg);
}

static void render_board(const tetris_game_t *g)
{
    clear_canvas(board_canvas, color_bg);

    for (int y = 0; y < TETRIS_ROWS; y++) {
        for (int x = 0; x < TETRIS_COLS; x++) {
            uint8_t v = g->cells[y][x];
            if (v) {
                draw_block(board_canvas, x * BLOCK_PX, y * BLOCK_PX,
                           BLOCK_PX, piece_colors[v]);
            }
        }
    }

    if (g->state == TETRIS_STATE_PLAYING) {
        int gy = tetris_ghost_y(g);
        if (gy != g->cur_y) {
            for (int cy = 0; cy < 4; cy++) {
                for (int cx = 0; cx < 4; cx++) {
                    if (!tetris_piece_cell(g->current, g->cur_rot, cx, cy)) continue;
                    int bx = g->cur_x + cx;
                    int by = gy + cy;
                    if (by < 0 || by >= TETRIS_ROWS) continue;
                    if (bx < 0 || bx >= TETRIS_COLS) continue;
                    draw_block(board_canvas, bx * BLOCK_PX, by * BLOCK_PX,
                               BLOCK_PX, color_ghost);
                }
            }
        }
    }

    for (int cy = 0; cy < 4; cy++) {
        for (int cx = 0; cx < 4; cx++) {
            if (!tetris_piece_cell(g->current, g->cur_rot, cx, cy)) continue;
            int bx = g->cur_x + cx;
            int by = g->cur_y + cy;
            if (by < 0 || by >= TETRIS_ROWS) continue;
            if (bx < 0 || bx >= TETRIS_COLS) continue;
            draw_block(board_canvas, bx * BLOCK_PX, by * BLOCK_PX,
                       BLOCK_PX, piece_colors[g->current]);
        }
    }
}

void tetris_render_update(const tetris_game_t *g)
{
    render_board(g);
    draw_preview(next_canvas, g->next);
    draw_preview(hold_canvas, g->hold);

    char buf[32];
    snprintf(buf, sizeof(buf), "SCORE\n%lu", (unsigned long)g->score);
    lv_label_set_text(score_label, buf);
    snprintf(buf, sizeof(buf), "LEVEL\n%u", g->level);
    lv_label_set_text(level_label, buf);
    snprintf(buf, sizeof(buf), "LINES\n%lu", (unsigned long)g->lines);
    lv_label_set_text(lines_label, buf);

    if (g->state == TETRIS_STATE_GAME_OVER) {
        lv_obj_clear_flag(gameover_label, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(gameover_label, LV_OBJ_FLAG_HIDDEN);
    }
}
