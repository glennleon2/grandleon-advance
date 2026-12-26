#ifndef CTA_LAVOS_FALL_H
#define CTA_LAVOS_FALL_H
#include "sequence_core.h"
int lavos_fall_open(uint8_t *low, const CtRaceIo *io);
int lavos_fall_frame(uint8_t *low, uint16_t joy, const CtRaceIo *io);
#endif
