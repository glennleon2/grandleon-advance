#ifndef CTA_PALETTE_ROWS_H
#define CTA_PALETTE_ROWS_H
#include "opening_assets.h"
#include "platform.h"
#include <string.h>

/* Scene palettes (CtOpeningScene.palette_rows, CtGbaScene.palette_rows) are
   sixteen row numbers into ct_palette_rows, which stores each distinct
   16-colour row once (tools/pack_palette_rows.py). */
enum { PALETTE_ROW_COLOURS = 16, PALETTE_ROW_SHIFT = 4 };

/* Colour `index` (0..255) of a row-numbered palette. */
static inline uint16_t palette_row_colour(const uint16_t *rows, unsigned index)
{
    return ct_palette_rows[rows[index >> PALETTE_ROW_SHIFT]][index & (PALETTE_ROW_COLOURS - 1)];
}

/* Copy colours first..first+count-1 of a row-numbered palette to `out`.
   A row is 32 bytes, the size of a tile, so whole rows go through the tile
   copier: consecutive row numbers become one DMA. Part rows are copied one
   segment at a time. */
static inline void palette_rows_copy(uint16_t *out, const uint16_t *rows, unsigned first,
                                     unsigned count)
{
    if (!(first % PALETTE_ROW_COLOURS) && !(count % PALETTE_ROW_COLOURS) && !((uintptr_t)out & 3)) {
        platform_copy_tiles(rows + (first >> PALETTE_ROW_SHIFT), (const uint32_t *)ct_palette_rows,
                            out, count >> PALETTE_ROW_SHIFT);
        return;
    }
    while (count) {
        unsigned column = first & (PALETTE_ROW_COLOURS - 1);
        unsigned run = PALETTE_ROW_COLOURS - column;
        if (run > count) {
            run = count;
        }
        memcpy(out, ct_palette_rows[rows[first >> PALETTE_ROW_SHIFT]] + column, run * sizeof(*out));
        out += run;
        first += run;
        count -= run;
    }
}
#endif
