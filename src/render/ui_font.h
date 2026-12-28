/* The menus' font. See third_party/x11-misc-fixed/README.md for provenance. */
#ifndef CT_UI_FONT_H
#define CT_UI_FONT_H
#include <stdint.h>
#define CT_UI_FONT_FIRST   32
#define CT_UI_FONT_COUNT   97
#define CT_UI_FONT_WIDTH   5
#define CT_UI_FONT_HEIGHT  10
#define CT_UI_FONT_ABOVE   1 /* Rows of a glyph above its text's y. */
#define CT_UI_FONT_BELOW   (CT_UI_FONT_HEIGHT - CT_UI_FONT_ABOVE)
#define CT_UI_FONT_ADVANCE 6
/* ASCII32..127, five left-to-right columns. Bit 0 is the row above the capitals,
 * which only the acute accent and the grave use; bits 1-7 are the capitals, bits
 * 8-9 the descenders.
 */
extern const uint16_t ct_ui_font[CT_UI_FONT_COUNT][CT_UI_FONT_WIDTH];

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
