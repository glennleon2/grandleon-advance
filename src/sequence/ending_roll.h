#ifndef CTA_ENDING_ROLL_H
#define CTA_ENDING_ROLL_H
/* The endings' rolling staff list on a GBA text layer. */
#include <stdint.h>
#include "ending_canvas.h"

enum {
    ENDING_ROLL_TILES_AT = 0x06004000, /* character block 1: ENDING_ROLL_TILES and a blank */
    ENDING_ROLL_SCREEN = 29,
    ENDING_ROLL_CONTROL = ENDING_ROLL_SCREEN << 8 | 1 << 2
};

typedef struct EndingRoll {
    uint32_t fade[VIDEO_RASTER_LINES]; /* BLDY for each line */
    uint32_t row;                      /* the map row last set, as $48 names it */
} EndingRoll;

/* Fill the layer's map; its tiles must be blank. */
void ending_roll_map(void);
/* The darkness of every line, from the original's COLDATA tables. */
void ending_roll_fades(EndingRoll *roll, const uint8_t *low);
/* Set the line the logic has just taken from the list. `tiles` is room for one row. */
void ending_roll_upload(EndingRoll *roll, uint32_t *tiles, const uint8_t *low);
/* The layer's scroll register pair for a picture whose first SNES line is `crop_top`. */
uint32_t ending_roll_scroll(const uint8_t *low, unsigned crop_top);
/* Point the HBlank rows at the lines' darkness. */
void ending_roll_lines(const EndingRoll *roll);
#endif
