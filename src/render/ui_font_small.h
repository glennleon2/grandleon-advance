/* Proportional window font. See tools/make_small_font.py. */
#ifndef CT_UI_FONT_SMALL_H
#define CT_UI_FONT_SMALL_H
#include <stdint.h>
#include "ui_font.h"
#define CT_SMALL_FONT_FIRST  32
#define CT_SMALL_FONT_COUNT  CT_UI_FONT_COUNT
#define CT_SMALL_FONT_HEIGHT 7
#define CT_SMALL_SHADOW_HEIGHT (CT_SMALL_FONT_HEIGHT + 1)

/* ASCII32..127: ink width (the advance adds one column of spacing), seven
 * rows, bit0 = leftmost pixel, where row 6 is the descender row, and the rows
 * of the drop shadow, which never share a pixel with the ink.
 */
typedef struct CtSmallGlyph {
    uint8_t width;
    uint8_t rows[CT_SMALL_FONT_HEIGHT];
    uint8_t shadow[CT_SMALL_SHADOW_HEIGHT];
} CtSmallGlyph;

extern const CtSmallGlyph ct_ui_font_small[CT_SMALL_FONT_COUNT];
#endif
