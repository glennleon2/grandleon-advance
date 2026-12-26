#ifndef CTA_SCREEN_MAP_H
#define CTA_SCREEN_MAP_H
#include <stdint.h>
/* Copy a bounded horizontal span from a losslessly packed source row. */
void screen_map_copy(const uint16_t *map, unsigned row, unsigned x, volatile uint16_t *output,
                     unsigned count);
#endif
