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
    ENDING_TEXT_TILE_WORDS = 8
};

/* Set one row of the rolling list from the source's 32 map cells ($7E:1414) as
   ENDING_ROLL_COLUMNS 4bpp tiles. */
void ending_text_roll_line(uint32_t tiles[ENDING_ROLL_COLUMNS * ENDING_TEXT_TILE_WORDS],
                           const uint8_t cells[32]);
/* Fill the rolling list's 32x32 text map: every row shows its own tiles of the character block,
   and the cells beside them show tile ENDING_ROLL_TILES, which must be blank. */
void ending_text_roll_map(volatile uint16_t map[32 * 32]);
#endif
