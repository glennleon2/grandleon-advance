#ifndef CTA_EXTRAS_DISCOVERY_H
#define CTA_EXTRAS_DISCOVERY_H
#include <stdint.h>

enum {
    CT_EXTRAS_VIEW_FLAGS_OFFSET = 0x2F60,
    CT_EXTRAS_VIEW_FLAGS_BYTES = 22,
    CT_EXTRAS_MOVIE_FLAGS = 0,
    CT_EXTRAS_ART_FLAGS = 2,
    CT_EXTRAS_TECH_FLAGS = 6,
    CT_EXTRAS_ERA_FLAGS = 21,
    /* The movies leave the top of their two bytes free. The last holds the
       Treasure Atlas's ninth era, which the DS does not have. */
    CT_EXTRAS_VISIT_ERA_BIT = 15,
    CT_EXTRAS_ERAS = 9
};

/* Populate presentation discovery from the original learned-tech and roster
   records, and Theater movies from the story counter ($7F:0000). Never writes
   original story, inventory, or combat values. */
void extras_collect_views(uint8_t *system, unsigned story);
void extras_collect_snapshot(uint8_t *view, const uint8_t *learned, const uint8_t *roster,
                             const uint8_t *collection, const uint8_t *music, unsigned story);
void extras_refresh_view_flags(uint8_t *view, const uint8_t *collection, const uint8_t *music);
#endif
