#ifndef CTA_DREAM_BATTLE_H
#define CTA_DREAM_BATTLE_H
#include "battle_ai.h"

enum {
    CT_DREAM_SCHALA = 259,
    CT_DREAM_DEVOURER = 296,
    CT_DREAM_BATTLE_SCENE = 592,
    /* Field sprite 256 + enemy ID. IDs 255 to 259 have no battle records. */
    CT_DREAM_FIRST_SPRITE = 256 + 252,
    CT_DREAM_SHADE_COUNT = 3,
    CT_DREAM_SECOND_SPRITE = 256 + 260,
    CT_DREAM_ENEMY_COUNT = 40,
    CT_DREAM_KNOCKOUT_TECH = 0x7A,
    /* One-byte names of DS techs 256 to 265 in the added enemies' programs. */
    CT_DREAM_ADDED_TECH = 0xC0,
    CT_DREAM_ADDED_TECH_COUNT = 10,
    /* Pose banks the SNES sprite records cannot name. */
    CT_DREAM_FIRST_POSE_BANK = 193,
    /* rom() bank of ct_dream_battle_tracks; the SNES banks end at 0x11. */
    CT_DREAM_TRACK_BANK = 0x12,
    CT_DREAM_REWARD_BYTES = 7,
    CT_DREAM_RECORD_BYTES = 10,
};

/* An enemy the DS version adds, in the shapes of the SNES tables. */
typedef struct CtDreamEnemy {
    uint8_t stats[23];                      /* CC:4700 */
    uint8_t rewards[CT_DREAM_REWARD_BYTES]; /* CC:5E00 */
    uint8_t record[CT_DREAM_RECORD_BYTES];  /* E4:F600 */
    uint8_t attack_animations[2];           /* ct_dream_animations */
    uint16_t program;                       /* ct_dream_ai_programs */
    const char *name;
} CtDreamEnemy;

/* The effect records of an attack or tech, read by stage_config. */
typedef struct CtDreamAnimation {
    uint32_t header; /* 24-bit track header */
    uint16_t palette_word, animation_word;
    uint8_t sheets[2], frames, frame_table, program, selector, weapon;
} CtDreamAnimation;

/* Poses by facing, then the dwell of each. */
typedef struct CtDreamPoseBank {
    const uint8_t *poses, *dwells;
    uint16_t stride;
} CtDreamPoseBank;

typedef struct CtDreamAttack {
    uint8_t tech, header[12], flags, action_class, element, extra, routine, a, b, target[2];
} CtDreamAttack;

/* The added enemy a field sprite stands for, or 0. */
const CtDreamEnemy *dream_enemy(unsigned sprite);
/* The ten-byte E4:F600 record of an original or added enemy sprite, or 0. */
const uint8_t *battle_enemy_record(unsigned sprite);
/* The pose rows of a bank the SNES does not have, or 0. */
const CtDreamPoseBank *dream_pose_bank(unsigned bank);
/* Fills an added enemy's fresh battle stats. */
void dream_battle_stats(const CtDreamEnemy *enemy, CtBattleStats *out);
/* Points the shared AI interpreter at an added enemy's program. */
void dream_battle_ai_init(const CtDreamEnemy *enemy, CtBattleAi *state);
/* The announcement an added enemy's action names, or an empty string. */
const char *dream_battle_message(unsigned ordinal);
/* An added enemy's attack or tech animation: opcode 1 with its attack
   number, or opcode 2 with a tech. 0 when the SNES tables describe it. */
const CtDreamAnimation *dream_battle_animation(const CtDreamEnemy *enemy, unsigned opcode,
                                               unsigned operand, unsigned *index);
/* DS operands of a tech, or 0 for an unknown one. */
const CtDreamAttack *dream_battle_attack(unsigned tech);
/* Resolves a tech's effect and its target group and area. Unknown techs fail
   without a fallback. */
int dream_battle_effect(unsigned tech, CtBattleEffect *out, uint8_t target[2]);

extern const CtDreamEnemy ct_dream_enemies[CT_DREAM_ENEMY_COUNT];
extern const CtDreamAnimation ct_dream_animations[];
extern const uint8_t ct_dream_tech_animations[CT_DREAM_ADDED_TECH_COUNT];
extern const uint8_t ct_dream_ai_programs[];
extern const uint8_t ct_dream_battle_tracks[];
extern const CtDreamPoseBank ct_dream_pose_banks[];
extern const unsigned ct_dream_pose_bank_count;
extern const CtDreamAttack ct_dream_attacks[];
extern const unsigned ct_dream_attack_count;
extern const char *const ct_dream_messages[];
extern const unsigned ct_dream_message_count;
#endif
