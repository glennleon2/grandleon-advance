/* Native C1:BF46,D490,D4AD,DA37,DB5E item effects, reviewed against pinned
   BelthasarProject 9dcdf626 src/battle/battle.c. Copyright (c) 2026 The
   BelthasarProject contributors; MIT: third_party/belthasar/LICENSE. */
#include "battle_items.h"
#include "battle_data.h"

int battle_item_usable(uint8_t item_id)
{
    unsigned sub;
    if (item_id <= 0xBC || item_id >= 0xF2) {
        return 0;
    }
    sub = item_id - 0xBC;
    return (ct_battle_item_battle[sub][0] & 0x80) != 0;
}

static int fallen(const CtBattleStats *s)
{
    return !s->hp || (s->status & 0x80);
}

uint16_t battle_item_target_mask(uint8_t item_id, const CtBattleStats stats[BATTLE_PARTY_SEATS],
                                 uint16_t present, uint8_t selected)
{
    unsigned group, i;
    uint16_t mask = 0;
    if (!battle_item_usable(item_id)) {
        return 0;
    }
    group = ct_battle_item_targets[item_id - 0xBC] & 0x7F;
    if (group != 0 && group != 1 && group != 3 && group != 4) {
        return 0;
    }
    for (i = 0; i < BATTLE_PARTY_SEATS; i++) {
        if ((present & (1u << i)) && !stats[i].is_enemy) {
            int dead = fallen(stats + i);
            if (group == 3 ? !dead : dead) {
                continue;
            }
            if (group == 1 || group == 4 || selected == i) {
                mask |= (uint16_t)(1u << i);
            }
        }
    }
    return mask;
}

static unsigned restore(unsigned amount, unsigned current, unsigned maximum, uint16_t *out)
{
    unsigned value = current + amount;
    if (value > maximum) {
        value = maximum;
    }
    *out = (uint16_t)value;
    return value != current;
}

int battle_item_apply(uint8_t item_id, CtBattleStats *target, CtBattleRng *rng, uint16_t *heal)
{
    const uint8_t *rec;
    unsigned group, kind, old_status, old_ailments, old_status2;
    unsigned changed = 0, hp = 0, mp = 0, base, mult, do_restore;
    if (heal) {
        *heal = 0;
    }
    if (!target || !battle_item_usable(item_id) || target->is_enemy) {
        return 0;
    }
    rec = ct_battle_item_amounts[item_id - 0xBC];
    group = ct_battle_item_targets[item_id - 0xBC] & 0x7F;
    if (group == 3 ? !fallen(target) : fallen(target)) {
        return 0;
    }
    kind = rec[0];
    do_restore = (kind & 0x80) != 0;
    if (!(kind & 0x80) && !(kind & 4)) {
        if (kind & 0x40) {
            return battle_status_inflict(target, rec[1], rec[2]);
        }
        return -1;
    }
    old_status = target->status;
    old_ailments = target->ailments;
    old_status2 = target->status2;
    if (kind & 4) {
        target->status &= (uint8_t)((rec[3] & 0x80) ? 0x40 : 0xC0);
        target->ailments = 0;
        target->status2 &= 0xC2;
        changed = (old_status != target->status || old_ailments != target->ailments ||
                   old_status2 != target->status2);
        do_restore = (rec[3] & 0x40) != 0;
    }
    if (do_restore) {
        base = rec[3] & 0x3F;
        mult = rec[2] & 0x0F;
        if (rec[1] & 0x80) {
            hp = mult == 15 ? target->max_hp : base * mult;
            if (mult != 15 && hp % 50) {
                if (!rng) {
                    return -1;
                }
                hp = (hp + battle_math_random(rng, (uint8_t)base, 0)) & 0xFFFF;
            }
            if (hp >= 999) {
                hp = 999;
            }
            changed |= restore(hp, target->hp, target->max_hp, &target->hp);
        }
        if (rec[1] & 0x40) {
            mp = mult == 15 ? target->max_mp : 10 * mult;
            if (mult != 15 && mp % 10) {
                if (!rng) {
                    return -1;
                }
                mp = (mp + battle_math_random(rng, (uint8_t)base, 0)) & 0xFFFF;
            }
            changed |= restore(mp, target->mp, target->max_mp, &target->mp);
        }
    }
    if (heal) {
        *heal = (uint16_t)(hp ? hp : mp);
    }
    return changed ? 1 : 0;
}
