/* The staff list that rolls up the picture ($7E:9E7B, $9EFC): one row of tiles a line of text on
   one text layer, darkened towards the picture's edges. */
#pragma GCC optimize("O2")
#include "ending_roll.h"
#include "byte_access.h"
#include "ending_text.h"
#include "platform.h"

enum {
    SCREEN_BASE = 0x4800, /* the layer's map, VRAM words */
    FADE_LINES = 16,
    FADE_IN_TABLE = 0xA02C, /* COLDATA for the list's top lines, and its last ones */
    FADE_OUT_TABLE = 0xA01C,
    LETTER_LEVEL = 29 /* the letters' face, of 31 */
};

void ending_roll_map(void)
{
    ending_text_roll_map((volatile uint16_t *)(uintptr_t)(0x06000000 + ENDING_ROLL_SCREEN * 0x800));
}

/* HDMA channel 0 ($9023) subtracts a fixed grey from the rolling list, more towards the picture's
   edges. The GBA darkens the layer by BLDY instead; the fades stand at its own edges. */
void ending_roll_fades(EndingRoll *roll, const uint8_t *w)
{
    for (unsigned i = 0; i < FADE_LINES; i++) {
        unsigned in = w[FADE_IN_TABLE + i] & 31, out = w[FADE_OUT_TABLE + i] & 31;
        unsigned top = (in * 16 + LETTER_LEVEL / 2) / LETTER_LEVEL;
        unsigned bottom = (out * 16 + LETTER_LEVEL / 2) / LETTER_LEVEL;
        roll->fade[i] = top > 16 ? 16 : top;
        roll->fade[ENDING_SHOWN_LINES - FADE_LINES + i] = bottom > 16 ? 16 : bottom;
    }
}

/* $9EFC sends the line buffer to the map row at $48; the list only shows rows sent earlier. */
void ending_roll_upload(EndingRoll *roll, uint32_t *tiles, const uint8_t *w)
{
    enum { LINE_BUFFER = 0x1414, MAP_ADDRESS = 0x48 };

    enum { LINE_WORDS = ENDING_ROLL_COLUMNS * ENDING_TEXT_TILE_WORDS };

    unsigned address = load16(w + MAP_ADDRESS);
    unsigned row = (address - SCREEN_BASE) / 32;
    if (address == roll->row || row >= ENDING_ROLL_ROWS) {
        return;
    }
    roll->row = address;
    ending_text_roll_line(tiles, w + LINE_BUFFER);
    platform_copy32(tiles, (volatile void *)(uintptr_t)(ENDING_ROLL_TILES_AT + row * LINE_WORDS * 4),
                    LINE_WORDS);
}

uint32_t ending_roll_scroll(const uint8_t *w, unsigned crop_top)
{
    enum { ROLL_SCROLL = 0x46 };

    return ENDING_CROP_X | (uint32_t)((load16(w + ROLL_SCROLL) + crop_top + 1) & 0x1FF) << 16;
}

void ending_roll_lines(const EndingRoll *roll)
{
    g_video.raster_lines = roll->fade + 1;
    g_video.raster_first = 21;
    g_video.raster_width = 1;
}
