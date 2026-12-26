/* Staff text of the native endings, set in the menu font instead of the original letters. */
#include "ending_text.h"
#include "field_caption.h"
#include <string.h>

enum {
    TILE_SIZE = 8,
    PIXEL_BITS = 4,
    WORD_GAP = 5,
    LETTER_GAP = 1,
    LETTER_COLUMNS = 6, /* ink, and the shadow one column right of it */
    PERIOD = 27,        /* cells 1..26 are A..Z; 27 is a period and a space in one cell */
    ROLL_PIXELS = ENDING_ROLL_COLUMNS * TILE_SIZE
};

/* A letter's row as one bit per pixel nibble. */
static uint32_t ink_row(const FieldCaptionLetter *letter, int row)
{
    if (row < 0 || row >= FIELD_CAPTION_LETTER_ROWS) {
        return 0;
    }
    return letter->rows[row] & 0x11111111u;
}

static void set_letter(uint32_t *tiles, unsigned x, const FieldCaptionLetter *letter)
{
    for (int row = 0; row < TILE_SIZE; row++) {
        uint32_t face = ink_row(letter, row);
        uint32_t shadow = ink_row(letter, row - 1) << PIXEL_BITS & ~face;
        uint32_t pixels = face * ENDING_TEXT_FACE | shadow * ENDING_TEXT_SHADOW;
        unsigned shift = x % TILE_SIZE * PIXEL_BITS;
        uint32_t *tile = tiles + x / TILE_SIZE * ENDING_TEXT_TILE_WORDS + row;
        tile[0] |= pixels << shift;
        if (shift) {
            tile[ENDING_TEXT_TILE_WORDS] |= pixels >> (32 - shift);
        }
    }
}

void ending_text_roll_line(uint32_t tiles[ENDING_ROLL_COLUMNS * ENDING_TEXT_TILE_WORDS],
                           const uint8_t cells[32])
{
    unsigned x = 0, blanks = 0;
    int started = 0;
    memset(tiles, 0, ENDING_ROLL_COLUMNS * ENDING_TEXT_TILE_WORDS * sizeof(*tiles));
    for (unsigned column = 0; column < 32; column++) {
        unsigned cell = cells[column];
        if (!cell || cell > PERIOD) {
            blanks = 1;
            continue;
        }
        if (!started) {
            x = (column - ENDING_ROLL_FIRST_COLUMN) * TILE_SIZE;
            started = 1;
        } else if (blanks) {
            x += WORD_GAP - LETTER_GAP;
        }
        if (x + LETTER_COLUMNS > ROLL_PIXELS - TILE_SIZE) {
            return;
        }
        const FieldCaptionLetter *letter = &field_caption_letters[cell - 1];
        set_letter(tiles, x, letter);
        x += letter->advance;
        blanks = cell == PERIOD;
    }
}

void ending_text_roll_map(volatile uint16_t map[32 * 32])
{
    for (unsigned row = 0; row < ENDING_ROLL_ROWS; row++) {
        for (unsigned column = 0; column < 32; column++) {
            unsigned shown = column - ENDING_ROLL_FIRST_COLUMN;
            map[row * 32 + column] =
                (uint16_t)(shown < ENDING_ROLL_COLUMNS ? row * ENDING_ROLL_COLUMNS + shown
                                                       : (unsigned)ENDING_ROLL_TILES);
        }
    }
}
