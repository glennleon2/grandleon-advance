#ifndef CTA_LAVOS_RISE_DISPLAY_H
#define CTA_LAVOS_RISE_DISPLAY_H
#include <stdint.h>
#include "sequence_display.h"

/* Entry 3's picture from the arena's original state: static tiles and maps
   from tools/extract_lavos_rise_assets.py, per-frame registers and offsets
   from the overlay's own WRAM. */
int lavos_rise_visual(CtSequenceDisplay *display, uint8_t *low, unsigned kind, unsigned address);
void lavos_rise_render(CtSequenceDisplay *display, const uint8_t *low);
/* The PPU writes entry 3's tasks make outside the shadows ($2106, $212C-D). */
void lavos_rise_ppu(void *ctx, uint8_t reg, uint8_t value);
#endif
