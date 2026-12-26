#ifndef CTA_AREA_MAP_H
#define CTA_AREA_MAP_H
#include <stdint.h>
#include "opening_assets.h"
#include "save.h"

/* Field area map exploration: each catalogue scene keeps four bits, one per
   quarter of its camera box (bit = column + 2 * row). Two scenes share a
   byte, low nibble first. */
enum { AREA_MAP_QUARTERS_ALL = 15 };

/* A quarter counts as seen once the party's feet come within this many
   pixels of it (two tiles), not only once they stand inside it. */
enum { AREA_MAP_REACH = 32 };

/* The quarter (0..3) of the scene's camera box holding pixel (x, y). */
unsigned area_map_quarter(const CtOpeningScene *scene, int x, int y);
/* The quarters within AREA_MAP_REACH pixels of (x, y), as a bit mask. */
unsigned area_map_nearby(const CtOpeningScene *scene, int x, int y);
/* Mark the quarters within AREA_MAP_REACH pixels of (x, y) as seen. Scenes outside the catalogue
   and world maps are ignored. */
void area_map_explore(uint8_t explored[CT_SAVE_EXPLORED_BYTES], const CtOpeningScene *scene, int x,
                      int y);
/* The seen quarters of a scene; scenes outside the catalogue count as fully seen. */
unsigned area_map_seen(const uint8_t explored[CT_SAVE_EXPLORED_BYTES], const CtOpeningScene *scene);

#endif
