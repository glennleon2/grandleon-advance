#ifndef CTA_BATTLE_ITEMS_H
#define CTA_BATTLE_ITEMS_H
#include "battle_math.h"

/* Original CC:0ABC bit7. Equipment, key items and Shelter are excluded. */
int battle_item_usable(uint8_t item_id);

/* Only original party seats0..2 are item targets. present uses combatant bits;
   selected is a seat, not its character ID. Dead allies are eligible only for
   the original revive group3. Group1 selects every living present ally. */
enum { BATTLE_PARTY_SEATS = 3 };

uint16_t battle_item_target_mask(uint8_t item_id, const CtBattleStats stats[BATTLE_PARTY_SEATS],
                                 uint16_t present, uint8_t selected);
/* Applies at the action's effect frame. No inventory access/allocation. Returns
   1 for a changed target,0 for no effect/invalid target,-1 for unsupported kind.
   heal receives the original popup amount (HP first, otherwise MP), before
   clamping to the target's maximum. A no-op committed item is still consumed
   by the caller, as on the original cartridge. */
int battle_item_apply(uint8_t item_id, CtBattleStats *target, CtBattleRng *rng, uint16_t *heal);
#endif
