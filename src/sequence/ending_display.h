#ifndef CTA_ENDING_DISPLAY_H
#define CTA_ENDING_DISPLAY_H
#include "sequence_display.h"
/* The endings (C3 entries 10-15): GBA presentation of src/sequence/ending_sequence.c. */

/* Whether the ending with this operand has a native picture. */
int ending_display_has(uint8_t operand);
/* Clear the presentation's canvas before the setup. */
void ending_display_begin(uint8_t operand);
/* Load part of the first scene's art on a refresh the original's setup spends in black; `left`
   counts the refreshes down to that setup. */
void ending_display_load(uint8_t operand, unsigned left);
/* The refresh on which the original's setup ends. */
unsigned ending_display_setup_frame(uint8_t operand);
/* One refresh of a load inside the sequence, for which the original's logic waits: 1 while it
   lasts, 0 with none, -1 on a failure. */
int ending_display_reload(void);
/* The setups' loads, the hooks, the picture's tasks and the palette commits. */
int ending_display_visual(CtSequenceDisplay *display, uint8_t *low, const CtRaceIo *io,
                          unsigned kind, unsigned address, unsigned slot);
/* Build this frame's OAM, palette and registers. */
void ending_display_render(CtSequenceDisplay *display, const uint8_t *low);
/* Script instruction 0B: one byte into $2100+reg. */
void ending_display_ppu(void *ctx, uint8_t reg, uint8_t value);
#endif
