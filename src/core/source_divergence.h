#ifndef CTA_SOURCE_DIVERGENCE_H
#define CTA_SOURCE_DIVERGENCE_H
#include "event_vm.h"

/* Intentional departures from the SNES release that close original-game
   exploits. Every entry is listed in docs/source-divergences.md. */
enum {
    /* Saved native byte, after the DS quest service block (2E00-2E4F).
       New Game+ does not carry it: each story finds the pickups once. */
    CT_SOURCE_DIVERGENCE_OFFSET = 0x2E50,
    CT_SOURCE_DIVERGENCE_GUARDIA_FOREST_SHELTER = 0x01,
};

/* Re-arm a location's own "already taken" latches after event_enter has
   cleared its locals, for pickups the save remembers. */
void source_divergence_scene_entered(EventVm *v);

/* Record an item an original script gave, when the original only kept a
   per-visit latch for it. */
void source_divergence_item_given(EventVm *v, unsigned actor, unsigned item);

#endif
