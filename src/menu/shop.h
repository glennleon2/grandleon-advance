#ifndef CTA_SHOP_H
#define CTA_SHOP_H
#include "event_vm.h"

typedef struct CtShopStats {
    uint8_t attack, defence;
} CtShopStats;

typedef struct CtShopPreview {
    CtShopStats current, preview;
    uint8_t equippable, equipped;
} CtShopPreview;

/* The rows of a shop's list, which are also its page. */
enum { SHOP_ROWS = 8 };

/* Return the file's translated item name, including DS-only gear and supplies. */
const char *shop_item_name(const uint8_t *system, unsigned item);
/* SNES names in bonus text where the sword and its spirits have no source tokens. */
const char *shop_snes_sword_at(const char *text, unsigned *length);
/* The SNES name of the item whose DS name begins `text`, or null; `length` gets the DS name's. */
const char *shop_snes_name_at(const char *text, unsigned *length);
/* Return weapon power or armour defence for a native inventory ID. */
/* The stats an item raises (FD:B14D flags) and by how much. */
unsigned shop_item_bonus(unsigned item, unsigned *amount);
unsigned shop_item_power(unsigned item);
/* What a native item or packed Arena supply is and does, in one line; "" for an
   unused item. */
const char *shop_item_line(unsigned item);
/* The description with the selected script's sword and tech names. */
const char *shop_display_line(const uint8_t *system, unsigned item);

/* Item-type icons are shop font codes 0x20-0x2F; dialogue text carries
   them as the single bytes 0x80-0x8F. */
enum { SHOP_ICON_FIRST = 0x20, SHOP_ICON_COUNT = 16, DIALOGUE_ICON_FIRST = 0x80 };

/* Return the shop font icon for an item, or a code outside the icon range. */
unsigned shop_item_icon(unsigned item);
/* Return the equipment slot, or 4 for an item that cannot be equipped. */
unsigned shop_gear_class(unsigned item);

/* The item types of the DS Item Encyclopedia, in its order. */
enum ShopItemType {
    SHOP_TYPE_CONSUMABLE,
    SHOP_TYPE_WEAPON,
    SHOP_TYPE_HELM,
    SHOP_TYPE_ARMOR,
    SHOP_TYPE_ACCESSORY,
    SHOP_TYPE_KEY,
    SHOP_TYPE_COUNT,
    /* A shop's shelf of every type at once. */
    SHOP_TYPE_ALL = SHOP_TYPE_COUNT,
};
/* Return the type of a native inventory ID or packed Arena supply. */
enum ShopItemType shop_item_type(unsigned item);
/* Test the source character mask for a piece of equipment. */
int shop_can_equip(unsigned character, unsigned item);
/* C2:916E display arithmetic. These calls never edit live character sheets. */
CtShopStats shop_stats(const uint8_t sheet[80]);
CtShopPreview shop_preview(const EventVm *vm, unsigned character, unsigned item);
unsigned shop_equipped_count(const EventVm *vm, unsigned item);
#endif
