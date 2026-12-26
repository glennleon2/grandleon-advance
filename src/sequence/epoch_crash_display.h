#ifndef CTA_EPOCH_CRASH_DISPLAY_H
#define CTA_EPOCH_CRASH_DISPLAY_H
#include "sequence_display.h"
/* FF26, the Epoch crash: GBA presentation of src/sequence/epoch_crash.c. */

/* Clear the presentation's canvas before the setup. */
void epoch_crash_begin(void);
/* Setup, hooks, the main-thread pass and palette commits of C3 entry 6. */
int epoch_crash_visual(CtSequenceDisplay *display, uint8_t *low, const CtRaceIo *io, unsigned kind,
                       unsigned address, unsigned slot);
/* Build this frame's OAM, palette and per-line registers. */
void epoch_crash_render(CtSequenceDisplay *display, const uint8_t *low);
/* Script instruction 0B: one byte into $2100+reg. */
void epoch_crash_ppu(void *ctx, uint8_t reg, uint8_t value);
/* C3/02DD draws that read the beam position: the recovered original values. */
uint16_t epoch_crash_seed16(void *ctx, uint8_t *low, unsigned input, int *carry, unsigned x);
#endif
