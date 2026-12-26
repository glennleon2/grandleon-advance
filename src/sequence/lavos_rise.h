#ifndef CTA_LAVOS_RISE_H
#define CTA_LAVOS_RISE_H
#include <stdint.h>
#include "sequence_core.h"

/* C3 entry 3: Lavos rises in 1999 over location 107 (FF23 in the story,
   FF63 in the attract demo). Native handlers run the overlay's own scripts;
   the display reads the frozen field arena through the visual callbacks. */
enum {
    LAVOS_RISE_ENTRY = 3,
    /* From the USA ROM's FF63 hand-off: the setup's uploads land on video
       frame 16 after the request and the first NMI runs on frame 17. */
    LAVOS_RISE_SETUP_FRAME = 16,
    LAVOS_RISE_FIRST_NMI = 17
};

enum {
    LAVOS_RISE_VISUAL_HDMA = 0x100 /* $7E:36CC with Y = $685E: the HDMA channels */
};

/* Whether an FF operand selects entry 3. */
int lavos_rise_has(uint8_t operand);
/* C3:0014 and $7E:671F: the common stage set-up, then entry 3's own. */
int lavos_rise_open(uint8_t *low, uint8_t operand, const CtRaceIo *io);
/* $7E:300D-3020: the palette upload, then C3:08D0's first NMI. */
int lavos_rise_prime(uint8_t *low, uint16_t joy, const CtRaceIo *io);
/* One NMI: 0 running, 1 the script's END, 2 soft reset, -1 fault. */
int lavos_rise_frame(uint8_t *low, uint16_t joy, const CtRaceIo *io);
#endif
