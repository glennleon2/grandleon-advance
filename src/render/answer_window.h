/* The small answers window's tiles. See tools/make_answer_window.py. */
#ifndef CT_ANSWER_WINDOW_H
#define CT_ANSWER_WINDOW_H
#include <stdint.h>
#include "window_shades.h"

enum {
    CT_ANSWER_WINDOW_MIN_ROWS = 4,
    CT_ANSWER_WINDOW_MAX_ROWS = 6,
    CT_ANSWER_WINDOW_HEIGHTS = CT_ANSWER_WINDOW_MAX_ROWS - CT_ANSWER_WINDOW_MIN_ROWS + 1,
    /* The background repeats every four tiles across. */
    CT_ANSWER_WINDOW_REPEAT = 4,
    /* A row's tiles: the left edge, the repeat, and the right edge after each of its tiles. */
    CT_ANSWER_WINDOW_COLUMNS = 1 + 2 * CT_ANSWER_WINDOW_REPEAT,
    CT_ANSWER_WINDOW_TILE_WORDS = 8,
};

extern const uint32_t ct_answer_window_tiles[][CT_ANSWER_WINDOW_TILE_WORDS];
/* A tile number by window colour, height above the smallest, row and column. */
extern const uint16_t ct_answer_window_map[8][CT_ANSWER_WINDOW_HEIGHTS][CT_ANSWER_WINDOW_MAX_ROWS]
                                          [CT_ANSWER_WINDOW_COLUMNS];
/* The shades of a window by its colour and height. The middle height is the message box. */
extern const CtWindowShades ct_window_shades[8][CT_ANSWER_WINDOW_HEIGHTS];
#endif
