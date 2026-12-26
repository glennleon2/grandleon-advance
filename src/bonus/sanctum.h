#ifndef CTA_SANCTUM_H
#define CTA_SANCTUM_H
#include "arena.h"
#include "battle_math.h"
#include "event_vm.h"

/* The Lost Sanctum's own rules: saved chests and cleared fights, and the
   items the DS records of the Sanctum and the Dimensional Vortex add. The
   quest line is in docs/lost-sanctum.md. */
enum {
    /* Free native save bytes after the source divergence byte. */
    CT_SANCTUM_CHEST_OFFSET = 0x2E51,
    CT_SANCTUM_FIRST_CHEST = 256,
    CT_SANCTUM_CHESTS = 64,
    CT_SANCTUM_ENCOUNTER_OFFSET = CT_SANCTUM_CHEST_OFFSET + CT_SANCTUM_CHESTS / 8,
    CT_SANCTUM_ENCOUNTER_BYTES = 12,
    /* The Dimensional Vortex's chests follow the Sanctum's in the DS records
       (320-343) but not in the save: their bytes come after the fights. */
    CT_VORTEX_CHEST_OFFSET = CT_SANCTUM_ENCOUNTER_OFFSET + CT_SANCTUM_ENCOUNTER_BYTES,
    CT_VORTEX_FIRST_CHEST = CT_SANCTUM_FIRST_CHEST + CT_SANCTUM_CHESTS,
    CT_VORTEX_CHESTS = 24,
    CT_SANCTUM_SAVED_BYTES = CT_SANCTUM_CHESTS / 8 + CT_SANCTUM_ENCOUNTER_BYTES +
        CT_VORTEX_CHESTS / 8,
    CT_SANCTUM_ENCOUNTER_ACTORS = 6,
    /* Dream service bytes, which the Vortex's scripts can write. */
    CT_VORTEX_ENCOUNTER_OFFSET = 0x2E32,
    CT_VORTEX_ENCOUNTER_BYTES = 8,
    CT_SANCTUM_FIRST_SHOP = 0x99,
    CT_SANCTUM_SHOPS = 3,
    /* An Archaeofang that has used Soul Link holds this value in its vigor byte. */
    CT_SANCTUM_LINK_SPENT = 0x63,
};

/* One ordinary fight: the function that starts it, the function that holds its
   battle opcode (often the same one) and the enemies in it. */
typedef struct CtSanctumEncounter {
    uint16_t scene;
    uint8_t object, function;
    uint8_t battle_object, battle_function;
    uint8_t actors[CT_SANCTUM_ENCOUNTER_ACTORS];
} CtSanctumEncounter;

/* `common.defence` is a weapon's attack; `common.chance` its critical rate or
   an accessory's counter rate. Bonus flags are in the FD:B14D order. `row` is
   the DS effect row: a weapon's {routine, a, b}, or the {battle-block offset,
   flags} that armour and helmets set as a fight starts; zero for none. */
typedef struct CtSanctumItem {
    CtArenaEquipment common;
    uint8_t item, look, stat_flags, stat_amount, critical_scale;
    uint8_t row[3];
} CtSanctumItem;

extern const CtSanctumEncounter ct_sanctum_encounters[];
extern const unsigned ct_sanctum_encounter_count;
/* The Dimensional Vortex's fights start here. Its scripts clear their bits on entry. */
extern const unsigned ct_sanctum_first_vortex_encounter;
extern const CtSanctumItem ct_sanctum_items[];
extern const unsigned ct_sanctum_item_count;
/* One more than an item's place in ct_sanctum_items, or 0 for an original item. */
extern const uint8_t ct_sanctum_item_places[256];
extern const uint16_t ct_sanctum_item_ids[][2];
extern const unsigned ct_sanctum_item_id_count;
extern const EventShopCatalog ct_sanctum_shops[CT_SANCTUM_SHOPS];

/* The record of an added item, or 0 for an original one. */
const CtSanctumItem *sanctum_item(unsigned item);
/* The native inventory ID of a packed DS item, or 0. */
unsigned sanctum_native_item(unsigned packed_id);
/* The weapon whose swing, sounds and colours an added weapon borrows. */
unsigned sanctum_weapon_look(unsigned weapon);
/* Weapon attack and critical rate, stat bonuses and resistances of the added gear. */
void sanctum_equipment_stats(CtBattleStats *stats);
/* Defence the added armour and helmet give. */
unsigned sanctum_equipment_defence(const CtBattleStats *stats);
/* The catalog of an added shop, or 0. */
const EventShopCatalog *sanctum_shop(unsigned shop);
/* The saved byte and bit that hold whether a fight has been won. */
uint8_t *sanctum_encounter_byte(uint8_t *system, unsigned encounter, unsigned *mask);
/* The saved byte that holds a chest's opened bit. */
uint8_t *sanctum_chest_byte(uint8_t *system, unsigned chest);
/* Whether every fight this object takes part in has been won. */
int sanctum_enemy_cleared(const EventVm *v, unsigned object);
/* Whether a script call would start a fight already won. */
int sanctum_fight_cleared(const EventVm *v, unsigned object, unsigned function);
/* Record a won fight. `pc` is the battle opcode that has just returned. */
void sanctum_battle_finished(EventVm *v, unsigned object, unsigned pc);
#endif
