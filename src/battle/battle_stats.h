#ifndef CTA_BATTLE_STATS_H
#define CTA_BATTLE_STATS_H
#include "battle_math.h"
#include "event_vm.h"

/* C2:956E's PC templates and empty inventory, before opening event rewards. */
void battle_stats_new_game(EventVm *vm);
void battle_stats_pc(const uint8_t sheet[80], CtBattleStats *out);
/* The CC:0262 row of a character's weapon: C1:FAD0 picks Ayla's fist by level. */
unsigned battle_stats_weapon_row(unsigned character, unsigned level, unsigned weapon);
/* The weapon's CC:2A05 extra effect {routine, a, b}, or 0 when it has none. */
const uint8_t *battle_stats_weapon_effect(const CtBattleStats *attacker);
/* An accessory's CC:052C record; Relic's is the restored one. */
const uint8_t *battle_stats_accessory(unsigned item);
void battle_stats_enemy(uint8_t enemy_id, CtBattleStats *out);
/* The same from a 23-byte CC:4700 row, without an original identity. */
void battle_stats_enemy_row(const uint8_t *row, CtBattleStats *out);
/* The effect of a CC:88CA physical attack record; 0 for an unknown one. */
int battle_stats_enemy_strike(uint8_t selector, CtBattleEffect *out);
/* Resolvers copy the original 12-byte effect header. Return zero for a
   terminator/invalid selector; no invented fallback attack is substituted. */
int battle_stats_pc_attack(uint8_t pc_id, CtBattleEffect *out);
int battle_stats_pc_tech(uint8_t tech_id, CtBattleEffect *out);
int battle_stats_tech_effect(uint8_t tech_id, unsigned participant, CtBattleEffect *out);
int battle_stats_enemy_attack(uint8_t enemy_id, uint8_t opcode, uint8_t operand,
                              CtBattleEffect *out);
/* Original E4 pose-table facing index (0..3), NOT field U/D/L/R. The caller
   owns its action cursor. PC dwell is original frames; enemy dwell is the
   original CC:FBCE remap, clocked in the enemy pose service. -1 terminates.
   sprite_id is a PC0..6 or an enemy256..511 (the field asset IDs). */
int battle_stats_pose(uint16_t sprite_id, uint16_t window, uint8_t entry, uint8_t facing,
                      uint8_t *dwell);
uint8_t battle_stats_enemy_idle_window(uint8_t mode);

enum {
    CT_BATTLE_REWARD_LEVEL = 1,
    CT_BATTLE_REWARD_SINGLE = 2,
    CT_BATTLE_REWARD_DUAL = 4,
    CT_BATTLE_REWARD_TRIPLE = 8
};

/* xp is THIS PC's share. C1:F623 growth and C1:F205 tech progression update
   the existing sheet/countdown/learned-bit tables in EventVm. HP/MP are not
   refilled by leveling. Returns the flags above; names/learned IDs are read
   from original $2830 counts/$2837 masks/$283E combination masks. */
unsigned battle_stats_reward(EventVm *vm, uint8_t pc_id, uint16_t xp, uint16_t tp);
/* C1:F9EB grants an eligible reserve 15/20 XP and no tech points. */
void battle_stats_reserve_reward(EventVm *vm, uint8_t pc_id, uint16_t xp);
/* Developer presets: the ordinary rewards up to `level`, with tech points that
   grow with it, then a full recovery and equipment-adjusted stats. */
void battle_stats_scale(EventVm *vm, uint8_t pc_id, unsigned level);
#endif
