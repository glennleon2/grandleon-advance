/* Native field-menu transactions adapted from BelthasarProject 9dcdf626
   menu.c, C2:8791/87D5,8E82,8EAB,8ECC,9137,916E,9CC1,C70C.
   Copyright (c) 2026 BelthasarProject contributors; MIT: third_party/belthasar/LICENSE.
   The LCD layout and compact navigation are native GBA choices. */
#include "save.h"
#include "field_menu.h"
#include "byte_access.h"
#include "extras_viewer_assets.h"
#include "battle.h"
#include "confiscation.h"
#include "battle_data.h"
#include "shop_assets.h"
#include "shop.h"
#include "menu_sound.h"
#include "arena.h"
#include <string.h>

CtFieldMenu g_field_menu;
enum { ACTIVE_SEATS = 3 };

static const uint8_t gear_offsets[4] = {0x29, 0x28, 0x27, 0x2A};

static int member(const EventVm *vm, unsigned pc)
{
    unsigned i;
    if (pc >= 7) {
        return 0;
    }
    for (i = 0; i < 9; i++) {
        if (vm->system[SAVED_PARTY + i] == pc) {
            return 1;
        }
    }
    return 0;
}

unsigned field_menu_max_hp(const uint8_t sheet[80])
{
    unsigned hp = load16(sheet + 5), acc = sheet[42];
    if (acc == 0xA0) {
        hp += hp >> 2;
    } else if (acc == 0xA1) {
        hp += hp >> 1;
    }
    return hp > 999 ? 999 : hp;
}

/* C2:9137/916E: a sheet's derived stats from its base stats and gear. */
static void recalculate_sheet(uint8_t sheet[80])
{
    unsigned bonus[7] = {0};
    CtShopStats display;
    for (unsigned slot = 0; slot < 4; slot++) {
        unsigned amount, flags = shop_item_bonus(sheet[gear_offsets[slot]], &amount);
        for (unsigned k = 0; k < 7; k++, flags = (flags << 1) & 255) {
            if (flags & 128) {
                bonus[ct_shop_stat_offsets[k] & 7] += amount;
            }
        }
    }
    for (unsigned k = 0; k < 7; k++) {
        unsigned stat = ct_shop_stat_offsets[k] & 7, n = sheet[11 + stat] + bonus[stat];
        sheet[0x36 + stat] = (uint8_t)(n > ct_shop_stat_caps[k] ? ct_shop_stat_caps[k] : n);
    }
    display = shop_stats(sheet);
    sheet[0x3D] = display.attack;
    sheet[0x3E] = display.defence;
    if (sheet[42] == 0xA8) {
        sheet[0x3B] = (uint8_t)(sheet[0x3B] << 1);
    }
}

void field_menu_recalculate(EventVm *vm, unsigned pc)
{
    uint8_t *sheet;
    unsigned hp;
    if (pc >= 7) {
        return;
    }
    sheet = vm->system + SAVED_SHEETS + pc * 80;
    recalculate_sheet(sheet);
    hp = field_menu_max_hp(sheet);
    store16(sheet + 0x3F, hp);
    if (load16(sheet + 3) > hp) {
        store16(sheet + 3, hp);
    }
}

/* The nine stats of a copy of a sheet whose gear was changed. */
static void changed_sheet_stats(uint8_t sheet[80], uint8_t stats[CT_FIELD_STATS])
{
    recalculate_sheet(sheet);
    stats[0] = sheet[0x3D];
    stats[1] = sheet[0x3E];
    memcpy(stats + 2, sheet + 0x36, CT_FIELD_STATS - 2);
}

void field_menu_bare_stats(const EventVm *vm, unsigned pc, uint8_t stats[CT_FIELD_STATS])
{
    uint8_t sheet[80];
    if (pc >= 7) {
        memset(stats, 0, CT_FIELD_STATS);
        return;
    }
    memcpy(sheet, vm->system + SAVED_SHEETS + pc * 80, sizeof sheet);
    for (unsigned slot = 0; slot < 4; slot++) {
        sheet[gear_offsets[slot]] = 0;
    }
    changed_sheet_stats(sheet, stats);
}

void field_menu_preview(const EventVm *vm, unsigned pc, unsigned item,
                        uint8_t stats[CT_FIELD_STATS])
{
    uint8_t sheet[80];
    unsigned gear = shop_gear_class(item);
    if (pc >= 7) {
        memset(stats, 0, CT_FIELD_STATS);
        return;
    }
    memcpy(sheet, vm->system + SAVED_SHEETS + pc * 80, sizeof sheet);
    if (gear < 4) {
        sheet[gear_offsets[gear]] = (uint8_t)item;
    }
    changed_sheet_stats(sheet, stats);
}

int field_menu_can_save(const WorldState *w)
{
    /* A save names a scene, and a 1999 A.D. room only borrows one. */
    if (!w->scene || w->visit_room) {
        return 0;
    }
    /* An ending's rooms have no save point, but its completion data can be saved. */
    return save_completion_due() || w->scene->world_map || (w->events.global[STORY_SAVE_POINT] & STORY_SAVE_POINT_SHELTER);
}

/* The root choice `step` places after `from`; Save is passed over where it is barred. */
static uint8_t root_choice(const WorldState *w, unsigned from, unsigned step)
{
    enum { ROOT_SAVE = 0, ROOT_CHOICES = 8 };

    unsigned choice = (from + step) % ROOT_CHOICES;
    if (choice == ROOT_SAVE && !field_menu_can_save(w)) {
        choice = (choice + (step ? step : 1)) % ROOT_CHOICES;
    }
    return (uint8_t)choice;
}

void field_menu_begin(CtFieldMenu *m, WorldState *w, int remember)
{
    EventVm *vm = &w->events;
    unsigned i;
    m->root = root_choice(w, remember ? m->root : 0, 0);
    /* A new opening redraws: Save's dimming depends on the current scene. */
    ++m->revision;
    m->page = CT_FIELD_ROOT;
    m->cursor = 0;
    m->character = 0;
    m->gear = 0;
    m->picked = 255;
    m->message = CT_FIELD_OK;
    m->selected_item = m->selected_tech = m->tech_tab = 0;
    /* C2:9988/99B2: clear bag sentinels and refresh every sheet before a
       field restore reads its effective maximum. */
    for (i = 0; i < 256; i++) {
        unsigned id = vm->system[SAVED_ITEM_IDS + i];
        if (!vm->system[SAVED_ITEM_COUNTS + i] || !id || id == 0x5A || id == 0x7B || id == 0x94 ||
            (id >= CT_ARENA_FIRST_EQUIPMENT && !arena_equipment(id))) {
            vm->system[SAVED_ITEM_IDS + i] = vm->system[SAVED_ITEM_COUNTS + i] = 0;
        }
    }
    event_arena_migrate_equipment(vm);
    for (i = 0; i < 7; i++) {
        field_menu_recalculate(vm, i);
    }
    for (i = 0; i < 256; i++) {
        if (vm->system[SAVED_ITEM_IDS + i] && vm->system[SAVED_ITEM_COUNTS + i]) {
            extras_register_item(vm->system + 0x2F00, vm->system[SAVED_ITEM_IDS + i]);
        }
    }
    for (i = 0; i < 9; i++) {
        if (vm->system[SAVED_PARTY + i] < 7) {
            unsigned pc = vm->system[SAVED_PARTY + i];
            for (unsigned gear = 0; gear < 4; gear++) {
                extras_register_item(vm->system + 0x2F00,
                                     vm->system[SAVED_SHEETS + pc * 80 + gear_offsets[gear]]);
            }
        }
    }
    ++m->revision;
}

unsigned field_menu_items(const EventVm *vm, uint8_t out[256])
{
    unsigned i, n = 0;
    if (items_withheld(vm)) {
        return 0;
    }
    for (i = 0; i < 256; i++) {
        if (vm->system[SAVED_ITEM_IDS + i] && vm->system[SAVED_ITEM_COUNTS + i]) {
            out[n++] = vm->system[SAVED_ITEM_IDS + i];
        }
    }
    return n;
}

/* Keep stacks together and compact the saved list in item ID order. */
static unsigned sort_inventory(EventVm *vm, unsigned selected)
{
    enum { SLOTS = 256 };
    uint8_t *ids = vm->system + SAVED_ITEM_IDS;
    uint8_t *counts = vm->system + SAVED_ITEM_COUNTS;
    unsigned used = 0;

    for (unsigned i = 0; i < SLOTS; ++i) {
        unsigned id = ids[i], count = counts[i];
        if (!id || !count) {
            continue;
        }
        unsigned j = used++;
        while (j && ids[j - 1] > id) {
            ids[j] = ids[j - 1];
            counts[j] = counts[j - 1];
            --j;
        }
        ids[j] = (uint8_t)id;
        counts[j] = (uint8_t)count;
    }
    memset(ids + used, 0, SLOTS - used);
    memset(counts + used, 0, SLOTS - used);
    return event_inventory_slot(vm, selected);
}

unsigned field_menu_equipment(const EventVm *vm, unsigned pc, unsigned gear, uint8_t out[256])
{
    unsigned i, j, n = 0;
    if (pc >= 7 || gear >= 4 || items_withheld(vm)) {
        return 0;
    }
    for (i = 0; i < 256; i++) {
        unsigned id = vm->system[SAVED_ITEM_IDS + i];
        if (vm->system[SAVED_ITEM_COUNTS + i] && shop_gear_class(id) == gear &&
            shop_can_equip(pc, id)) {
            out[n++] = (uint8_t)id;
        }
    }
    /* C2:899C: maximum power first, accessory rows retain bag order. */
    if (gear < 3) {
        for (i = 0; i < n; i++) {
            unsigned most = shop_item_power(out[i]);
            for (j = i + 1; j < n; j++) {
                unsigned power = shop_item_power(out[j]);
                if (power >= most) {
                    uint8_t t = out[i];
                    out[i] = out[j];
                    out[j] = t;
                    most = power;
                }
            }
        }
    }
    return n;
}

unsigned field_menu_techs(const EventVm *vm, unsigned pc, uint8_t out[8])
{
    unsigned i, n = 0;
    if (pc >= 7) {
        return 0;
    }
    for (i = 0; i < 8; i++) {
        if (vm->system[SAVED_TECHS + pc] & (0x80u >> i)) {
            out[n++] = (uint8_t)(ct_battle_tech_ranges[pc][0] + i);
        }
    }
    return n;
}

unsigned field_menu_combo_member(const EventVm *vm, unsigned tech, unsigned k, unsigned *cost)
{
    unsigned group = ct_battle_pc_actions[tech][0] & 0x7F;
    unsigned member = k < 3 ? ct_battle_bank_cc[0x249F + group * 3 + k] : 255;
    *cost = 0;
    if (member >= 7) {
        return 255;
    }
    *cost = battle_tech_charge(ct_battle_tech_mp[ct_battle_pc_actions[tech][5 + k] & 0x7F],
                               vm->system[SAVED_SHEETS + member * 80 + 42]);
    return member;
}

static int combo_includes(const EventVm *vm, unsigned tech, unsigned pc)
{
    unsigned cost;
    for (unsigned k = 0; k < 3; k++) {
        if (field_menu_combo_member(vm, tech, k, &cost) == pc) {
            return 1;
        }
    }
    return 0;
}

/* $283E + n holds a pair's three doubles, MSB first; $284D + n bit 7 a triple. */
unsigned field_menu_tech_list(const EventVm *vm, unsigned pc, unsigned tab, uint8_t out[256])
{
    unsigned n = 0;
    if (!tab || pc >= 7) {
        return field_menu_techs(vm, pc, out);
    }
    for (unsigned id = tab == 1 ? CT_TECH_FIRST_DUAL : CT_TECH_FIRST_TRIPLE;
         id < (tab == 1 ? (unsigned)CT_TECH_FIRST_TRIPLE : (unsigned)CT_TECH_END); id++) {
        unsigned index = id - (tab == 1 ? CT_TECH_FIRST_DUAL : CT_TECH_FIRST_TRIPLE);
        unsigned learned = tab == 1 ? vm->system[SAVED_COMBOS + index / 3] & (0x80u >> index % 3)
                                    : vm->system[0x284D + index] & 0x80u;
        if (learned && combo_includes(vm, id, pc)) {
            out[n++] = (uint8_t)id;
        }
    }
    return n;
}

unsigned field_menu_list_cost(const EventVm *vm, unsigned pc, unsigned tech)
{
    if (tech < CT_TECH_FIRST_DUAL) {
        return field_menu_tech_cost(vm, pc, tech);
    }
    for (unsigned k = 0; k < 3; k++) {
        unsigned cost;
        if (field_menu_combo_member(vm, tech, k, &cost) == pc) {
            return cost;
        }
    }
    return 0;
}

unsigned field_menu_character(const CtFieldMenu *m, const EventVm *vm)
{
    unsigned pc = m->character < 9 ? vm->system[SAVED_PARTY + m->character] : 255;
    return pc < 7 ? pc : 0;
}

int field_menu_item_usable(const EventVm *vm, unsigned scene, unsigned item)
{
    if (item <= 0xBC || item >= 0xF2 || !(event_items[item].flags & 2)) {
        return 0;
    }
    if (item == 0xC8 && scene < 0x1F0 &&
        !(vm->global[STORY_SAVE_POINT] & STORY_SAVE_POINT_SHELTER)) {
        return 0;
    }
    /* Power Meal's random effect is a different source handler. */
    return item != 0xC9;
}

static unsigned restore(uint8_t *sheet, unsigned offset, unsigned cap, unsigned amount)
{
    unsigned before = load16(sheet + offset), after = before + amount;
    if (after > cap) {
        after = cap;
    }
    store16(sheet + offset, after);
    return after != before;
}

static int item_whole_party(unsigned item)
{
    enum { FIRST_USED = 0xBC, LAST_USED = 0xF1, WHOLE_PARTY = 1 };

    return item >= FIRST_USED && item <= LAST_USED &&
           (ct_battle_item_targets[item - FIRST_USED] & 127) == WHOLE_PARTY;
}

static int tech_whole_party(unsigned tech)
{
    return ct_battle_bank_cc[0x1ACB + tech * 2] & 1;
}

int field_menu_whole_party(const CtFieldMenu *m)
{
    return (m->page == CT_FIELD_ITEM_TARGET && item_whole_party(m->selected_item)) ||
           (m->page == CT_FIELD_TECH_TARGET && tech_whole_party(m->selected_tech));
}

int field_menu_use_item(EventVm *vm, unsigned scene, unsigned item, unsigned target)
{
    unsigned slot = event_inventory_slot(vm, item), i, changed = 0, all, kind, base, mult;
    const uint8_t *rec;
    if (slot >= 256 || target >= 3 || !field_menu_item_usable(vm, scene, item)) {
        return 0;
    }
    if (item >= 0xCD && item <= 0xCF) {
        static const uint8_t offsets[3] = {11, 14, 13}, growth[3] = {0x2F, 0x34, 0x31},
                             caps[3] = {99, 99, 16};
        unsigned pc = vm->system[SAVED_PARTY + target], tab = item - 0xCD;
        uint8_t *sheet;
        if (pc >= 7) {
            return 0;
        }
        sheet = vm->system + SAVED_SHEETS + pc * 80;
        if (sheet[offsets[tab]] >= caps[tab]) {
            return 0;
        }
        ++sheet[offsets[tab]];
        if (sheet[growth[tab]] < 99) {
            ++sheet[growth[tab]];
        }
        field_menu_recalculate(vm, pc);
        changed = CT_FIELD_RESTORED_HP;
    } else {
        rec = ct_battle_item_amounts[item - 0xBC];
        kind = rec[1];
        base = rec[3] & 63;
        mult = rec[2] & 15;
        if (!(rec[0] & 0x88)) {
            return 0;
        }
        all = item_whole_party(item);
        for (i = 0; i < 3; i++) {
            if (all || i == target) {
                unsigned pc = vm->system[SAVED_PARTY + i];
                uint8_t *sheet;
                if (pc >= 7) {
                    continue;
                }
                sheet = vm->system + SAVED_SHEETS + pc * 80;
                if ((kind & 128) &&
                    restore(sheet, 3, field_menu_max_hp(sheet),
                            mult == 15 ? field_menu_max_hp(sheet) : base * mult)) {
                    changed |= CT_FIELD_RESTORED_HP;
                }
                if ((kind & 64) && restore(sheet, 7, load16(sheet + 9),
                                           mult == 15 ? load16(sheet + 9) : base * mult)) {
                    changed |= CT_FIELD_RESTORED_MP;
                }
            }
        }
    }
    /* C2:B1B5 refuses a full target; no inventory is spent. */
    if (!changed) {
        return 0;
    }
    if (!--vm->system[SAVED_ITEM_COUNTS + slot]) {
        vm->system[SAVED_ITEM_IDS + slot] = 0;
    }
    return (int)changed;
}

int field_menu_equip(EventVm *vm, unsigned pc, unsigned gear, unsigned item)
{
    unsigned slot, old, oldslot, i;
    uint8_t *sheet;
    if (!member(vm, pc) || gear >= 4 || shop_gear_class(item) != gear ||
        !shop_can_equip(pc, item)) {
        return 0;
    }
    slot = event_inventory_slot(vm, item);
    if (slot >= 256) {
        return 0;
    }
    sheet = vm->system + SAVED_SHEETS + pc * 80;
    old = sheet[gear_offsets[gear]];
    if (item == old) {
        return 0;
    }
    oldslot = event_inventory_slot(vm, old);
    if (old && old != 0x5A && old != 0x7B && old != 0x94 && oldslot >= 256) {
        for (i = 0; i < 256; i++) {
            if (!vm->system[SAVED_ITEM_IDS + i] ||
                (i == slot && vm->system[SAVED_ITEM_COUNTS + i] == 1)) {
                break;
            }
        }
        if (i == 256) {
            return 0;
        }
        oldslot = i;
    }
    if (oldslot < 256 && oldslot != slot && vm->system[SAVED_ITEM_COUNTS + oldslot] >= 99) {
        return 0;
    }
    if (!--vm->system[SAVED_ITEM_COUNTS + slot]) {
        vm->system[SAVED_ITEM_IDS + slot] = 0;
    }
    if (old && old != 0x5A && old != 0x7B && old != 0x94) {
        if (vm->system[SAVED_ITEM_IDS + oldslot] != old) {
            vm->system[SAVED_ITEM_IDS + oldslot] = (uint8_t)old;
            vm->system[SAVED_ITEM_COUNTS + oldslot] = 0;
        }
        ++vm->system[SAVED_ITEM_COUNTS + oldslot];
    }
    sheet[gear_offsets[gear]] = (uint8_t)item;
    if (vm->scene == CT_ARENA_SCENE) {
        vm->system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_REWARDS] |=
            CT_ARENA_SAVE_PRIZE | CT_ARENA_SAVE_EQUIPMENT;
    }
    if (!gear && pc < DISARMED_MEMBER_COUNT) {
        vm->global[DISARMED_MEMBERS + pc] = 0; /* C2:9CFC */
    }
    field_menu_recalculate(vm, pc);
    return 1;
}

unsigned field_menu_tech_cost(const EventVm *vm, unsigned pc, unsigned tech)
{
    if (pc >= 7 || !tech || tech >= CT_TECH_FIRST_DUAL) {
        return 0;
    }
    return battle_tech_charge(ct_battle_tech_mp[tech], vm->system[SAVED_SHEETS + pc * 80 + 42]);
}

int field_menu_active(const EventVm *vm, unsigned pc)
{
    for (unsigned seat = 0; seat < ACTIVE_SEATS; seat++) {
        if (vm->system[SAVED_PARTY + seat] == pc) {
            return 1;
        }
    }
    return 0;
}

/* The techs that work outside battle. */
int field_menu_tech_usable(const EventVm *vm, unsigned pc, unsigned tech)
{
    static const uint8_t usable[9] = {9, 12, 15, 26, 29, 33, 36, 39, 41};
    unsigned i, base;
    if (!member(vm, pc)) {
        return 0;
    }
    base = ct_battle_tech_ranges[pc][0];
    if (tech < base || tech >= base + 8 ||
        !(vm->system[SAVED_TECHS + pc] & (0x80u >> (tech - base)))) {
        return 0;
    }
    for (i = 0; i < 9; i++) {
        if (usable[i] == tech) {
            return 1;
        }
    }
    return 0;
}

int field_menu_use_tech(EventVm *vm, unsigned pc, unsigned tech, unsigned target)
{
    static const uint8_t rng_tail[5] = {0x78, 0x18, 0xFB, 0x5C, 0x00}; /* original C0:FF00 */
    unsigned cost, magic, fx, nib, i, changed = 0;
    uint8_t *caster;
    /* DIV-044: C2:B3E6 lets the reserves cast as well. */
    if (target >= ACTIVE_SEATS || !field_menu_active(vm, pc) ||
        !field_menu_tech_usable(vm, pc, tech)) {
        return 0;
    }
    caster = vm->system + SAVED_SHEETS + pc * 80;
    cost = field_menu_tech_cost(vm, pc, tech);
    if (load16(caster + 7) < cost) {
        return 0;
    }
    field_menu_recalculate(vm, pc);
    magic = caster[0x39];
    fx = ct_battle_pc_attacks[tech][2] & 0xC0;
    nib = ct_battle_pc_attacks[tech][1] & 31;
    for (i = 0; i < 3; i++) {
        if (i == target || tech_whole_party(tech)) {
            unsigned id = vm->system[SAVED_PARTY + i], index = vm->system[0xD00] + 5 - i, roll,
                     amount;
            uint8_t *sheet;
            if (id >= 7) {
                continue;
            }
            sheet = vm->system + SAVED_SHEETS + id * 80;
            roll = index < 256 ? event_random_table[index] : rng_tail[index - 256];
            amount = magic * nib + ((magic + 1) * roll >> 8);
            if ((fx & 128) &&
                restore(sheet, 3, field_menu_max_hp(sheet), amount > 999 ? 999 : amount)) {
                changed |= CT_FIELD_RESTORED_HP;
            }
            if (fx & 64) {
                index = vm->system[0xD00] + 2 - i;
                roll = index < 256 ? event_random_table[index] : rng_tail[index - 256];
                amount = magic * nib + ((magic + 1) * roll >> 8);
                if (restore(sheet, 7, load16(sheet + 9), amount)) {
                    changed |= CT_FIELD_RESTORED_MP;
                }
            }
        }
    }
    if (!changed) {
        return 0;
    }
    store16(caster + 7, load16(caster + 7) - cost);
    return (int)changed;
}

/* C2:CD55 tests the lock of the active seats only; a reserve may always join. */
int field_menu_seat_locked(const EventVm *vm, unsigned seat)
{
    unsigned pc = vm->system[SAVED_PARTY + seat];
    return seat < 3 && pc < 7 && (vm->global[STORY_PARTY_LOCKS] & (0x80u >> pc));
}

int field_menu_swap(EventVm *vm, unsigned a, unsigned b)
{
    unsigned pa, pb;
    if (a >= 9 || b >= 9 || a == b) {
        return 0;
    }
    pa = vm->system[SAVED_PARTY + a];
    pb = vm->system[SAVED_PARTY + b];
    if (pa >= 7 || pb >= 7 || field_menu_seat_locked(vm, a) || field_menu_seat_locked(vm, b)) {
        return 0;
    }
    /* Source reserve exchange opens at storyline49; the early Form screen
       changes active order only (C0:1985, C2:CD72). It closes again while
       the Blackbird holds the party's gear (FF:F820). */
    if ((a >= 3 || b >= 3) &&
        (vm->global[STORY_CHAPTER] < STORY_CHAPTER_RESERVE_SWAP || confiscation_active(vm)) &&
        vm->special_active != 4) {
        return 0;
    }
    vm->system[SAVED_PARTY + a] = (uint8_t)pb;
    vm->system[SAVED_PARTY + b] = (uint8_t)pa;
    if (!event_party_rebind(vm)) {
        vm->system[SAVED_PARTY + a] = (uint8_t)pa;
        vm->system[SAVED_PARTY + b] = (uint8_t)pb;
        return 0;
    }
    return 1;
}

static unsigned cycle_character(const EventVm *vm, unsigned from, int delta)
{
    unsigned i;
    for (i = 0; i < 9; i++) {
        from = (from + 9 + delta) % 9;
        if (vm->system[SAVED_PARTY + from] < 7) {
            return from;
        }
    }
    return 0;
}

static unsigned cycle_target(const EventVm *vm, unsigned from, int delta)
{
    unsigned i;
    for (i = 0; i < 3; i++) {
        from = (from + 3 + delta) % 3;
        if (vm->system[SAVED_PARTY + from] < 7) {
            return from;
        }
    }
    return 0;
}

/* Left and Right cross between the active members and the reserves, level
   with the row left where the other column reaches that far. */
static unsigned party_column(const EventVm *vm, unsigned from)
{
    unsigned seat = from < 3 ? 3 : 0, end = from < 3 ? 9 : 3, row = 0, target = from;
    unsigned wanted = 0;
    for (unsigned i = from < 3 ? 0 : 3; i < from; i++) {
        wanted += vm->system[SAVED_PARTY + i] < 7;
    }
    for (; seat < end && row <= wanted; seat++) {
        if (vm->system[SAVED_PARTY + seat] < 7) {
            target = seat;
            ++row;
        }
    }
    return target;
}

static void move_cursor(CtFieldMenu *m, unsigned count, uint16_t keys)
{
    if (!count) {
        m->cursor = 0;
        return;
    }
    if (m->cursor >= count) {
        m->cursor = 0;
    }
    if (keys & GAME_KEY_UP) {
        m->cursor = (uint8_t)(m->cursor ? (unsigned)m->cursor - 1 : count - 1);
    }
    if (keys & GAME_KEY_DOWN) {
        m->cursor = (uint8_t)((m->cursor + 1) % count);
    }
}

unsigned field_menu_rows(const CtFieldMenu *m)
{
    return m->page == CT_FIELD_TECH ? CT_FIELD_TECH_ROWS : CT_FIELD_LIST_ROWS;
}

uint16_t field_menu_repeating_keys(const CtFieldMenu *m)
{
    int scrolls =
        m->page == CT_FIELD_ITEMS || m->page == CT_FIELD_EQUIP_LIST || m->page == CT_FIELD_TECH;

    return scrolls ? GAME_KEY_UP | GAME_KEY_DOWN : 0;
}

/* Carry out a press on the open page. */
static unsigned field_menu_press(CtFieldMenu *m, WorldState *w, uint16_t keys)
{
    EventVm *vm = &w->events;
    unsigned pc = field_menu_character(m, vm), n;
    uint8_t list[256];

    m->message = CT_FIELD_OK;
    if (keys & GAME_KEY_START) {
        return CT_FIELD_CLOSE;
    }
    if (m->page == CT_FIELD_ROOT) {
        if (keys & GAME_KEY_SELECT) {
            return CT_FIELD_MAP;
        }
        if (keys & GAME_KEY_B) {
            return CT_FIELD_CLOSE;
        }
        if (keys & GAME_KEY_UP) {
            m->root = root_choice(w, m->root, 7);
        }
        if (keys & GAME_KEY_DOWN) {
            m->root = root_choice(w, m->root, 1);
        }
        if (keys & GAME_KEY_A) {
            static const uint8_t pages[7] = {0,
                                             0,
                                             CT_FIELD_ITEMS,
                                             CT_FIELD_EQUIP,
                                             CT_FIELD_STATUS,
                                             CT_FIELD_TECH,
                                             CT_FIELD_PARTY};
            if (m->root == 0) {
                return CT_FIELD_SAVE;
            }
            if (m->root == 1) {
                return CT_FIELD_SETTINGS;
            }
            if (m->root == 7) {
                return CT_FIELD_BESTIARY;
            }
            m->page = pages[m->root];
            m->item_first = 0;
            m->cursor = 0;
            m->picked = 255;
        }
        return CT_FIELD_NONE;
    }
    if (keys & GAME_KEY_B) {
        if (m->page == CT_FIELD_ITEM_TARGET) {
            m->page = CT_FIELD_ITEMS;
        } else if (m->page == CT_FIELD_TECH_TARGET) {
            m->page = CT_FIELD_TECH;
        } else if (m->page == CT_FIELD_EQUIP_LIST) {
            m->page = CT_FIELD_EQUIP;
        } else if (m->page == CT_FIELD_PARTY && m->picked != 255) {
            m->picked = 255;
        } else {
            m->page = CT_FIELD_ROOT;
            m->cursor = 0;
        }
        return CT_FIELD_NONE;
    }
    if ((m->page == CT_FIELD_EQUIP || m->page == CT_FIELD_STATUS || m->page == CT_FIELD_TECH) &&
        (keys & (GAME_KEY_L | GAME_KEY_R))) {
        m->character = (uint8_t)cycle_character(vm, m->character, keys & GAME_KEY_L ? -1 : 1);
        m->cursor = 0;
        return CT_FIELD_NONE;
    }
    if (m->page == CT_FIELD_ITEMS) {
        n = field_menu_items(vm, list);
        if ((keys & GAME_KEY_SELECT) && m->cursor < n) {
            m->cursor = (uint8_t)sort_inventory(vm, list[m->cursor]);
            menu_sound_equipped();
        } else {
            move_cursor(m, n, keys);
        }
        if (m->cursor < m->item_first) {
            m->item_first = m->cursor;
        } else if (m->cursor >= m->item_first + CT_FIELD_LIST_ROWS) {
            m->item_first = (uint8_t)(m->cursor + 1 - CT_FIELD_LIST_ROWS);
        }
        if ((keys & GAME_KEY_A) && !(keys & GAME_KEY_SELECT) && n) {
            m->selected_item = list[m->cursor];
            if (field_menu_item_usable(vm, w->scene->id, m->selected_item)) {
                m->page = CT_FIELD_ITEM_TARGET;
                m->target = 0;
            } else {
                m->message = CT_FIELD_UNAVAILABLE;
                menu_sound_refused();
            }
        }
    } else if (m->page == CT_FIELD_ITEM_TARGET || m->page == CT_FIELD_TECH_TARGET) {
        int one = !field_menu_whole_party(m);

        if (one && (keys & GAME_KEY_UP)) {
            m->target = (uint8_t)cycle_target(vm, m->target, -1);
        }
        if (one && (keys & GAME_KEY_DOWN)) {
            m->target = (uint8_t)cycle_target(vm, m->target, 1);
        }
        if (keys & GAME_KEY_A) {
            int ok = m->page == CT_FIELD_ITEM_TARGET
                         ? field_menu_use_item(vm, w->scene->id, m->selected_item, m->target)
                         : field_menu_use_tech(vm, pc, m->selected_tech, m->target);
            m->message = (uint8_t)(ok ? CT_FIELD_OK : CT_FIELD_NO_EFFECT);
            if (ok) {
                menu_sound_restored(ok & CT_FIELD_RESTORED_HP);
            } else {
                menu_sound_refused();
            }
            if (m->page == CT_FIELD_ITEM_TARGET && !event_item_count(vm, m->selected_item)) {
                m->page = CT_FIELD_ITEMS;
                m->item_first = 0;
                m->cursor = 0;
            }
        }
    } else if (m->page == CT_FIELD_EQUIP) {
        if (keys & GAME_KEY_UP) {
            m->gear = (uint8_t)((m->gear + 3) % 4);
        }
        if (keys & GAME_KEY_DOWN) {
            m->gear = (uint8_t)((m->gear + 1) % 4);
        }
        if (keys & GAME_KEY_A) {
            n = field_menu_equipment(vm, pc, m->gear, list);
            if (n) {
                m->page = CT_FIELD_EQUIP_LIST;
                m->cursor = 0;
            } else {
                m->message = CT_FIELD_NO_OTHER_GEAR;
                menu_sound_refused();
            }
        }
    } else if (m->page == CT_FIELD_EQUIP_LIST) {
        n = field_menu_equipment(vm, pc, m->gear, list);
        move_cursor(m, n, keys);
        if ((keys & GAME_KEY_A) && n) {
            if (field_menu_equip(vm, pc, m->gear, list[m->cursor])) {
                m->page = CT_FIELD_EQUIP;
                m->message = CT_FIELD_EQUIPPED;
                menu_sound_equipped();
            } else {
                m->message = CT_FIELD_NO_EFFECT;
                menu_sound_refused();
            }
        }
    } else if (m->page == CT_FIELD_TECH) {
        if (keys & (GAME_KEY_LEFT | GAME_KEY_RIGHT)) {
            m->tech_tab =
                (uint8_t)((m->tech_tab + (keys & GAME_KEY_LEFT ? CT_FIELD_TECH_TABS - 1 : 1)) %
                          CT_FIELD_TECH_TABS);
            m->cursor = 0;
            return CT_FIELD_NONE;
        }
        n = field_menu_tech_list(vm, pc, m->tech_tab, list);
        move_cursor(m, n, keys);
        if ((keys & GAME_KEY_A) && n) {
            m->selected_tech = list[m->cursor];
            int usable = !m->tech_tab && field_menu_tech_usable(vm, pc, m->selected_tech);

            if (usable && field_menu_active(vm, pc)) {
                m->page = CT_FIELD_TECH_TARGET;
                m->target = 0;
            } else {
                m->message = usable ? CT_FIELD_IN_RESERVE : CT_FIELD_UNAVAILABLE;
                menu_sound_refused();
            }
        }
    } else if (m->page == CT_FIELD_PARTY) {
        if (keys & GAME_KEY_UP) {
            m->cursor = (uint8_t)cycle_character(vm, m->cursor, -1);
        }
        if (keys & GAME_KEY_DOWN) {
            m->cursor = (uint8_t)cycle_character(vm, m->cursor, 1);
        }
        if (keys & (GAME_KEY_LEFT | GAME_KEY_RIGHT)) {
            m->cursor = (uint8_t)party_column(vm, m->cursor);
        }
        if (keys & GAME_KEY_A) {
            unsigned id = vm->system[SAVED_PARTY + m->cursor];
            if (id >= 7 || field_menu_seat_locked(vm, m->cursor)) {
                m->message = CT_FIELD_LOCKED;
                menu_sound_refused();
            } else if (m->picked == 255) {
                m->picked = m->cursor;
            } else if (m->picked == m->cursor) {
                m->message = CT_FIELD_SAME_MEMBER;
                menu_sound_refused();
            } else {
                int ok = field_menu_swap(vm, m->picked, m->cursor);
                m->message = (uint8_t)(ok ? CT_FIELD_SWAPPED : CT_FIELD_SWAP_REFUSED);
                m->picked = 255;
                if (ok) {
                    party_reset(&w->party, vm);
                    w->player.x = vm->actors[vm->player_actor].x;
                    w->player.y = vm->actors[vm->player_actor].y;
                } else {
                    menu_sound_refused();
                }
            }
        }
    }
    return CT_FIELD_NONE;
}

/* Whether a press changed what the page's picture holds. The hand is drawn
   apart, so its moves count only when they turn a list's page. */
static int field_picture_changed(const CtFieldMenu *before, const CtFieldMenu *now, uint16_t keys)
{
    unsigned rows = field_menu_rows(now);
    int targeting = before->page == CT_FIELD_ITEM_TARGET || before->page == CT_FIELD_TECH_TARGET;

    if (before->page == CT_FIELD_ITEMS && now->page == CT_FIELD_ITEMS) {
        return (keys & GAME_KEY_SELECT) || before->item_first != now->item_first ||
               before->message != now->message;
    }
    /* An item or a tech that worked changes the members' HP and the count. */
    if (targeting && (keys & GAME_KEY_A) && now->message == CT_FIELD_OK) {
        return 1;
    }
    return before->page != now->page || before->character != now->character ||
           before->tech_tab != now->tech_tab || before->picked != now->picked ||
           before->message != now->message || before->cursor / rows != now->cursor / rows;
}

/* Whether a press moved the marker, or confirmed or left a choice. Closing the menu and
   opening the area map sound too (DIV-040). */
static int field_press_heard(const CtFieldMenu *before, const CtFieldMenu *now, unsigned action)
{
    return action != CT_FIELD_NONE || before->page != now->page || before->root != now->root ||
           before->cursor != now->cursor || before->character != now->character ||
           before->gear != now->gear || before->target != now->target ||
           before->picked != now->picked || before->tech_tab != now->tech_tab;
}

unsigned field_menu_input(CtFieldMenu *m, WorldState *w, uint16_t keys)
{
    CtFieldMenu before = *m;
    unsigned action;

    /* The menu's frame count. In the field this is object 0's battle seat, which no fight
       reads: object 0 is the room's own script. */
    ++w->events.system[0xD00];
    if (!keys) {
        return CT_FIELD_NONE;
    }
    menu_sound_begin();
    action = field_menu_press(m, w, keys);
    menu_sound_end(field_press_heard(&before, m, action));
    /* Rebuilding the picture takes several frames. */
    if (action != CT_FIELD_NONE || field_picture_changed(&before, m, keys)) {
        ++m->revision;
    }
    return action;
}
