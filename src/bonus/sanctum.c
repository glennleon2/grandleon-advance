#include "sanctum.h"

enum {
    ACTOR_STATE = 0x1100,
    ACTOR_CADENCE = 0x1000,
    CADENCE_PAUSED = 0x80,
    ACTOR_BEATEN = 5,
    WEAPON_SLOT = 2,
    GEAR_SLOTS = 4,
    STAT_COUNT = 7,
    EVADE = 4,
    ELEMENTS = 4,
    ELEMENT_NORMAL = 4,
};

const CtSanctumItem *sanctum_item(unsigned item)
{
    unsigned place = item < sizeof ct_sanctum_item_places ? ct_sanctum_item_places[item] : 0;

    return place ? ct_sanctum_items + place - 1 : 0;
}

unsigned sanctum_native_item(unsigned packed_id)
{
    for (unsigned index = 0; index < ct_sanctum_item_id_count; ++index) {
        if (ct_sanctum_item_ids[index][0] == packed_id) {
            return ct_sanctum_item_ids[index][1];
        }
    }
    return 0;
}

unsigned sanctum_weapon_look(unsigned weapon)
{
    const CtSanctumItem *item = sanctum_item(weapon);
    return item && item->look ? item->look : weapon;
}

/* FD:B14D adds one amount to the flagged stats, under the same ceilings. */
static void add_stats(CtBattleStats *stats, unsigned flags, unsigned amount)
{
    static const uint8_t caps[STAT_COUNT] = {99, 16, 99, 99, 255, 99, 99};
    uint8_t *values[STAT_COUNT] = {
        &stats->power, &stats->speed, &stats->vigor,         &stats->hit,
        &stats->evade, &stats->magic, &stats->magic_defence,
    };

    for (unsigned stat = 0; stat < STAT_COUNT; ++stat) {
        if (flags & (0x80u >> stat)) {
            unsigned value = *values[stat] + amount;
            *values[stat] = (uint8_t)(value > caps[stat] ? caps[stat] : value);
        }
    }
}

/* Halve the four elements: a resistance is the divisor of the damage's four. */
static void halve_elements(CtBattleStats *stats)
{
    for (unsigned element = 0; element < ELEMENTS; ++element) {
        stats->resistance[element] = (uint8_t)(stats->resistance[element] + ELEMENT_NORMAL);
    }
}

void sanctum_equipment_stats(CtBattleStats *stats)
{
    for (unsigned slot = 0; slot < GEAR_SLOTS; ++slot) {
        const CtSanctumItem *item = sanctum_item(stats->equipment[slot]);
        if (!item) {
            continue;
        }
        add_stats(stats, item->stat_flags, item->stat_amount);
        if (slot == WEAPON_SLOT) {
            stats->weapon = item->common.defence;
            stats->critical_rate = item->common.chance;
        }
        if (item->common.effect == CT_GEAR_ELEMENTS) {
            halve_elements(stats);
        }
        if (slot < WEAPON_SLOT) {
            uint8_t *flags = item->row[0] ? battle_stat_byte(stats, item->row[0]) : 0;
            if (flags) {
                *flags |= item->row[1];
            }
        }
    }
}

unsigned sanctum_equipment_defence(const CtBattleStats *stats)
{
    unsigned defence = 0;

    for (unsigned slot = 0; slot < WEAPON_SLOT; ++slot) {
        const CtSanctumItem *item = sanctum_item(stats->equipment[slot]);
        if (item) {
            defence += item->common.defence;
        }
    }
    return defence;
}

const EventShopCatalog *sanctum_shop(unsigned shop)
{
    unsigned index = shop - CT_SANCTUM_FIRST_SHOP;
    return index < CT_SANCTUM_SHOPS ? ct_sanctum_shops + index : 0;
}

uint8_t *sanctum_chest_byte(uint8_t *system, unsigned chest)
{
    if (chest >= CT_VORTEX_FIRST_CHEST) {
        return system + CT_VORTEX_CHEST_OFFSET + (chest - CT_VORTEX_FIRST_CHEST) / 8;
    }
    return system + CT_SANCTUM_CHEST_OFFSET + (chest - CT_SANCTUM_FIRST_CHEST) / 8;
}

uint8_t *sanctum_encounter_byte(uint8_t *system, unsigned encounter, unsigned *mask)
{
    unsigned base = CT_SANCTUM_ENCOUNTER_OFFSET;

    if (encounter >= ct_sanctum_first_vortex_encounter) {
        encounter -= ct_sanctum_first_vortex_encounter;
        base = CT_VORTEX_ENCOUNTER_OFFSET;
    }
    *mask = 1u << (encounter % 8);
    return system + base + encounter / 8;
}

static int cleared(const EventVm *v, unsigned encounter)
{
    unsigned mask;
    const uint8_t *saved = sanctum_encounter_byte((uint8_t *)v->system, encounter, &mask);

    return (*saved & mask) != 0;
}

static int fights(const CtSanctumEncounter *encounter, unsigned object)
{
    for (unsigned index = 0; index < CT_SANCTUM_ENCOUNTER_ACTORS; ++index) {
        if (object && encounter->actors[index] == object) {
            return 1;
        }
    }
    return 0;
}

int sanctum_enemy_cleared(const EventVm *v, unsigned object)
{
    int found = 0;

    for (unsigned index = 0; index < ct_sanctum_encounter_count; ++index) {
        const CtSanctumEncounter *encounter = ct_sanctum_encounters + index;
        if (encounter->scene == v->scene && fights(encounter, object)) {
            if (!cleared(v, index)) {
                return 0;
            }
            found = 1;
        }
    }
    return found;
}

int sanctum_fight_cleared(const EventVm *v, unsigned object, unsigned function)
{
    /* The rows are in scene order, and every script call in the game asks. */
    if (v->scene < ct_sanctum_encounters[0].scene) {
        return 0;
    }
    for (unsigned index = 0; index < ct_sanctum_encounter_count; ++index) {
        const CtSanctumEncounter *encounter = ct_sanctum_encounters + index;
        if (encounter->scene == v->scene && encounter->object == object &&
            encounter->function == function) {
            return cleared(v, index);
        }
    }
    return 0;
}

/* battle_finish hides and pauses a beaten enemy; one that is left standing keeps running. */
static int beaten(const EventVm *v, const CtSanctumEncounter *encounter)
{
    for (unsigned index = 0; index < CT_SANCTUM_ENCOUNTER_ACTORS && encounter->actors[index];
         ++index) {
        unsigned actor = encounter->actors[index];
        if (v->system[ACTOR_STATE + actor * 2] != ACTOR_BEATEN || v->actors[actor].visible ||
            !(v->system[ACTOR_CADENCE + actor * 2] & CADENCE_PAUSED)) {
            return 0;
        }
    }
    return 1;
}

/* Whether the encounter's battle function is the last of its object to start before pc. */
static int holds(const EventVm *v, const CtSanctumEncounter *encounter, unsigned pc)
{
    enum { FUNCTIONS = 16 };

    const uint16_t *functions = v->program->functions + encounter->battle_object * FUNCTIONS;
    unsigned start = functions[encounter->battle_function];

    if (start > pc) {
        return 0;
    }
    for (unsigned index = 0; index < FUNCTIONS; ++index) {
        if (functions[index] > start && functions[index] <= pc) {
            return 0;
        }
    }
    return 1;
}

void sanctum_battle_finished(EventVm *v, unsigned object, unsigned pc)
{
    for (unsigned index = 0; index < ct_sanctum_encounter_count; ++index) {
        const CtSanctumEncounter *encounter = ct_sanctum_encounters + index;
        if (encounter->scene == v->scene && encounter->battle_object == object &&
            holds(v, encounter, pc) && beaten(v, encounter)) {
            unsigned mask;
            uint8_t *saved = sanctum_encounter_byte(v->system, index, &mask);

            *saved |= (uint8_t)mask;
        }
    }
}
