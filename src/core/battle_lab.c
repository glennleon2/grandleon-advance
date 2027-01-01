#include "battle_lab.h"
#ifdef CTA_DEVELOPER_MENU
#include "world.h"
#include "checkpoint.h"
#include "battle_data.h"
#include "battle_stats.h"
#include "game.h"
#include <string.h>

CtBattleLab g_battle_lab = {.action = 1, .targets = 3, .target = 3, .tile_level = 1};
/* Tile counts the lab can reserve. Each 2 KiB screen block covers 64 field tiles:
   960 leaves screen 15 free, 896 also leaves 14, and 832 also leaves 13. The
   heaviest original rooms hold 893 (scene 347) and 834 (scenes 349 and 458) tiles.
   The DS Mount Emerald fields use 910 (scene 532) and 912 (scene 536). */
static const uint16_t lab_tile_levels[BATTLE_LAB_TILE_LEVELS] = {0, 1024, 960, 896, 832, 912};

enum { LAB_SAMPLE_REPTITE = 1, LAB_SAMPLE_KILWALA = 3 };

const char *battle_lab_label(unsigned row)
{
    static const char *const labels[BATTLE_LAB_ROWS] = {"Mode",        "Action",      "Enemy",
                                                        "Enemy Count", "Target Seat", "BG Tiles"};
    return row < BATTLE_LAB_ROWS ? labels[row] : "";
}

const char *battle_lab_value(unsigned row)
{
    static const char *const modes[] = {"Player Tech/Combo", "Enemy Tech", "Enemy Attack"};
    if (row == 0) {
        return modes[g_battle_lab.mode];
    }
    if (row == 1 && g_battle_lab.mode == BATTLE_LAB_PLAYER) {
        return battle_tech_name(g_world.events.system, g_battle_lab.action);
    }
    if (row == 2) {
        unsigned enemy = g_battle_lab.enemy;
        const char *name = settings_get(g_world.events.system, CT_SETTING_SCRIPT) &&
                                   ct_snes_enemy_names[enemy]
                               ? ct_snes_enemy_names[enemy]
                               : ct_battle_enemy_names[enemy];
        return *name ? name : "Unnamed/Part";
    }
    if (row == 5) {
        static const char *const levels[BATTLE_LAB_TILE_LEVELS] = {
            "Native Allocation", "All 1024 Reserved", "960 Reserved", "896 Reserved",
            "832 Reserved", "912 Reserved"};
        return levels[g_battle_lab.tile_level];
    }
    return "";
}

unsigned battle_lab_number(unsigned row)
{
    if (row == 1) {
        return g_battle_lab.action;
    }
    if (row == 2) {
        return g_battle_lab.enemy;
    }
    return row == 3 ? g_battle_lab.targets : g_battle_lab.target;
}

static unsigned wrap(int value, unsigned count)
{
    int remainder = value % (int)count;
    return (unsigned)(remainder < 0 ? remainder + (int)count : remainder);
}

void battle_lab_input(uint16_t pressed)
{
    CtBattleLab *lab = &g_battle_lab;
    int step = pressed & (GAME_KEY_LEFT | GAME_KEY_L) ? -1 : 1;
    if (pressed & (GAME_KEY_L | GAME_KEY_R)) {
        step *= 16;
    }
    if (pressed & GAME_KEY_UP) {
        lab->cursor = (uint8_t)wrap(lab->cursor - 1, BATTLE_LAB_ROWS);
    } else if (pressed & GAME_KEY_DOWN) {
        lab->cursor = (uint8_t)wrap(lab->cursor + 1, BATTLE_LAB_ROWS);
    } else if (pressed & (GAME_KEY_LEFT | GAME_KEY_RIGHT | GAME_KEY_L | GAME_KEY_R)) {
        switch (lab->cursor) {
        case 0:
            lab->mode = (uint8_t)wrap(lab->mode + step, 3);
            lab->action = lab->mode == BATTLE_LAB_PLAYER ? 1 : 0;
            lab->target = lab->mode == BATTLE_LAB_PLAYER ? 3 : 0;
            break;
        case 1:
            if (lab->mode == BATTLE_LAB_PLAYER) {
                lab->action = (uint16_t)(1 + wrap(lab->action - 1 + step, BATTLE_LAB_TECHS));
                unsigned group = ct_battle_bank_cc[0x1ACB + lab->action * 2] & 0x7F;
                lab->target =
                    (uint8_t)(group == 0 || group == 1 || group == 3 || group == 4 ? 1 : 3);
            } else {
                lab->action = (uint16_t)wrap(lab->action + step,
                                             lab->mode == BATTLE_LAB_ENEMY_ATTACK ? 2 : 256);
            }
            break;
        case 2:
            lab->enemy = (uint16_t)wrap(lab->enemy + step, BATTLE_LAB_ENEMIES);
            break;
        case 3:
            lab->targets = (uint8_t)(1 + wrap(lab->targets - 1 + step, 3));
            if (lab->target >= 3u + lab->targets) {
                lab->target = 3;
            }
            break;
        case 4:
            lab->target = (uint8_t)wrap(lab->target + step, 3 + lab->targets);
            break;
        case 5:
            lab->tile_level = (uint8_t)wrap(lab->tile_level + step, BATTLE_LAB_TILE_LEVELS);
            break;
        }
    }
    ++lab->revision;
}

static void lab_party(EventVm *vm)
{
    unsigned count = 0;
    unsigned id;
    memset(vm->system + SAVED_PARTY, BATTLE_NONE, 9);
    if (g_battle_lab.mode == BATTLE_LAB_PLAYER) {
        unsigned group = ct_battle_pc_actions[g_battle_lab.action][0] & 0x7F;
        while (count < 3) {
            id = ct_battle_bank_cc[0x249F + group * 3 + count];
            if (id >= 7) {
                break;
            }
            vm->system[SAVED_PARTY + count++] = (uint8_t)id;
        }
    }
    for (id = 0; id < 7 && count < 3; ++id) {
        unsigned seat;
        for (seat = 0; seat < count && vm->system[SAVED_PARTY + seat] != id; ++seat) {}
        if (seat == count) {
            vm->system[SAVED_PARTY + count++] = (uint8_t)id;
        }
    }
    for (id = 0; id < 7; ++id) {
        battle_stats_scale(vm, id, 99);
        vm->system[SAVED_TECH_COUNTS + id] = 8;
    }
    memset(vm->system + SAVED_COMBOS, 0xE0, 15);
    memset(vm->system + 0x284D, 0x80, 15);
    vm->system[SAVED_SHEETS + 4 * 80 + 0x29] = 0x42;
}

static void lab_actors(EventVm *vm)
{
    unsigned seat;
    memset(vm->actors, 0, sizeof(vm->actors));
    memset(vm->threads, 0, sizeof(vm->threads));
    vm->actor_count = (uint8_t)(4 + g_battle_lab.targets);
    vm->palette_count = 0;
    for (seat = 0; seat < 3u + g_battle_lab.targets; ++seat) {
        unsigned sprite = seat < 3 ? vm->system[SAVED_PARTY + seat] : 256 + g_battle_lab.enemy;
        /* Distinct sample palettes expose tint leakage onto bystander sprites. */
        if (seat > 3) {
            sprite = 256 + (seat == 4 ? LAB_SAMPLE_REPTITE : LAB_SAMPLE_KILWALA);
        }
        event_battle_lab_actor(vm, seat + 1, sprite, seat < 3,
                               seat < 3 ? 176 : 64 + (seat - 3) * 24,
                               seat < 3 ? 112 + seat * 24 : 104 + (seat - 3) * 32);
        if (seat >= 3) {
            vm->system[0x0D00 + (seat + 1) * 2] = (uint8_t)((seat + 1) << 4);
        }
    }
}

unsigned battle_lab_reserved_tiles(void)
{
    return g_battle_lab.active ? lab_tile_levels[g_battle_lab.tile_level] : 0;
}

int battle_lab_load(WorldState *world)
{
    unsigned index;
    for (index = 0; index < checkpoint_count(); ++index) {
        if (!strcmp(checkpoint_get(index)->id, "blue-imps")) {
            break;
        }
    }
    if (!checkpoint_load(world, index)) {
        return 0;
    }
    checkpoint_cancel();
    EventVm *vm = &world->events;
    lab_party(vm);
    lab_actors(vm);
    vm->dialogue_active = vm->special_active = vm->pending_transition = 0;
    vm->system[0x119] = 15;
    vm->system[SAVED_BATTLE_FLAGS] = 0x82;
    vm->system[0x117] |= 1;
    vm->system[0x1D0A] = vm->system[0x1D0E] = 0;
    vm->system[0x1D93] = vm->system[0x1D96] = 0;
    world->player.x = vm->actors[1].x;
    world->player.y = vm->actors[1].y;
    world->camera_x = world->camera_y = 0;
    world->entry_fade = 0;
    g_battle_lab.active = g_battle_lab.pending = 1;
    return 1;
}

void battle_lab_restore(CtBattle *battle)
{
    unsigned seat;
    for (seat = 0; seat < BATTLE_UNITS; ++seat) {
        CtBattleUnit *unit = battle->units + seat;
        if (!unit->present) {
            continue;
        }
        unit->stats.hp = unit->stats.max_hp > 1 ? unit->stats.max_hp / 2 : 1;
        unit->stats.mp = unit->stats.max_mp;
        unit->stats.status = unit->stats.ailments = unit->stats.status2 = 0;
        unit->stats.buff20 = unit->stats.buff21 = unit->stats.buff25 = unit->stats.buff26 = 0;
        memset(unit->stats.status_timer, 0, sizeof(unit->stats.status_timer));
        memset(unit->stats.status_count, 0, sizeof(unit->stats.status_count));
        unit->queued = unit->queued_members = unit->counter = unit->planned = 0;
        unit->ai.dying = 0;
        unit->atb.phase = CT_ATB_READY;
        unit->atb.remaining = 0;
    }
    battle->status_poison = battle->status_regen = 0;
    battle->status_ready[0] = battle->status_ready[1] = BATTLE_NONE;
    ++battle->revision;
}
#endif
