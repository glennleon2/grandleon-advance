#ifndef CTA_PORTAL_H
#define CTA_PORTAL_H
/* FF9B, Magus's portal (C3 entry 5, $7E:7092) over the live room: its first layer turns behind a
   mosaic while the party circles into a growing whirl. The room's own art stays in VRAM and the
   working memory is the render scratch, so the world's state is untouched. */
#include "sequence_core.h"
#include "world.h"

enum { PORTAL_OPERAND = 0x9B };

/* Prepare the pictures while the room stays shown. Returns 0 if the script could not start. */
int portal_begin(const WorldState *world, CtRaceIo *io);
/* One refresh of the original's logic: 1 at its end, 2 for the soft reset, -1 on a fault. */
int portal_frame(uint16_t joy, CtRaceIo *io);
/* Build the next picture. */
void portal_render(void);
/* The script's low memory, for the debugger's view. */
const uint8_t *portal_low(void);
#endif
