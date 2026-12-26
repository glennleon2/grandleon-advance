/* Native stat/equipment/progression arithmetic adapted from BelthasarProject
   9dcdf626 src/battle/battle.c and src/menu.c. Copyright (c) 2026 The
   BelthasarProject contributors; MIT notice: third_party/belthasar/LICENSE.
   Uses immutable extracted ROM tables, no desktop WRAM image or allocation. */
#include "battle_stats.h"
#include "byte_access.h"
#include "field_menu.h"
#include "battle_data.h"
#include "arena.h"
#include "sanctum.h"

static void clear(void *data, unsigned bytes)
{
    uint8_t *p = data;
    while (bytes--) {
        *p++ = 0;
    }
}

static void copy(uint8_t *dst, const uint8_t *src, unsigned bytes)
{
    while (bytes--) {
        *dst++ = *src++;
    }
}

static uint32_t get24(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
}

static void add24(uint8_t *p, unsigned value)
{
    uint32_t total = get24(p) + value;
    if (total > 9999999) {
        total = 9999999;
    }
    p[0] = (uint8_t)total;
    p[1] = (uint8_t)(total >> 8);
    p[2] = (uint8_t)(total >> 16);
}

void battle_stats_new_game(EventVm *vm)
{
    copy(vm->system + SAVED_SHEETS, ct_battle_bank_cc, 0x280);
    clear(vm->system + SAVED_ITEM_IDS, 0x200);
}

/* FD:B14D: flags MSB first, with the cartridge's per-stat byte ceilings. */
static void stat_pair(CtBattleStats *s, unsigned index)
{
    uint8_t *values[7] = {&s->power, &s->speed, &s->vigor,        &s->hit,
                          &s->evade, &s->magic, &s->magic_defence};
    static const uint8_t caps[7] = {99, 16, 99, 99, 255, 99, 99};
    unsigned i, flags, amount;
    if (index >= 23) {
        return;
    }
    flags = ct_battle_stat_bonus[index][0];
    amount = ct_battle_stat_bonus[index][1];
    for (i = 0; i < 7; i++, flags = (flags << 1) & 255) {
        if (flags & 128) {
            unsigned value = *values[i] + amount;
            if (i != 4) {
                value &= 255; /* Original 8-bit sum, except evade's carry clamp. */
            }
            *values[i] = (uint8_t)(value > caps[i] ? caps[i] : value);
        }
    }
}

static void resistance_bonus(CtBattleStats *s, unsigned flags)
{
    unsigned i, amount = flags & 15;
    for (i = 0; i < 4; i++, flags <<= 1) {
        if (flags & 128) {
            s->resistance[i] = (uint8_t)(s->resistance[i] + amount);
        }
    }
}

/* FD/B580 runs at every fight's start for the armor and helmet effect slots
   (battle block +49/+4A and +71/+72, bytes 1-2 of the CC:047E and CC:04E1
   records). An enabled slot names a CC:2A05 entry whose first byte is a
   battle-block offset; the entry's second byte is ORed into that byte. */
static void equipment_effect(CtBattleStats *stats, const uint8_t record[3])
{
    enum { EFFECT_ENABLED = 1, EFFECT_TABLE = 0x2A05, EFFECT_BYTES = 3 };

    const uint8_t *entry;
    uint8_t *target;
    if (record[2] != EFFECT_ENABLED) {
        return;
    }
    entry = ct_battle_bank_cc + EFFECT_TABLE + record[1] * EFFECT_BYTES;
    target = battle_stat_byte(stats, entry[0]);
    if (target) {
        *target |= entry[1];
    }
}

enum { EXTRA_EFFECTS = 0x2A05, EXTRA_EFFECT_BYTES = 3 };

unsigned battle_stats_weapon_row(unsigned character, unsigned level, unsigned weapon)
{
    enum { AYLA = 5, FIRST_FIST = 0x44, LEVELS_PER_FIST = 24 };

    if (character == AYLA && weapon == FIRST_FIST) {
        return FIRST_FIST + level / LEVELS_PER_FIST;
    }
    return weapon;
}

const uint8_t *battle_stats_weapon_effect(const CtBattleStats *attacker)
{
    enum { WEAPON = 2, WEAPON_ROWS = 90, EFFECT = 3, EFFECT_ENABLED = 4 };

    const CtSanctumItem *added = sanctum_item(attacker->equipment[WEAPON]);
    unsigned row;

    if (added) {
        return added->row[0] ? added->row : 0;
    }
    row = battle_stats_weapon_row(attacker->identity, attacker->level, attacker->equipment[WEAPON]);
    if (attacker->is_enemy || row >= WEAPON_ROWS || !(ct_battle_weapons[row][EFFECT_ENABLED] & 1)) {
        return 0;
    }
    return ct_battle_bank_cc + EXTRA_EFFECTS + ct_battle_weapons[row][EFFECT] * EXTRA_EFFECT_BYTES;
}

const uint8_t *battle_stats_accessory(unsigned item)
{
    enum { FIRST_ACCESSORY = 0x94 };

    return item == RESTORED_RELIC ? event_relic_record
                                  : ct_battle_accessories[item - FIRST_ACCESSORY];
}

/* FD:B385: an accessory of kind 80 ORs its last byte into the battle block
   from +1D on: status immunity, auto-revive, evasion, damage and MP regen. */
static void accessory_flags(CtBattleStats *stats, const uint8_t record[4])
{
    enum { KIND = 1, SETS_FLAGS = 0x80, OFFSET = 2, FLAGS = 3, FIRST_STATUS = 0x1D };

    uint8_t *target;

    if (!(record[KIND] & SETS_FLAGS)) {
        return;
    }
    target = battle_stat_byte(stats, FIRST_STATUS + record[OFFSET]);
    if (target) {
        *target |= record[FLAGS];
    }
}

void battle_stats_pc(const uint8_t sheet[80], CtBattleStats *out)
{
    unsigned weapon = battle_stats_weapon_row(sheet[0], sheet[18], sheet[0x29]),
             armor = sheet[0x28], helmet = sheet[0x27], access = sheet[0x2A];
    unsigned defence, i, element;
    clear(out, sizeof(*out));
    out->identity = sheet[0];
    out->innate = sheet[1];
    for (i = 0; i < 4; i++) {
        out->equipment[i] = sheet[0x27 + i];
    }
    for (i = 0; i < 4; i++) {
        out->resistance[i] = 4;
    }
    element = sheet[1] & 0xF0;
    for (i = 0; i < 4; i++) {
        if (element & (0x80u >> i)) {
            out->resistance[i] = 5;
            break;
        }
    }
    for (i = 0; i < 3; i++) {
        out->immunity[i] = sheet[0x22 + i];
    }
    out->hp = ct_battle_u16(sheet + 3);
    out->max_hp = ct_battle_u16(sheet + 5);
    if (access == 0xA0 || access == 0xA1) {
        unsigned hp = out->max_hp + out->max_hp / (access == 0xA0 ? 4 : 2);
        out->max_hp = (uint16_t)(hp > 999 ? 999 : hp);
    }
    if (out->hp > out->max_hp) {
        out->hp = out->max_hp;
    }
    out->mp = ct_battle_u16(sheet + 7);
    out->max_mp = ct_battle_u16(sheet + 9);
    out->power = sheet[11];
    out->vigor = sheet[12];
    out->speed = sheet[13];
    out->magic = sheet[14];
    out->hit = sheet[15];
    out->evade = sheet[16];
    out->magic_defence = sheet[17];
    out->level = sheet[18];
    if (weapon < 90) {
        stat_pair(out, ct_battle_weapon_bonuses[weapon][4]);
        resistance_bonus(out, ct_battle_weapon_bonuses[weapon][5]);
        out->weapon = ct_battle_weapons[weapon][0];
        out->critical_rate = ct_battle_weapons[weapon][2];
    }
    if (armor >= 0x5A && armor < 0x7B) {
        stat_pair(out, ct_battle_armor_bonuses[armor - 0x5A][4]);
        resistance_bonus(out, ct_battle_armor_bonuses[armor - 0x5A][5]);
    }
    if (helmet >= 0x7B && helmet < 0x94) {
        stat_pair(out, ct_battle_helmet_bonuses[helmet - 0x7B][4]);
        resistance_bonus(out, ct_battle_helmet_bonuses[helmet - 0x7B][5]);
    }
    sanctum_equipment_stats(out);
    /* C1:FC5D computes defence before the accessory stat pair. */
    defence = out->vigor + sanctum_equipment_defence(out);
    if (armor >= 0x5A && armor < 0x7B) {
        defence += ct_battle_armor[armor - 0x5A][0];
    }
    if (helmet >= 0x7B && helmet < 0x94) {
        defence += ct_battle_helmets[helmet - 0x7B][0];
    }
    if (helmet == CT_ARENA_ANGELS_TIARA) {
        /* ARM9:02040314, helm 28. Haste occupies the untimed equipment byte. */
        enum { AUTO_HASTE = 0x80, AILMENTS = 0xFF };

        defence += arena_equipment(helmet)->defence;
        out->buff25 |= AUTO_HASTE;
        out->immunity[1] |= AILMENTS;
    }
    out->defence = (uint8_t)(defence > 255 ? 255 : defence);
    if (access >= 0x94 && access < 0xBC) {
        const uint8_t *rec = battle_stats_accessory(access);
        if ((rec[1] & 0x40) && rec[2]) {
            stat_pair(out, rec[2]);
        }
    }
    /* The damage formulas use power/hit and weapon separately. This display
       value avoids C1:FC98's incidental read through a battle-seat address. */
    out->attack = (uint8_t)((sheet[0] == 1 || sheet[0] == 2 ? out->hit : out->power) + out->weapon);
    out->status = sheet[0x1D] & 0x7F;
    out->status2 = sheet[0x1F];
    if (!out->hp) {
        out->status |= 0x80;
    }
    /* C1:EA9D clears transient battle statuses at every fresh battle. */
    { /* FD/B3EB: accessory B3 with weapon 3D or 42 sets the critical rate to 50. */

        enum {
            CRITICAL_ACCESSORY = 0xB3,
            CRITICAL_WEAPON_A = 0x3D,
            CRITICAL_WEAPON_B = 0x42,
            ACCESSORY_CRITICAL_RATE = 50
        };

        const CtSanctumItem *added = sanctum_item(access);
        int champion =
            access == CRITICAL_ACCESSORY || (added && added->common.effect == CT_GEAR_HALF_MP);
        if (champion && (weapon == CRITICAL_WEAPON_A || weapon == CRITICAL_WEAPON_B)) {
            out->critical_rate = ACCESSORY_CRITICAL_RATE;
        }
        if (added && added->critical_scale) {
            out->critical_rate = (uint8_t)(out->critical_rate * added->critical_scale);
        }
    }
    if (armor >= 0x5A && armor < 0x7B) {
        equipment_effect(out, ct_battle_armor[armor - 0x5A]);
    }
    if (helmet >= 0x7B && helmet < 0x94) {
        equipment_effect(out, ct_battle_helmets[helmet - 0x7B]);
    }
    if (access >= 0x94 && access < 0xBC) {
        accessory_flags(out, battle_stats_accessory(access));
    }
}

void battle_stats_enemy_row(const uint8_t *rec, CtBattleStats *out)
{
    unsigned i;
    clear(out, sizeof(*out));
    out->hp = out->max_hp = ct_battle_u16(rec);
    out->level = rec[2];
    out->vigor = rec[8];
    out->speed = rec[9];
    out->magic = rec[10];
    out->hit = rec[11];
    out->evade = rec[12];
    out->magic_defence = rec[13];
    out->attack = rec[14];
    out->defence = rec[15];
    out->enemy_class = rec[20];
    out->is_enemy = 1;
    out->enemy_flags = rec[21];
    for (i = 0; i < 4; i++) {
        out->resistance[i] = rec[16 + i];
    }
    for (i = 0; i < 3; i++) {
        out->immunity[i] = rec[3 + i];
    }
    out->buff21 = out->buff26 = rec[7]; /* $5E4E, $5E53 (only enemy A7 sets it) */
}

void battle_stats_enemy(uint8_t enemy_id, CtBattleStats *out)
{
    battle_stats_enemy_row(ct_battle_enemy_stats[enemy_id], out);
    out->identity = enemy_id;
}

static int effect(const uint8_t *action, const uint8_t *headers, unsigned first,
                  CtBattleEffect *out)
{
    unsigned index = action[first];
    clear(out, sizeof(*out));
    /* PC participants use bit7 to skip an effect. Enemy records instead
       admit all256 indices, reserving onlyFF for no effect (C1/D824). */
    if (first == 5 && (index & 128)) {
        return 0;
    }
    if (first == 4 && index == 255) {
        out->header[0] = 255;
        return 1;
    }
    copy(out->header, headers + index * 12, 12);
    if (first == 5) {
        out->extra_effect = action[8];
        out->element = action[3];
        out->action_flags =
            (uint8_t)(((action[1] & 0x40) ? 0x20 : 0) | ((action[1] & 0x20) ? 0x10 : 0));
        if (action[8] == 1) {
            out->critical_multiplier = ct_battle_bank_cc[0x2A0A];
        }
    } else {
        out->action_flags = (action[0] & 0x40) ? 0x20 : 0;
        out->extra_effect = action[7];
        out->element = action[2];
    }
    out->extra_routine = ct_battle_bank_cc[0x2A05 + out->extra_effect * 3];
    out->extra_a = ct_battle_bank_cc[0x2A06 + out->extra_effect * 3];
    out->extra_b = ct_battle_bank_cc[0x2A07 + out->extra_effect * 3];
    return 1;
}

int battle_stats_pc_attack(uint8_t pc_id, CtBattleEffect *out)
{
    if (pc_id >= 7) {
        clear(out, sizeof(*out));
        return 0;
    }
    return effect(ct_battle_pc_actions[ct_battle_pc_action_selector[pc_id]],
                  ct_battle_bank_cc + 0x213F, 5, out);
}

int battle_stats_pc_tech(uint8_t tech_id, CtBattleEffect *out)
{
    if (!tech_id || tech_id >= 0x75) {
        clear(out, sizeof(*out));
        return 0;
    }
    return effect(ct_battle_pc_actions[tech_id], ct_battle_bank_cc + 0x213F, 5, out);
}

int battle_stats_tech_effect(uint8_t tech_id, unsigned participant, CtBattleEffect *out)
{
    const uint8_t *action;
    unsigned index;
    if (!tech_id || tech_id >= 0x75 || participant >= 3) {
        return 0;
    }
    action = ct_battle_pc_actions[tech_id];
    index = action[5 + participant];
    if (index & 128) {
        return 0;
    }
    clear(out, sizeof(*out));
    copy(out->header, ct_battle_bank_cc + 0x213F + index * 12, 12);
    out->action_flags =
        (uint8_t)(((action[1] & 0x40) ? 0x20 : 0) | ((action[1] & 0x20) ? 0x10 : 0));
    out->element = action[3];
    out->extra_effect = action[8 + participant];
    out->extra_routine = ct_battle_bank_cc[0x2A05 + out->extra_effect * 3];
    out->extra_a = ct_battle_bank_cc[0x2A06 + out->extra_effect * 3];
    out->extra_b = ct_battle_bank_cc[0x2A07 + out->extra_effect * 3];
    return 1;
}

int battle_stats_enemy_strike(uint8_t selector, CtBattleEffect *out)
{
    if (selector >= 23) {
        clear(out, sizeof(*out));
        return 0;
    }
    return effect(ct_battle_enemy_actions[selector], ct_battle_bank_cc + 0x89C6, 4, out);
}

int battle_stats_enemy_attack(uint8_t enemy_id, uint8_t opcode, uint8_t operand,
                              CtBattleEffect *out)
{
    if (opcode == 1) {
        return battle_stats_enemy_strike(operand == 1 ? ct_battle_enemy_stats[enemy_id][22] : 0,
                                         out);
    }
    if (opcode == 2) {
        return effect(ct_battle_tech_actions[operand], ct_battle_bank_cc + 0x7AC9, 4, out);
    }
    clear(out, sizeof(*out));
    return 0;
}

int battle_stats_pose(uint16_t sprite_id, uint16_t window, uint8_t entry, uint8_t facing,
                      uint8_t *dwell)
{
    unsigned animation, pa, pb, stride, pose_at, dwell_at, pose, ticks;
    if (dwell) {
        *dwell = 0;
    }
    if (facing > 3 || window > 1023) {
        return -1;
    }
    if (sprite_id < 7) {
        animation = sprite_id;
    } else if (sprite_id >= 256 && sprite_id < 512) {
        animation = ct_battle_e4_record(sprite_id - 256)[3];
    } else {
        return -1;
    }
    pa = ct_battle_u16(&ct_battle_e4(0x2600 + animation * 2));
    pb = ct_battle_u16(&ct_battle_e4(0x2800 + animation * 2));
    stride = ((ct_battle_u16(&ct_battle_e4(0x2600 + (animation + 1) * 2)) - pa) & 65535) / 4;
    pose_at = pa + facing * stride + window + entry;
    dwell_at = pb + window + entry;
    if (pose_at >= 65536 || dwell_at >= 65536) {
        return -1;
    }
    pose = ct_battle_e4(pose_at);
    ticks = ct_battle_e4(dwell_at);
    if (sprite_id >= 256) {
        ticks = ct_battle_bank_cc[0xFBCE + ticks];
    }
    if (dwell) {
        *dwell = (uint8_t)ticks;
    }
    return pose == 255 ? -1 : (int)pose;
}

uint8_t battle_stats_enemy_idle_window(uint8_t mode)
{
    unsigned cls = ct_battle_bank_cc[0xFB91 + mode];
    return (uint8_t)(cls == 0 ? 0x0C : cls == 1 ? 0x04 : 0x18);
}

static unsigned level_reward(uint8_t *sheet, unsigned pc, unsigned xp, int single_level)
{
    static const uint8_t growth[6][3] = {{0x2F, 0, 0x0B}, {0x30, 1, 0x0C}, {0x32, 3, 0x0F},
                                         {0x33, 4, 0x10}, {0x34, 5, 0x0E}, {0x35, 6, 0x11}};
    unsigned level = sheet[18], next = ct_battle_u16(sheet + 0x2B), flags = 0, k;
    add24(sheet + 0x13, xp);
    while (xp && level < 99) {
        if (xp < next) {
            next -= xp;
            break;
        }
        xp -= next;
        sheet[18] = (uint8_t)++level;
        flags = CT_BATTLE_REWARD_LEVEL;
        next = ct_battle_u16(ct_battle_xp_thresholds + level * 2);
        {
            unsigned hp = ct_battle_u16(sheet + 5), mp = ct_battle_u16(sheet + 9);
            for (k = 0; k < 8; k += 2) {
                if (ct_battle_hp_growth[pc][k] >= level) {
                    hp += ct_battle_hp_growth[pc][k + 1];
                    break;
                }
            }
            for (k = 0; k < 8; k += 2) {
                if (ct_battle_mp_growth[pc][k] >= level) {
                    mp += ct_battle_mp_growth[pc][k + 1];
                    break;
                }
            }
            store16(sheet + 5, hp > 999 ? 999 : hp);
            store16(sheet + 9, mp > 99 ? 99 : mp);
        }
        for (k = 0; k < 6; k++) {
            unsigned value =
                sheet[growth[k][0]] + ct_battle_stat_growth[pc][growth[k][1]] * (level - 1) / 100;
            sheet[growth[k][2]] = (uint8_t)(value > 99 ? 99 : value);
        }
        if (level == 99) {
            next = 0;
        }
        if (single_level) {
            break;
        }
    }
    store16(sheet + 0x2B, next);
    return flags;
}

static unsigned single_reward(EventVm *vm, uint8_t *sheet, unsigned pc, unsigned tp)
{
    unsigned count = vm->system[SAVED_TECH_COUNTS + pc], max = ct_battle_tech_ranges[pc][1],
             base = ct_battle_tech_ranges[pc][0], left = tp, next = ct_battle_u16(sheet + 0x2D),
             flags = 0;
    if (sheet[2] & 0x10) {
        return 0; /* Original F205 skips fully learned PCs. */
    }
    add24(sheet + 0x16, tp);
    while (count < max) {
        unsigned tech = base + count;
        if ((ct_battle_pc_actions[tech][0] & 128) &&
            !(vm->global[STORY_MAGIC_TAUGHT] & (1u << pc))) {
            break;
        }
        if (left < next) {
            next -= left;
            break;
        }
        left -= next;
        vm->system[SAVED_TECHS + pc] |= (uint8_t)(0x80u >> count);
        vm->system[SAVED_TECH_COUNTS + pc] = (uint8_t)++count;
        flags |= CT_BATTLE_REWARD_SINGLE;
        if (count == max) {
            sheet[2] |= 0x10;
            next = 0;
            break;
        }
        next = ct_battle_u16(ct_battle_tech_tp + pc * 16 + count * 2);
    }
    store16(sheet + 0x2D, next);
    return flags;
}

/* C1:F258/F533: requirements are single-tech COUNTS for each member, not
   levels or a count of every tech known. All records remain ROM-driven. */
static unsigned combination_reward(EventVm *vm)
{
    uint8_t masks[3] = {0, 0, 0};
    unsigned i, j, flags = 0;
    for (i = 0; i < 3; i++) {
        if (vm->system[SAVED_PARTY + i] < 7) {
            masks[i] = (uint8_t)(0x80u >> vm->system[SAVED_PARTY + i]);
        }
    }
    for (i = 0; i < 3; i++) {
        for (j = i + 1; j < 3; j++) {
            if (masks[i] > masks[j]) {
                uint8_t t = masks[i];
                masks[i] = masks[j];
                masks[j] = t;
            }
        }
    }
    for (i = 0; i < 4; i++) {
        unsigned wanted = i == 0   ? masks[0] | masks[1]
                          : i == 1 ? masks[0] | masks[2]
                          : i == 2 ? masks[1] | masks[2]
                                   : masks[0] | masks[1] | masks[2];
        for (j = 0; j < 64; j++) {
            const uint8_t *record = ct_battle_bank_cc + 0x2778 + j * 5;
            unsigned tech, count, ptr, k, mask = 0x80;
            if (record[0] == 0xFF) {
                break;
            }
            if (record[0] != wanted) {
                continue;
            }
            if (record[1] == 0xFF) {
                break;
            }
            tech = record[1];
            count = record[2];
            ptr = ct_battle_u16(record + 3);
            for (k = 0; k < count && k < 8; k++, tech++, ptr += 3, mask >>= 1) {
                unsigned pc, members = 0, ok = 1;
                if (vm->system[SAVED_COMBOS + j] & mask) {
                    continue;
                }
                for (pc = 0; pc < 7; pc++) {
                    if (wanted & (0x80u >> pc)) {
                        if (vm->system[SAVED_TECH_COUNTS + pc] <
                            ct_battle_bank_cc[(ptr + members) & 65535]) {
                            ok = 0;
                        }
                        members++;
                    }
                }
                if (ok && !(ct_battle_pc_actions[tech][0] & 128)) {
                    vm->system[SAVED_COMBOS + j] |= (uint8_t)mask;
                    flags |= members == 2 ? CT_BATTLE_REWARD_DUAL : CT_BATTLE_REWARD_TRIPLE;
                }
            }
            break;
        }
    }
    return flags;
}

unsigned battle_stats_reward(EventVm *vm, uint8_t pc_id, uint16_t xp, uint16_t tp)
{
    uint8_t *sheet;
    unsigned flags = 0;

    if (pc_id >= CT_BATTLE_PC_COUNT) {
        return 0;
    }
    sheet = vm->system + SAVED_SHEETS + pc_id * 80;
    if (ct_battle_u16(sheet + 3)) {
        flags = level_reward(sheet, pc_id, xp, 0);
    }
    flags |= single_reward(vm, sheet, pc_id, tp);
    return flags | combination_reward(vm);
}

void battle_stats_reserve_reward(EventVm *vm, uint8_t pc_id, uint16_t xp)
{
    enum {
        SHEETS = 0x2600,
        SHEET_BYTES = 80,
        FIELD_STATUS = 0x1D,
        KO = 0x80,
        EXPERIENCE = 0x13,
        SHARE_NUMERATOR = 15,
        SHARE_DIVISOR = 20
    };

    uint8_t *sheet;
    unsigned share = (uint32_t)xp * SHARE_NUMERATOR / SHARE_DIVISOR;

    if (pc_id >= CT_BATTLE_PC_COUNT) {
        return;
    }
    sheet = vm->system + SHEETS + pc_id * SHEET_BYTES;
    /* C1:F9EB grants the share through F908 before F623 checks the field
       KO bit. Current HP does not gate reserve XP; tech points are omitted. */
    if (sheet[FIELD_STATUS] & KO) {
        add24(sheet + EXPERIENCE, share);
    } else {
        /* F9EB calls F623 once. Unlike F945's active-PC loop, it leaves
           the new threshold intact after one level, even with XP left. */
        level_reward(sheet, pc_id, share, 1);
    }
}

void battle_stats_scale(EventVm *vm, uint8_t pc_id, unsigned level)
{
    uint8_t *sheet = vm->system + SAVED_SHEETS + pc_id * 80;
    while (sheet[18] < level && sheet[18] < 99) {
        battle_stats_reward(vm, pc_id, ct_battle_u16(sheet + 0x2B), 0);
    }
    if (level > 1) {
        battle_stats_reward(vm, pc_id, 0, (uint16_t)(3 * (level * level - 1)));
    }
    field_menu_recalculate(vm, pc_id);
    store16(sheet + 3, field_menu_max_hp(sheet));
    store16(sheet + 7, ct_battle_u16(sheet + 9));
}
