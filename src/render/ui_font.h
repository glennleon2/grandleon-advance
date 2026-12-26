/* Compact UI font. See third_party/adafruit-gfx/README.md for provenance. */
#ifndef CT_UI_FONT_H
#define CT_UI_FONT_H
#include <stdint.h>
#define CT_UI_FONT_FIRST   32
#define CT_UI_FONT_COUNT   97
#define CT_UI_FONT_WIDTH   5
#define CT_UI_FONT_HEIGHT  8
#define CT_UI_FONT_ADVANCE 6
/* ASCII32..127, five left-to-right columns; bit0=top, bit6=baseline row,
 * bit7=descender row (g, j, p, q, y).
 */
extern const uint8_t ct_ui_font[CT_UI_FONT_COUNT][CT_UI_FONT_WIDTH];

enum {
    CT_UI_FONT_ASCII_LAST = 127,
    CT_UI_FONT_E_ACUTE = 0xE9,
    CT_UI_FONT_E_ACUTE_INDEX = 96,
};

/* Map a single-byte text character to the shared font tables. */
static inline unsigned ui_font_index(unsigned character)
{
    if (character == CT_UI_FONT_E_ACUTE) {
        return CT_UI_FONT_E_ACUTE_INDEX;
    }
    if (character < CT_UI_FONT_FIRST || character > CT_UI_FONT_ASCII_LAST) {
        character = '?';
    }
    return character - CT_UI_FONT_FIRST;
}
#endif
