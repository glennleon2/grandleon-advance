#ifndef CTA_BATTLE_AI_H
#define CTA_BATTLE_AI_H
#include <stdint.h>
#include "battle_math.h"

/* Compact cursors into the original CC bank. No script or WRAM image is copied.
   Native families include presence, four-way random commits, turn counters,
   stored tech/element reactions, screen-position tests and32/48px counters.
   Self HP/derived-stat conditions and actor stat writes use typed native
   operands. Condition02 uses ailment offset1; condition1A scans literal IDs
   with its source self-slot exclusion. See combat_inventory.py for
   operand-specific boundaries; recognizing a family is not encounter coverage.
   args[] contains the exact bytes after op, zero-filled beyond its operands. */
typedef struct CtBattleAi {
    const uint8_t *bank; /* The program bytes: bank CC, or the added enemies'. */
    uint16_t start, pc, actions;
    uint16_t counter_start, counter_pc, counter_actions;
    uint32_t distance_sq; /* nearest living PC, supplied from live battle feet */
    uint32_t reaction_distance_sq;
    CtBattleRng *rng;
    /* The live enemy seats' IDs, shared by the battle's scripts. */
    const uint16_t *enemy_ids;
    uint16_t nearest_enemy_id, farthest_enemy_id;
    uint8_t op, args[15], counter_pending, unsupported;
    uint8_t pc_count, pc_ailments, enemy_ailments, other_enemy, enemy_count;
    uint8_t turn_count, reaction_class, reaction_action, dying;
    uint8_t screen_x, screen_y;
    uint8_t self_slot, reaction_element;
    uint32_t enemy_distance_sq;
    const CtBattleStats *self_stats; /* Live typed operands, never a WRAM image. */
} CtBattleAi;

/* Transient live host view. No pointers to this view are retained by AI.
   Fixed selectors may read an absent seat's block, as the source does. */
typedef struct CtBattleAiHost {
    void *context;
    const CtBattleStats *(*stats)(void *context, unsigned seat);
    int (*target)(void *context, unsigned selector);
    uint16_t living;
} CtBattleAiHost;

void ct_battle_ai_init(CtBattleAi *state, uint8_t enemy_id);
/* Starts a program at an offset of another bank, in the same script format. */
void ct_battle_ai_init_program(CtBattleAi *state, const uint8_t *bank, uint16_t start);
void ct_battle_ai_set_distance(CtBattleAi *state, uint32_t distance_sq);
void ct_battle_ai_context(CtBattleAi *state, CtBattleRng *rng, unsigned pc_count,
                          unsigned pc_ailments, unsigned enemy_ailments, unsigned other_enemy,
                          unsigned enemy_count, uint32_t reaction_distance_sq);
/* Original live enemy-slot identity ($AF02), FF for a fallen/absent seat.
   Last-action fields are the source $B19E high nibble and $B19F byte. */
/* Keeps the caller's roster: the eight IDs must outlive the state's use. */
void ct_battle_ai_roster(CtBattleAi *state, const uint16_t ids[8]);
void ct_battle_ai_reaction(CtBattleAi *state, uint8_t action_class, uint8_t action);
void ct_battle_ai_element(CtBattleAi *state, uint8_t element);
void ct_battle_ai_self(CtBattleAi *state, const CtBattleStats *stats, uint8_t enemy_slot);
/* Original block offsets admitted by the typed native stat model. -1/0
   means an unrepresented byte; callers must expose that boundary. */
int ct_battle_ai_stat_read(const CtBattleStats *stats, unsigned offset);
int ct_battle_ai_stat_action(CtBattleStats *stats, unsigned op, unsigned offset, unsigned value,
                             unsigned merge);
int ct_battle_ai_stat_pairs(CtBattleStats *stats, unsigned op, const uint8_t *pairs,
                            unsigned count);
int ct_battle_ai_flag(CtBattleAi *state, uint8_t flags);
/* C1/82B3 one status-channel scan. `after` is the eight B16E enemy target
   bytes immediately following the source turn-order array. */
uint8_t ct_battle_status_cursor(const uint8_t order[11], const uint8_t after[8], uint16_t pending,
                                uint8_t *cursor);
void ct_battle_ai_spatial(CtBattleAi *state, uint8_t x, uint8_t y, uint16_t nearest_enemy_id,
                          uint16_t farthest_enemy_id, uint32_t nearest_enemy_distance_sq);
/* Arms a declared condition20 death reaction. A missing/unsupported script
   is left unchanged; ordinary slain enemies never acquire a normal counter. */
int ct_battle_ai_begin_death(CtBattleAi *state);
/* 1 = one original action (including a move that costs a turn), 0 = idle,
   -1 = unsupported/malformed script. is_counter starts a new reaction unless
   counter_pending says a previous reaction has another action. Normal and
   counter cursors remain independent. Targets 05/06 remain literal operands. */
int ct_battle_ai_next(CtBattleAi *state, int is_counter);
int ct_battle_ai_next_host(CtBattleAi *state, int is_counter, const CtBattleAiHost *host);
#endif
