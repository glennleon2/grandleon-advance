#ifndef CTA_ATTRACT_H
#define CTA_ATTRACT_H
#include <stdint.h>

/* The display-stream player for the captured sequences: GBA display frames
   converted from the USA ROM's own PPU state (tools/snes_frame_converter.py,
   tools/extract_sequence_streams.py). */
struct CtSequenceStream;
void attract_begin_sequence(const struct CtSequenceStream *stream);
/* Applies the next `frames` stream frames and presents the last one's
   registers, OAM and palette. Returns 0 once the stream has ended. */
int attract_frame(unsigned frames);
void attract_end(void);
/* Copy an ending card to Mode 3 VRAM while the recorded bank is selected. */
void attract_show_card(const uint32_t *card);
unsigned attract_position(void);

/* The player's raster rows, ATTRACT_SCRATCH_BYTES, shared with the battle
   effect map cache and title upload staging when no stream is active. */
enum { ATTRACT_SCRATCH_BYTES = 2 * 160 * 22 * 4, STREAM_FRAME_PAGE = 8192 };

void *attract_scratch(void);

#endif
