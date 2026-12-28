#ifndef CTA_WORLD_REFUGE_H
#define CTA_WORLD_REFUGE_H
#include "world.h"

/* After a file loads on the 1999 A.D. map: brings a party or a parked Epoch that the
   mountains and forests now enclose to the nearest location's door. Returns 0 only when the
   map could not be entered again. */
int world_refuge_loaded(WorldState *world);
#endif
