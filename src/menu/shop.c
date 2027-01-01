#include "shop.h"
#include "settings.h"
#include "shop_assets.h"
#include "battle_data.h"
#include "arena.h"
#include "sanctum.h"
#include <string.h>

static const uint8_t sheet_offsets[4] = {0x29, 0x28, 0x27, 0x2A};

const char *shop_item_name(const uint8_t *system, unsigned item)
{
    unsigned supply = item - CT_ARENA_FIRST_SUPPLY;
    if (supply < CT_ARENA_SUPPLY_COUNT) {
        return ct_arena_supply_names[supply];
    }
    const CtArenaEquipment *gear = arena_equipment(item);
    if (gear) {
        return gear->name;
    }
    if (item >= CT_ARENA_FIRST_EQUIPMENT) {
        return "None";
    }
    return settings_get(system, CT_SETTING_SCRIPT) ? ct_shop_snes_names[item] : ct_shop_names[item];
}

static int is_letter(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

static int starts_with_name(const char *text, const char *name)
{
    while (*name) {
        if (*text++ != *name++) {
            return 0;
        }
    }
    return !((*text >= 'a' && *text <= 'z') || (*text >= 'A' && *text <= 'Z'));
}

const char *shop_snes_sword_at(const char *text, unsigned *length)
{
    if (starts_with_name(text, "Grandleon")) {
        *length = 9;
        return "Masamune";
    }
    if (starts_with_name(text, "Master Leon") || starts_with_name(text, "Grand Dream")) {
        *length = 11;
        return "Mastermune";
    }
    if (starts_with_name(text, "Gran")) {
        *length = 4;
        return "Masa";
    }
    if (starts_with_name(text, "Leon")) {
        *length = 4;
        return "Mune";
    }
    return 0;
}

const char *shop_snes_name_at(const char *text, unsigned *length)
{
    const char *found = 0;

    *length = 0;
    for (unsigned item = 1; item < CT_ARENA_FIRST_EQUIPMENT; ++item) {
        const char *name = ct_shop_names[item];
        unsigned n = 0;

        while (name[n] && name[n] == text[n]) {
            ++n;
        }
        /* A plural keeps its ending after the replaced name. */
        const char *rest = text + n + (text[n] == 's');
        if (!name[n] && n > *length && !is_letter(*rest)) {
            found = ct_shop_snes_names[item];
            *length = n;
        }
    }
    return found;
}

const char *shop_display_line(const uint8_t *system, unsigned item)
{
    if (settings_get(system, CT_SETTING_SCRIPT)) {
        const CtArenaEquipment *gear = arena_equipment(item);
        if (gear && !strcmp(gear->name, "Champion's Badge")) {
            return "Strengthens Masamune and halves MP costs.";
        }
        if (item == 178) {
            return "Allows the triple tech Mastermune.";
        }
        if (item == 179) {
            return "A hero's medal. Raises Masamune's critical rate.";
        }
    }
    return shop_item_line(item);
}

const char *shop_item_line(unsigned item)
{
    unsigned supply = item - CT_ARENA_FIRST_SUPPLY;
    if (supply < CT_ARENA_SUPPLY_COUNT) {
        return ct_arena_supply_lines[supply];
    }
    const CtArenaEquipment *gear = arena_equipment(item);
    return gear ? gear->line : item < CT_ARENA_FIRST_EQUIPMENT ? ct_shop_lines[item] : "";
}

/* The icon of the weapons that the first member of an equip mask carries. */
static unsigned weapon_icon(unsigned equip_mask)
{
    /* The masks run from Crono's bit down to Magus's, as the icons run up: blade, bow, gun,
       arm, broadsword, fist, scythe. */
    enum { BLADE_ICON = 0x20, SCYTHE_ICON = 0x26, CRONO = 0x80 };

    unsigned icon = BLADE_ICON;

    while (icon < SCYTHE_ICON && !(equip_mask & (CRONO >> (icon - BLADE_ICON)))) {
        ++icon;
    }
    return icon;
}

unsigned shop_item_icon(unsigned item)
{
    enum { TONIC_ITEM = 0xBD, HELM_ICON = 0x27, ARMOR_ICON = 0x28, RING_ICON = 0x29 };

    /* Added gear carries the icon of its slot (its owner's weapon, armour, helmet or
       accessory), as the original names of those classes do. */
    static const uint8_t gear_class_icons[4] = {0, ARMOR_ICON, HELM_ICON, RING_ICON};
    const CtArenaEquipment *gear = arena_equipment(item);
    if (item - CT_ARENA_FIRST_SUPPLY < CT_ARENA_SUPPLY_COUNT) {
        return ct_shop_types[TONIC_ITEM];
    }
    if (gear) {
        if (gear->item_class == 0) {
            return weapon_icon(gear->equip_mask);
        }
        return gear->item_class < 4 ? gear_class_icons[gear->item_class] : 0;
    }
    return item < CT_ARENA_FIRST_EQUIPMENT ? ct_shop_types[item] : 0;
}

unsigned shop_item_power(unsigned item)
{
    const CtArenaEquipment *gear = arena_equipment(item);
    return gear ? gear->defence : item < 148 ? ct_shop_power[item] : 0;
}

unsigned shop_gear_class(unsigned item)
{
    const CtArenaEquipment *gear = arena_equipment(item);
    return gear ? gear->item_class : item && item < 188 ? event_items[item].item_class : 4;
}

enum ShopItemType shop_item_type(unsigned item)
{
    enum { FIRST_KEY_ITEM = 0xD0, SWEET_BANANA = 0xFB, GEAR_CLASSES = 4 };

    static const uint8_t gear_types[GEAR_CLASSES] = {
        SHOP_TYPE_WEAPON,
        SHOP_TYPE_ARMOR,
        SHOP_TYPE_HELM,
        SHOP_TYPE_ACCESSORY,
    };
    unsigned gear = shop_gear_class(item);

    if (gear < GEAR_CLASSES) {
        return (enum ShopItemType)gear_types[gear];
    }
    return item >= FIRST_KEY_ITEM && item < CT_ARENA_FIRST_SUPPLY && item != SWEET_BANANA
               ? SHOP_TYPE_KEY
               : SHOP_TYPE_CONSUMABLE;
}

int shop_can_equip(unsigned character, unsigned item)
{
    const CtArenaEquipment *gear = arena_equipment(item);
    unsigned mask = gear ? gear->equip_mask : item < 188 ? event_items[item].equip_mask : 0;
    return character < 7 && (mask & (0x80u >> character));
}

unsigned shop_item_bonus(unsigned item, unsigned *amount)
{
    enum { ORIGINAL_ITEMS = 188, BONUSES = 23, STAT_FLAGS = 0xFE };

    const CtSanctumItem *added = sanctum_item(item);
    unsigned index = item < ORIGINAL_ITEMS ? ct_shop_bonus[item] : 0;

    if (added) {
        *amount = added->stat_amount;
        return added->stat_flags;
    }
    if (!index || index >= BONUSES) {
        *amount = 0;
        return 0;
    }
    *amount = ct_battle_stat_bonus[index][1];
    return ct_battle_stat_bonus[index][0] & STAT_FLAGS;
}

CtShopStats shop_stats(const uint8_t sheet[80])
{
    unsigned bonus[7] = {0}, stats[7], slot, k, weapon = sheet[0x29], defence = 0, attack;
    CtShopStats result;
    /* C2:9261 visits all four pieces before the capped stat pass. */
    for (slot = 0; slot < 4; slot++) {
        unsigned item = sheet[sheet_offsets[slot]], amount, flags = shop_item_bonus(item, &amount);
        if (slot == 1 || slot == 2) {
            defence += shop_item_power(item);
        }
        for (k = 0; k < 7; k++, flags = (flags << 1) & 255) {
            if (flags & 128) {
                bonus[ct_shop_stat_offsets[k] & 7] += amount;
            }
        }
    }
    for (k = 0; k < 7; k++) {
        unsigned offset = ct_shop_stat_offsets[k] & 7;
        unsigned n = sheet[11 + offset] + bonus[offset];
        stats[offset] = n > ct_shop_stat_caps[k] ? ct_shop_stat_caps[k] : n;
    }
    weapon = shop_item_power(weapon);
    if ((sheet[0] & 7) == 1 || (sheet[0] & 7) == 2) {
        attack = 2 * (stats[4] + weapon) / 3;
    } else if ((sheet[0] & 7) == 5) {
        attack = (16 * stats[0] + ct_shop_ayla_power[sheet[18] % 100]) / 9;
    } else {
        attack = (5 * weapon + 12 * stats[0]) / 9;
    }
    defence += stats[1];
    result.attack = (uint8_t)(attack > 255 ? 255 : attack);
    result.defence = (uint8_t)(defence > 255 ? 255 : defence);
    return result;
}

CtShopPreview shop_preview(const EventVm *vm, unsigned character, unsigned item)
{
    CtShopPreview preview = {{0, 0}, {0, 0}, 0, 0};
    const uint8_t *current;
    unsigned item_class;
    unsigned equipment_offset;

    if (character >= 7) {
        return preview;
    }
    current = vm->system + SAVED_SHEETS + character * 80;
    preview.current = preview.preview = shop_stats(current);
    item_class = shop_gear_class(item);
    if (item_class >= sizeof sheet_offsets) {
        return preview;
    }
    equipment_offset = sheet_offsets[item_class];
    preview.equipped = current[equipment_offset] == item;
    preview.equippable = shop_can_equip(character, item);
    if (preview.equippable && !preview.equipped) {
        uint8_t sheet[80];
        memcpy(sheet, current, sizeof sheet);
        sheet[equipment_offset] = (uint8_t)item;
        preview.preview = shop_stats(sheet);
    }
    return preview;
}

unsigned shop_equipped_count(const EventVm *vm, unsigned item)
{
    unsigned i, count = 0, seen = 0, cls;
    if ((cls = shop_gear_class(item)) >= 4) {
        return 0;
    }
    for (i = 0; i < 9; i++) {
        unsigned c = vm->system[SAVED_PARTY + i];
        if (c < 7 && !(seen & (1u << c))) {
            seen |= 1u << c;
            if (vm->system[SAVED_SHEETS + c * 80 + sheet_offsets[cls]] == item) {
                count++;
            }
        }
    }
    return count;
}
