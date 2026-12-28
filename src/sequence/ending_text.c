/* Staff text of the native endings, set in the menu font instead of the original letters. */
#include "ending_text.h"
#include "byte_access.h"
#include "field_caption.h"
#include <string.h>

enum {
    TILE_SIZE = 8,
    PIXEL_BITS = 4,
    WORD_GAP = 5,
    LETTER_GAP = 1,
    LETTER_COLUMNS = 6, /* ink, and the shadow one column right of it */
    PERIOD = 27,        /* cells 1..26 are A..Z; 27 is a period and a space in one cell */
    PAGE_LETTERS = 26,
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
        if (field_caption_heading_plural(cells, column)) {
            set_letter(tiles, x, &field_caption_letters['S' - 'A']);
        }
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

void ending_text_page_tiles(uint32_t tiles[ENDING_PAGE_TILES * ENDING_TEXT_TILE_WORDS])
{
    memset(tiles, 0, ENDING_PAGE_TILES * ENDING_TEXT_TILE_WORDS * sizeof(*tiles));
    for (unsigned letter = 0; letter < PAGE_LETTERS; letter++) {
        set_letter(tiles + letter * ENDING_TEXT_TILE_WORDS, 0, &field_caption_letters[letter]);
    }
}

/* The letters one code stands for: `HI` is one drawing in the source, and TAKAHASHI's middle
   is three. */
static const char *page_letters(unsigned code)
{
    static char single[2];
    switch (code) {
    case '`':
        return "HI";
    case ']':
        return "AHAS";
    case '^':
    case '_':
        return "";
    default:
        single[0] = (char)code;
        return single;
    }
}

enum { PAGE_END = '@', LINE_END = '/', PEN_MOVE = 0, LINE_HEIGHT = 16, PAGE_CODES = 256 };

/* field_caption_heading_plural for a page, whose code for HI is one byte. */
static int page_heading_plural(const uint8_t *text, unsigned last)
{
    static const uint8_t word[] = {'G', 'R', 'A', 'P', '`', 'C'};
    unsigned next = text[last + 1];

    return last + 1 >= sizeof(word) &&
           bytes_equal(text + last + 1 - sizeof(word), word, sizeof(word)) &&
           (next == PAGE_END || next == LINE_END || next == PEN_MOVE);
}

/* The top of the page's last line. */
static int page_last_line(const uint8_t *text, int y)
{
    for (unsigned i = 0; i < PAGE_CODES && text[i] != PAGE_END; i++) {
        if (text[i] == PEN_MOVE) {
            y = text[i + 2];
            i += 2;
        } else if (text[i] == LINE_END) {
            y += LINE_HEIGHT;
        }
    }
    return y;
}

unsigned ending_text_page(uint16_t (*sprites)[4], unsigned room, const uint8_t *text,
                          const EndingPageStyle *style)
{
    enum { LETTER_DROP = 4 /* a 7-line letter centred on the source's 16 */ };

    unsigned used = 0;
    int left = style->x, x = left, y = style->y;
    /* A page that ends below the picture moves up into it. */
    int below = page_last_line(text, y) + LETTER_DROP + TILE_SIZE - style->crop_y - style->height;
    int drop = LETTER_DROP - style->crop_y - (below > 0 ? below : 0);
    for (unsigned i = 0; i < PAGE_CODES && text[i] != PAGE_END; i++) {
        if (text[i] == PEN_MOVE) {
            left = x = text[i + 1];
            y = text[i + 2];
            i += 2;
            continue;
        }
        if (text[i] == LINE_END) {
            x = left;
            y += LINE_HEIGHT;
            continue;
        }
        if (text[i] == ' ') {
            x += WORD_GAP - LETTER_GAP;
            continue;
        }
        const char *letters = page_heading_plural(text, i) ? "CS" : page_letters(text[i]);
        for (const char *c = letters; *c; c++) {
            unsigned letter = (unsigned)(*c - 'A');
            if (letter >= PAGE_LETTERS || used == room) {
                return used;
            }
            sprites[used][0] = (uint16_t)(((unsigned)(y + drop) & 0xFF) | style->shape);
            sprites[used][1] = (uint16_t)((unsigned)(x - style->crop_x) & 0x1FF);
            sprites[used][2] = (uint16_t)(style->tile + letter + (letter & 16));
            used++;
            x += (int)field_caption_letters[letter].advance;
        }
    }
    return used;
}
