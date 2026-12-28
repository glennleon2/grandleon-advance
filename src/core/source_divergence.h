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
    /* One bit for each of the Black Omen's four Tubsters, from this one up. */
    CT_SOURCE_DIVERGENCE_FIRST_TUBSTER = 0x02,
};

/* Re-arm a location's own "already taken" latches after event_enter has
   cleared its locals, for pickups the save remembers. */
void source_divergence_scene_entered(EventVm *v);

/* Record an item an original script gave, when the original only kept a
   per-visit latch for it. */
void source_divergence_item_given(EventVm *v, unsigned actor, unsigned item);

/* Whether a removed object's line stays open: the woman at the telepod (DIV-036). */
int source_divergence_line_kept(unsigned scene, unsigned object);

/* The object that says "..." before the fight started at `position` in a location's script,
   or -1: the Juggler who poses as Mayone (DIV-037). */
int source_divergence_battle_speaker(unsigned scene, unsigned position);

/* Take the player's control when Crono is startled by the prison's guard, and give it back
   once he has jumped clear (DIV-038). `position` is the script command being run. */
void source_divergence_startled(EventVm *v, unsigned position);

/* The exit tile that a tile below a doorway of the prison's storeroom bridge belongs to;
   any other tile is left as it is (DIV-039). */
void source_divergence_exit_tile(unsigned scene, int *tile_x, int *tile_y);

/* Whether the enemy that a location's object stands for has already given its charm item
   in this story, and the record that it has. Only the Black Omen's Tubsters keep one. */
int source_divergence_charm_spent(const EventVm *v, unsigned object);
void source_divergence_charm_taken(EventVm *v, unsigned object);

#endif
