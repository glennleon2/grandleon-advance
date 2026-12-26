#ifndef CTA_RACE_PROJECTION_H
#define CTA_RACE_PROJECTION_H
#include "sequence_core.h"
int ct_race_projection_task(uint8_t *low, const CtRaceIo *io, uint16_t joy, unsigned slot,
                            unsigned task);
void ct_race_scale_frame(uint8_t *low, const CtRaceIo *io, uint32_t *rows, unsigned request);
void ct_race_scale_tiles(uint32_t *tiles, const uint32_t *rows);
#endif
