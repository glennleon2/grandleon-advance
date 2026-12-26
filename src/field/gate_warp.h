#ifndef CT_GATE_WARP_H
#define CT_GATE_WARP_H
#include <stdint.h>

/* Original 256x224 visible picture, cropped about its (128,112) centre. */
enum { CT_GATE_CROP_X = 8, CT_GATE_CROP_Y = 32, CT_GATE_LINES = 161, CT_GATE_WORDS = 9 };

typedef struct CtGateWarp {
    uint16_t frames, counter;
    /* Original CGRAM words: BG0..127, OBJ128..255. The NMI shows the
       preceding iteration's palette; retain both sides of that pipeline. */
    uint16_t working_palette[256], shown_palette[256];
    uint8_t entry, shown_radius, next_radius, window, brightness, blank, done;
} CtGateWarp;

/* FF80..83 share the original machine;83 adds its source pulse including
   the first accumulator-high-byte lookup outside the nominal pulse table. */
int gate_warp_open(CtGateWarp *warp, uint8_t opcode);
int gate_warp_tick(CtGateWarp *warp);
/* DMA0 writes nine words per HBlank at BG2PA..WIN1H. Last row is a safe
   sentinel consumed after the final visible line; preload row0 in VBlank. */
void gate_warp_raster(const CtGateWarp *warp, uint32_t rows[CT_GATE_LINES][CT_GATE_WORDS]);
#endif
