#ifndef CTA_ENDING_TEXT_H
#define CTA_ENDING_TEXT_H
#include <stdint.h>
/* The endings' staff text in the port's menu font (DIV-009): a face and a shadow, one blank
   column between letters and five between words. */

enum {
    ENDING_ROLL_ROWS = 32,        /* the rolling list's map rows */
    ENDING_ROLL_FIRST_COLUMN = 8, /* the source writes its text from this column */
    ENDING_ROLL_COLUMNS = 18,     /* room for a line set from column 14 */
    ENDING_ROLL_TILES = ENDING_ROLL_ROWS * ENDING_ROLL_COLUMNS,
    ENDING_TEXT_FACE = 1,
    ENDING_TEXT_SHADOW = 3,
    ENDING_TEXT_TILE_WORDS = 8,
    ENDING_PAGE_TILES = 32 /* A to Z, one tile each, in two rows of 16 */
};

/* Set one row of the rolling list from the source's 32 map cells ($7E:1414) as
   ENDING_ROLL_COLUMNS 4bpp tiles. */
void ending_text_roll_line(uint32_t tiles[ENDING_ROLL_COLUMNS * ENDING_TEXT_TILE_WORDS],
                           const uint8_t cells[32]);
/* Fill the rolling list's 32x32 text map: every row shows its own tiles of the character block,
   and the cells beside them show tile ENDING_ROLL_TILES, which must be blank. */
void ending_text_roll_map(volatile uint16_t map[32 * 32]);
/* Draw the staff pages' letters as 4bpp tiles, the second 16 for the next row of a
   two-dimensional sprite tile map. */
void ending_text_page_tiles(uint32_t tiles[ENDING_PAGE_TILES * ENDING_TEXT_TILE_WORDS]);

/* Where a staff page's letters go: the pen the source starts from, the SNES pixel shown at the
   picture's corner, the picture's height, and the attribute words every letter gets. */
typedef struct EndingPageStyle {
    int x, y, crop_x, crop_y, height;
    uint16_t shape, tile;
} EndingPageStyle;

/* Place the page at `text` ($7E:64CA's codes: / ends a line, @ the page, 00 moves the pen) as
   8x8 GBA sprites. Returns the sprites used, at most `room`. */
unsigned ending_text_page(uint16_t (*sprites)[4], unsigned room, const uint8_t *text,
                          const EndingPageStyle *style);
#endif
