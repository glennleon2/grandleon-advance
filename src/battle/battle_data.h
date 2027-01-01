#ifndef CTA_BATTLE_DATA_H
#define CTA_BATTLE_DATA_H
#include <stdint.h>
#include "byte_access.h"
#include "settings.h"

/* Generated from the verified local USA ROM. Kept in ROM, never copied
   into scarce work RAM. The original CC bank keeps AI's 16-bit pointers valid.
   Table locations were checked against BelthasarProject 9dcdf626, src/battle/battle.c
   and src/menu.c (MIT, third_party/belthasar/LICENSE). */
extern const uint8_t ct_battle_bank_cc[65536];

/* Bank E4 is stored as the two spans the cartridge reads; nothing reads the
   rest. tools/extract_battle_assets.py proves every address the pose readers
   can form lies in the first.
   E4:2600-D05F  the animation pointer words (E4:2600, E4:2800), pose rows
                 from E4:3000 and dwell rows from E4:A800 (zeros from E4:CC58);
   E4:F600-FFFF  one 10-byte record per enemy sprite (sprite id - 256). */
enum {
    CT_BATTLE_E4_ANIMATION = 0x2600,
    CT_BATTLE_E4_ANIMATION_END = 0xD060,
    CT_BATTLE_E4_RECORD_BYTES = 10
};

extern const uint8_t ct_battle_e4_animation[CT_BATTLE_E4_ANIMATION_END - CT_BATTLE_E4_ANIMATION];
extern const uint8_t ct_battle_e4_records[256 * CT_BATTLE_E4_RECORD_BYTES];
/* The byte at E4:address, inside the animation span. */
#define ct_battle_e4(address)  (ct_battle_e4_animation[(address) - CT_BATTLE_E4_ANIMATION])
/* The E4:F600 record of enemy sprite index i (sprite id - 256). */
#define ct_battle_e4_record(i) (ct_battle_e4_records + (i) * CT_BATTLE_E4_RECORD_BYTES)
extern const uint8_t ct_battle_rng[256];              /* FD:BA61 */
extern const uint8_t ct_battle_ai_action_lengths[23]; /* FD:BA4A */

/* The attract demo's battle records, FD:B957[7E:29AC]: one 21-byte image of
   the action queue (7E:93EE, seven bytes per member) each. */
enum { CT_BATTLE_DEMO_RECORDS = 3, CT_BATTLE_DEMO_RECORD_BYTES = 21 };

extern const uint8_t ct_battle_demo_records[CT_BATTLE_DEMO_RECORDS * CT_BATTLE_DEMO_RECORD_BYTES];

/* FD:B99C[7E:29AC]: the demo party's HP, max HP, MP and max MP, 8-byte
   entries; records start 56 bytes apart and each is read as eight entries. */
enum {
    CT_BATTLE_DEMO_PARTY_STRIDE = 56,
    CT_BATTLE_DEMO_PARTY_ENTRIES = 8,
    CT_BATTLE_DEMO_PARTY_BYTES = (CT_BATTLE_DEMO_RECORDS - 1) * CT_BATTLE_DEMO_PARTY_STRIDE +
        CT_BATTLE_DEMO_PARTY_ENTRIES * 8
};

extern const uint8_t ct_battle_demo_party[CT_BATTLE_DEMO_PARTY_BYTES];

/* Enemy, item and tech names under the Chrono Trigger DS names, which run
   longer than the ROM's 11-byte fields (tools/ds_names.py). */
enum { CT_BATTLE_NAME_BYTES = 18 };

extern const char ct_battle_enemy_names[256][CT_BATTLE_NAME_BYTES];

/* The Chrono Trigger DS names of enemies whose names the SNES leaves blank. */
enum { CT_BATTLE_PART_NAMES = 17 };

typedef struct CtBattlePartName {
    uint8_t enemy;
    char name[CT_BATTLE_NAME_BYTES];
} CtBattlePartName;

extern const CtBattlePartName ct_battle_part_names[CT_BATTLE_PART_NAMES];

/* Tech numbers: singles from 1, then fifteen pairs' three doubles, then the triples. */
enum { CT_TECH_FIRST_DUAL = 0x39, CT_TECH_FIRST_TRIPLE = 0x66, CT_TECH_END = 0x75 };

extern const char ct_battle_tech_names[117][CT_BATTLE_NAME_BYTES];
extern const char *const ct_snes_enemy_names[256], *const ct_snes_tech_names[117];

/* Shared by the field list, target picker, battle commands and learned-tech notice. */
static inline const char *battle_tech_name(const uint8_t *system, unsigned tech)
{
    return settings_get(system, CT_SETTING_SCRIPT) && ct_snes_tech_names[tech]
               ? ct_snes_tech_names[tech]
               : ct_battle_tech_names[tech];
}

/* Descriptions (Skill/Item Info), indexed by item ID and tech ID, with their
   abbreviations written out (tools/battle_text.py). */
enum { CT_BATTLE_DESCRIPTION_BYTES = 40 };

extern const char ct_battle_item_descs[242][CT_BATTLE_DESCRIPTION_BYTES];
extern const char ct_battle_tech_descs[118][CT_BATTLE_DESCRIPTION_BYTES];

/* The Gold Rock, Hero Medal and final triple tech name the sword explicitly. */
static inline const char *battle_description(const uint8_t *system, int item, unsigned id)
{
    if (settings_get(system, CT_SETTING_SCRIPT)) {
        if (item && id == 178) {
            return "Invokes triple tech \"Mastermune\"";
        }
        if (item && id == 179) {
            return "Ups critical hit rate of Masamune";
        }
        if (!item && id == 116) {
            return "Physical attack with New Masamune";
        }
    }
    return item ? ct_battle_item_descs[id] : id < 118 ? ct_battle_tech_descs[id] : "";
}

/* Battle messages (CC:CBC9): enemy-tech name boxes and announcements, by
   the id an enemy's tech record carries. 127 is the heart, ` the note. */
enum { CT_BATTLE_MESSAGE_COUNT = 227 };

extern const char ct_battle_messages[CT_BATTLE_MESSAGE_COUNT][48];

/* Battle system messages (CE:EF11), opened by CD/01B3 with the sound
   D1:EE99[id] (FF none). Byte 1F stands for the item name, 0E for a number. */
enum {
    CT_BATTLE_TEXT_ITEM = 0x1F,
    CT_BATTLE_SYSTEM_GOT_ITEM = 3,
    CT_BATTLE_SYSTEM_THOUGHT_COUNTED = 13,
    CT_BATTLE_SYSTEM_MESSAGE_COUNT = 14
};

extern const char ct_battle_system_messages[CT_BATTLE_SYSTEM_MESSAGE_COUNT][40];

/* Byte records deliberately preserve the ROM layout, with no C packing or
   alignment assumptions. Use ct_battle_u16 for little-endian words. */
static inline uint16_t ct_battle_u16(const uint8_t *p)
{
    return (uint16_t)load16(p);
}

/* The ROM's 11-byte tech names. Magic techs start with this type icon, a star. */
#define ct_battle_tech_sources ((const uint8_t (*)[11])(ct_battle_bank_cc + 0x15C4))

enum { CT_BATTLE_MAGIC_ICON = 0x2F };

#define ct_battle_pc_sheets          ((const uint8_t (*)[80])(ct_battle_bank_cc + 0x0000))
#define ct_battle_weapons            ((const uint8_t (*)[5])(ct_battle_bank_cc + 0x0262))
#define ct_battle_armor              ((const uint8_t (*)[3])(ct_battle_bank_cc + 0x047E))
#define ct_battle_helmets            ((const uint8_t (*)[3])(ct_battle_bank_cc + 0x04E1))
#define ct_battle_accessories        ((const uint8_t (*)[4])(ct_battle_bank_cc + 0x052C))
#define ct_battle_item_amounts       ((const uint8_t (*)[4])(ct_battle_bank_cc + 0x05CC))
#define ct_battle_weapon_bonuses     ((const uint8_t (*)[6])(ct_battle_bank_cc + 0x06A4))
#define ct_battle_armor_bonuses      ((const uint8_t (*)[6])(ct_battle_bank_cc + 0x08C0))
#define ct_battle_helmet_bonuses     ((const uint8_t (*)[6])(ct_battle_bank_cc + 0x0986))
#define ct_battle_item_battle        ((const uint8_t (*)[3])(ct_battle_bank_cc + 0x0ABC))
#define ct_battle_item_targets       (ct_battle_bank_cc + 0x1BB5)
#define ct_battle_pc_actions         ((const uint8_t (*)[11])(ct_battle_bank_cc + 0x1BEB))
#define ct_battle_pc_attacks         ((const uint8_t (*)[12])(ct_battle_bank_cc + 0x213F))
#define ct_battle_tech_mp            (ct_battle_bank_cc + 0x253B)
#define ct_battle_pc_action_selector (ct_battle_bank_cc + 0x2583)
#define ct_battle_hp_growth          ((const uint8_t (*)[8])(ct_battle_bank_cc + 0x258A))
#define ct_battle_mp_growth          ((const uint8_t (*)[8])(ct_battle_bank_cc + 0x25C2))
#define ct_battle_stat_growth        ((const uint8_t (*)[7])(ct_battle_bank_cc + 0x25FA))
#define ct_battle_xp_thresholds      (ct_battle_bank_cc + 0x2632)
#define ct_battle_tech_tp            (ct_battle_bank_cc + 0x26FA)
#define ct_battle_tech_ranges        ((const uint8_t (*)[2])(ct_battle_bank_cc + 0x276A))
#define ct_battle_stat_bonus         ((const uint8_t (*)[2])(ct_battle_bank_cc + 0x29D7))
#define ct_battle_reload             ((const uint8_t (*)[16])(ct_battle_bank_cc + 0x2E31))
#define ct_battle_enemy_stats        ((const uint8_t (*)[23])(ct_battle_bank_cc + 0x4700))
#define ct_battle_rewards            ((const uint8_t (*)[7])(ct_battle_bank_cc + 0x5E00))
#define ct_battle_tech_actions       ((const uint8_t (*)[11])(ct_battle_bank_cc + 0x6FCA))
#define ct_battle_tech_attacks       ((const uint8_t (*)[12])(ct_battle_bank_cc + 0x7AC9))
#define ct_battle_enemy_actions      ((const uint8_t (*)[11])(ct_battle_bank_cc + 0x88CA))
#define ct_battle_enemy_attacks      ((const uint8_t (*)[12])(ct_battle_bank_cc + 0x89C6))
#define ct_battle_ai_pointers        (ct_battle_bank_cc + 0x8B08)

/* Enemy stats: HP word 0; level2; flags3..7; stamina8; speed9; magic10;
   hit11; evade12; magic defence13; attack14; physical defence15;
   elemental resistances16..19; battle flags20..21; alternate attack selector22.
   Rewards: XP word0, gold word2, item4, charm5, TP6.
   PC sheets: current/max HP3/5, current/max MP7/9; power11, stamina12,
   speed13, magic14, hit15, evade16, magic defence17, level18, XP19..21;
   helmet39, armor40, weapon41, accessory42, remaining XP word43, TP word45. */
enum {
    CT_BATTLE_ENEMY_BLUE_IMP = 0x0C,
    CT_BATTLE_ENEMY_GATO = 0x92,
    CT_BATTLE_PC_COUNT = 7,
    CT_BATTLE_ENEMY_COUNT = 256,
    CT_BATTLE_CONSUMABLE_FIRST = 0xBC,
    CT_BATTLE_CONSUMABLE_COUNT = 54
};
#endif
