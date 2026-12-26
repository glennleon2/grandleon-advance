#ifndef CTA_WORLD_TRAVEL_H
#define CTA_WORLD_TRAVEL_H
#include <stdint.h>

/* C2:2A44 copies these three original lists from C6:FFC0 into WRAM.
   The cartridge retains records in ROM and only their mutable bit7 in RAM. */
typedef struct CtWorldTravelEra {
    const uint8_t *records[3]; /* entrances7, events3, transitions3 */
    const uint16_t *scripts;
    uint8_t count[3], script_count;
} CtWorldTravelEra;

typedef struct CtWorldTravel {
    const CtWorldTravelEra *assets;
    uint8_t armed[3][32];
    uint8_t busy;
} CtWorldTravel;

typedef struct CtWorldTravelHit {
    uint16_t offset[3], script;
    uint8_t found, name, transition;
} CtWorldTravelHit;

extern const CtWorldTravelEra ct_world_travel_eras[8];
void world_travel_begin(CtWorldTravel *t, unsigned era);
int world_travel_read(const CtWorldTravel *t, unsigned address, uint8_t *value);
int world_travel_write(CtWorldTravel *t, unsigned address, uint8_t value);
void world_travel_scan(CtWorldTravel *t, unsigned pixel_x, unsigned pixel_y, CtWorldTravelHit *hit);
/* Returns0 for no event; an armed event fires whenever the party stands on it. */
int world_travel_event(CtWorldTravel *t, unsigned pixel_x, unsigned pixel_y, CtWorldTravelHit *hit);
#endif
