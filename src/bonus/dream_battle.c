/* Battle records of the enemies the DS version adds (tools/dream_enemies.py). */
#include "dream_battle.h"
#include "battle_data.h"
#include "battle_stats.h"
#include <string.h>

enum { ENEMY_SPRITES = 256, ENEMY_SPRITES_END = 512 };

const CtDreamEnemy *dream_enemy(unsigned sprite)
{
    if (sprite < CT_DREAM_FIRST_SPRITE) {
        return 0;
    }
    if (sprite < CT_DREAM_FIRST_SPRITE + CT_DREAM_SHADE_COUNT) {
        return ct_dream_enemies + (sprite - CT_DREAM_FIRST_SPRITE);
    }
    if (sprite < CT_DREAM_SECOND_SPRITE ||
        sprite >= CT_DREAM_SECOND_SPRITE + CT_DREAM_ENEMY_COUNT - CT_DREAM_SHADE_COUNT) {
        return 0;
    }
    return ct_dream_enemies + CT_DREAM_SHADE_COUNT + (sprite - CT_DREAM_SECOND_SPRITE);
}

const uint8_t *battle_enemy_record(unsigned sprite)
{
    const CtDreamEnemy *added = dream_enemy(sprite);

    if (added) {
        return added->record;
    }
    return sprite >= ENEMY_SPRITES && sprite < ENEMY_SPRITES_END
               ? ct_battle_e4_record(sprite - ENEMY_SPRITES)
               : 0;
}

const CtDreamPoseBank *dream_pose_bank(unsigned bank)
{
    if (bank < CT_DREAM_FIRST_POSE_BANK ||
        bank - CT_DREAM_FIRST_POSE_BANK >= ct_dream_pose_bank_count) {
        return 0;
    }
    return ct_dream_pose_banks + (bank - CT_DREAM_FIRST_POSE_BANK);
}

void dream_battle_stats(const CtDreamEnemy *enemy, CtBattleStats *out)
{
    battle_stats_enemy_row(enemy->stats, out);
}

void dream_battle_ai_init(const CtDreamEnemy *enemy, CtBattleAi *state)
{
    ct_battle_ai_init_program(state, ct_dream_ai_programs, enemy->program);
}

const char *dream_battle_message(unsigned ordinal)
{
    return ordinal < ct_dream_message_count ? ct_dream_messages[ordinal] : "";
}

const CtDreamAnimation *dream_battle_animation(const CtDreamEnemy *enemy, unsigned opcode,
                                               unsigned operand, unsigned *index)
{
    if (opcode == 1) {
        *index = enemy->attack_animations[operand == 1];
    } else if (operand >= CT_DREAM_ADDED_TECH &&
               operand < CT_DREAM_ADDED_TECH + CT_DREAM_ADDED_TECH_COUNT) {
        *index = ct_dream_tech_animations[operand - CT_DREAM_ADDED_TECH];
    } else {
        return 0;
    }
    return ct_dream_animations + *index;
}

const CtDreamAttack *dream_battle_attack(unsigned tech)
{
    for (unsigned i = 0; i < ct_dream_attack_count; ++i) {
        if (ct_dream_attacks[i].tech == tech) {
            return ct_dream_attacks + i;
        }
    }
    return 0;
}

int dream_battle_effect(unsigned tech, CtBattleEffect *out, uint8_t target[2])
{
    const CtDreamAttack *attack = dream_battle_attack(tech);

    memset(out, 0, sizeof(*out));
    if (target) {
        target[0] = target[1] = 0;
    }
    if (!attack) {
        return 0;
    }
    memcpy(out->header, attack->header, sizeof(attack->header));
    out->action_flags = (attack->flags & 0x40) ? 0x20 : 0;
    out->element = attack->element;
    out->extra_effect = attack->extra;
    out->extra_routine = attack->routine;
    out->extra_a = attack->a;
    out->extra_b = attack->b;
    if (target) {
        target[0] = attack->target[0];
        target[1] = attack->target[1];
    }
    return 1;
}
