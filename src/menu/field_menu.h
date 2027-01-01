#ifndef CTA_FIELD_MENU_H
#define CTA_FIELD_MENU_H
#include "world.h"

enum {
    CT_FIELD_ROOT,
    CT_FIELD_ITEMS,
    CT_FIELD_ITEM_TARGET,
    CT_FIELD_EQUIP,
    CT_FIELD_EQUIP_LIST,
    CT_FIELD_STATUS,
    CT_FIELD_TECH,
    CT_FIELD_TECH_TARGET,
    CT_FIELD_PARTY
};

enum {
    CT_FIELD_NONE,
    CT_FIELD_SAVE,
    CT_FIELD_SETTINGS,
    CT_FIELD_CLOSE,
    CT_FIELD_MAP,
    CT_FIELD_BESTIARY
};

enum {
    CT_FIELD_OK,
    CT_FIELD_NO_EFFECT,
    CT_FIELD_UNAVAILABLE,
    CT_FIELD_EQUIPPED,
    CT_FIELD_SWAPPED,
    CT_FIELD_SAME_MEMBER,
    CT_FIELD_LOCKED,
    CT_FIELD_NO_OTHER_GEAR,
    CT_FIELD_IN_RESERVE,
    CT_FIELD_SWAP_REFUSED
};

typedef struct CtFieldMenu {
    uint32_t revision;
    uint8_t page, root, cursor, character, gear, target, picked, message;
    uint8_t selected_item, selected_tech, item_first;
    uint8_t tech_tab; /* 0 single, 1 double, 2 triple techs */
} CtFieldMenu;

extern CtFieldMenu g_field_menu;

enum { CT_FIELD_TECH_TABS = 3 };

/* Rows shown at once of the bag or a slot's candidates, and of a tab of techs. */
enum { CT_FIELD_LIST_ROWS = 9, CT_FIELD_TECH_ROWS = 8 };

/* Attack and defence, then the seven stats in the Status page's order. */
enum { CT_FIELD_STATS = 9 };

/* Opens the root page, on the last choice if `remember` and never on a barred Save. */
void field_menu_begin(CtFieldMenu *menu, WorldState *world, int remember);
/* The rows the open list page shows. */
unsigned field_menu_rows(const CtFieldMenu *m);
/* The directions that repeat while held: up and down in the pages whose lists scroll. */
uint16_t field_menu_repeating_keys(const CtFieldMenu *m);
unsigned field_menu_input(CtFieldMenu *menu, WorldState *world, uint16_t pressed);
/* C2:98A1-98B2, C2:CEDC: whether the menu's Save opens here, on a world map
   or while the party stands on a save point. */
int field_menu_can_save(const WorldState *world);
/* Lists are rebuilt from the canonical bag/sheets. No second inventory or
   permanent candidate buffer is kept. Gear order is weapon/armor/helmet/accessory. */
unsigned field_menu_items(const EventVm *vm, uint8_t out[256]);
unsigned field_menu_equipment(const EventVm *vm, unsigned pc, unsigned gear, uint8_t out[256]);
unsigned field_menu_techs(const EventVm *vm, unsigned pc, uint8_t out[8]);
/* The learned techs of a tab; doubles and triples are those `pc` takes part in. */
unsigned field_menu_tech_list(const EventVm *vm, unsigned pc, unsigned tab, uint8_t out[256]);
/* The k-th member of a double or triple tech and the MP they pay, or 255. */
unsigned field_menu_combo_member(const EventVm *vm, unsigned tech, unsigned k, unsigned *cost);
/* What `pc` pays for a tech of any tab. */
unsigned field_menu_list_cost(const EventVm *vm, unsigned pc, unsigned tech);
/* The stats with `item` in its slot, or as they are for an item no slot takes.
   The live sheet is not changed. */
void field_menu_preview(const EventVm *vm, unsigned pc, unsigned item,
                        uint8_t stats[CT_FIELD_STATS]);
/* The stats `pc` would have with nothing worn. */
void field_menu_bare_stats(const EventVm *vm, unsigned pc, uint8_t stats[CT_FIELD_STATS]);
unsigned field_menu_character(const CtFieldMenu *menu, const EventVm *vm);
unsigned field_menu_max_hp(const uint8_t sheet[80]);
void field_menu_recalculate(EventVm *vm, unsigned pc);
int field_menu_item_usable(const EventVm *vm, unsigned scene, unsigned item);
/* What an item or a tech restored; a stat it raised counts as HP. 0 when it had no effect. */
enum { CT_FIELD_RESTORED_HP = 1, CT_FIELD_RESTORED_MP = 2 };
/* Whether the item or tech being aimed goes to all three active members at once. */
int field_menu_whole_party(const CtFieldMenu *menu);
int field_menu_use_item(EventVm *vm, unsigned scene, unsigned item, unsigned target);
int field_menu_equip(EventVm *vm, unsigned pc, unsigned gear, unsigned item);
unsigned field_menu_tech_cost(const EventVm *vm, unsigned pc, unsigned tech);
/* Whether `pc` stands in one of the three active seats. */
int field_menu_active(const EventVm *vm, unsigned pc);
int field_menu_tech_usable(const EventVm *vm, unsigned pc, unsigned tech);
int field_menu_use_tech(EventVm *vm, unsigned pc, unsigned tech, unsigned target);
/* Whether the story keeps the member in `seat` from being exchanged. */
int field_menu_seat_locked(const EventVm *vm, unsigned seat);
int field_menu_swap(EventVm *vm, unsigned a, unsigned b);
#endif
