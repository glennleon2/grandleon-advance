#ifndef CTA_BATTLE_LAB_H
#define CTA_BATTLE_LAB_H
#include <stdint.h>

#ifdef CTA_DEVELOPER_MENU
struct WorldState;
struct CtBattle;

enum {
    BATTLE_LAB_PLAYER,
    BATTLE_LAB_ENEMY_TECH,
    BATTLE_LAB_ENEMY_ATTACK,
    BATTLE_LAB_ROWS = 6,
    BATTLE_LAB_TECHS = 116,
    BATTLE_LAB_ENEMIES = 256,
    BATTLE_LAB_TILE_LEVELS = 6
};

typedef struct CtBattleLab {
    uint16_t action, enemy;
    uint8_t menu, cursor, mode, targets, target, tile_level, active, pending;
    unsigned revision;
} CtBattleLab;

extern CtBattleLab g_battle_lab;
/* Edit the selected lab field with ordinary controller edges. */
void battle_lab_input(uint16_t pressed);
/* Return the current field's label and value for the developer panel. */
const char *battle_lab_label(unsigned row);
const char *battle_lab_value(unsigned row);
unsigned battle_lab_number(unsigned row);
/* Background tiles the lab reports as taken while it is active, or 0 for the room's own. */
unsigned battle_lab_reserved_tiles(void);
/* Replace the unsaved world with a synthetic battle on original room art. */
int battle_lab_load(struct WorldState *world);
/* Restore sample combatants between presentations, without advancing AI. */
void battle_lab_restore(struct CtBattle *battle);
#endif
#endif
