/* The message window's letters. See tools/make_message_font.py. */
#ifndef CT_MESSAGE_FONT_H
#define CT_MESSAGE_FONT_H
#include <stdint.h>
#include "ui_font.h"

enum {
    CT_MESSAGE_FONT_HEIGHT = 10,
    CT_MESSAGE_SHADOW_HEIGHT = CT_MESSAGE_FONT_HEIGHT + 1,
    CT_MESSAGE_CAP_ROWS = 8,
};

/* A letter's ink width (the advance adds one column of spacing) and its rows, bit 0 the
 * leftmost pixel: the capitals' and two descender rows. The rows of the
 * drop shadow never share a pixel with the ink.
 */
typedef struct CtMessageGlyph {
    uint8_t width;
    uint8_t rows[CT_MESSAGE_FONT_HEIGHT];
    uint8_t shadow[CT_MESSAGE_SHADOW_HEIGHT];
} CtMessageGlyph;

extern const CtMessageGlyph ct_message_font[CT_UI_FONT_COUNT];
#endif
