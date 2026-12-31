#include "shop.h"
#include "settings.h"
#include "shop_assets.h"
#include "battle_stats.h"
#include "arena.h"
#include "world.h"
#include <string.h>
extern EventVm *world_test_events(void);

uint32_t shop_test_count, shop_test_fail_line;
#define CHECK(c)                            \
    do {                                    \
        ++shop_test_count;                  \
        if (!(c)) {                         \
            shop_test_fail_line = __LINE__; \
            return 1;                       \
        }                                   \
    } while (0)

static uint32_t sheets_hash(const EventVm *vm)
{
    unsigned i;
    uint32_t h = 2166136261u;
    for (i = 0; i < 7 * 80; i++) {
        h = (h ^ vm->system[0x2600 + i]) * 16777619u;
    }
    return h;
}

static int arena_shop_catalog(WorldState *world)
{
    uint16_t items[256];
    EventVm *vm = &world->events;
    event_init(vm);
    vm->special_arg = CT_ARENA_SHOP_CATALOG;
    world->shop_mode = 0;
    CHECK(world_shop_items(world, items) == CT_ARENA_SUPPLY_COUNT);
    for (unsigned supply = 0; supply < CT_ARENA_SUPPLY_COUNT; ++supply) {
        CHECK(items[supply] == CT_ARENA_FIRST_SUPPLY + supply);
    }
    world->shop_mode = 1;
    vm->system[CT_ARENA_SUPPLIES] = 1;
    vm->system[CT_ARENA_SUPPLIES + 7] = 2;
    vm->system[0x2400] = 2;
    vm->system[0x2401] = 149;
    vm->system[0x2402] = CT_ARENA_ANGELS_TIARA;
    vm->system[0x2500] = vm->system[0x2501] = vm->system[0x2502] = 1;
    CHECK(world_shop_items(world, items) == 3);
    CHECK(items[0] == CT_ARENA_FIRST_SUPPLY && items[1] == CT_ARENA_FIRST_SUPPLY + 7 &&
          items[2] == 2);
    world->shop_mode = 0;
    return 0;
}

/* Left and Right turn the list by its eight rows and stop at its ends; L and R change the
   item type. */
static int shop_paging(WorldState *world)
{
    enum { STOCK = 20, BRONZE_BLADE = 2, POTION = 189, SELL = 1, OPENING = 60 };

    static const struct {
        uint16_t key;
        uint8_t cursor;
    } presses[] = {{GAME_KEY_DOWN, 1},   {GAME_KEY_RIGHT, 9}, {GAME_KEY_RIGHT, 17},
                   {GAME_KEY_RIGHT, 19}, {GAME_KEY_RIGHT, 19}, {GAME_KEY_LEFT, 11},
                   {GAME_KEY_LEFT, 3},   {GAME_KEY_LEFT, 0},  {GAME_KEY_LEFT, 0}};
    EventVm *vm = &world->events;
    unsigned i;

    event_init(vm);
    vm->special_active = 2;
    vm->special_arg = 1;
    for (i = 0; i < STOCK; i++) {
        vm->system[0x2400 + i] = i ? BRONZE_BLADE : POTION;
        vm->system[0x2500 + i] = 1;
    }
    world->special_seen = world->map_opening = world->map_closing = world->map_restoring = 0;
    for (i = 0; i < OPENING; i++) {
        world_tick(world, 0);
    }
    world_tick(world, GAME_KEY_SELECT);
    CHECK(world->shop_mode == SELL && !world->shop_cursor);
    for (i = 0; i < sizeof(presses) / sizeof(presses[0]); i++) {
        world_tick(world, 0);
        world_tick(world, presses[i].key);
        CHECK(world->shop_cursor == presses[i].cursor && world->shop_type == SHOP_TYPE_ALL);
    }
    world_tick(world, 0);
    world_tick(world, GAME_KEY_R);
    CHECK(world->shop_type == SHOP_TYPE_CONSUMABLE && !world->shop_cursor);
    vm->special_active = 0;
    world->shop_mode = world->shop_type = 0;
    return 0;
}

/* In the Arena's shop L and R turn between the stock and the monster, whose
   page takes no other button than B. The list keeps its place. */
static int arena_shop_pages(WorldState *world)
{
    enum { OPENING = 60, MARKED = 2 };

    EventVm *vm = &world->events;

    event_init(vm);
    vm->special_active = 2;
    vm->special_arg = CT_ARENA_SHOP_CATALOG;
    world->special_seen = world->map_opening = world->map_closing = world->map_restoring = 0;
    for (unsigned frame = 0; frame < OPENING; ++frame) {
        world_tick(world, 0);
    }
    CHECK(world->shop_page == SHOP_PAGE_STOCK);
    for (unsigned press = 0; press < MARKED; ++press) {
        world_tick(world, GAME_KEY_DOWN);
        world_tick(world, 0);
    }
    world_tick(world, GAME_KEY_R);
    CHECK(world->shop_page == SHOP_PAGE_MONSTER && !world->shop_bar);
    world_tick(world, 0);
    world_tick(world, GAME_KEY_DOWN | GAME_KEY_A | GAME_KEY_SELECT);
    CHECK(world->shop_cursor == MARKED && !world->shop_quantity && !world->shop_mode &&
          !vm->special_result);
    world_tick(world, 0);
    world_tick(world, GAME_KEY_L);
    CHECK(world->shop_page == SHOP_PAGE_STOCK && world->shop_cursor == MARKED &&
          world->shop_type == SHOP_TYPE_ALL);
    world_tick(world, 0);
    world_tick(world, GAME_KEY_L);
    world_tick(world, 0);
    world_tick(world, GAME_KEY_B);
    CHECK(world->map_closing);
    vm->special_active = 0;
    world->map_closing = world->shop_page = world->shop_mode = world->shop_type = 0;
    return 0;
}

/* The limits of DS overlay 13:02144A10, on the SNES catalog and the Arena's. */
/* Added weapons carry the icon of their owner's weapons, other added gear that of its slot. */
static int added_gear_icons(void)
{
    static const struct {
        uint8_t item, icon;
    } gear[] = {
        {0x56, 0x20}, /* Icewyrm, Crono */
        {0x1B, 0x21}, /* Stardust Bow, Marle */
        {0x2D, 0x21}, /* Venus Bow, Marle */
        {0x2A, 0x22}, /* Turboshot, Lucca */
        {0x3A, 0x23}, /* Dragon Arm, Robo */
        {0x57, 0x24}, /* Dinoblade, Frog */
        {0x58, 0x26}, /* Judgment Scythe, Magus */
        {0x2B, 0x28}, /* Reptite Dress */
        {0x2C, 0x27}, /* Reptite Tiara */
        {0x1C, 0x29}, /* Dragon's Tear */
        {0xE8, 0},    /* Golden Sand */
    };

    for (unsigned i = 0; i < sizeof(gear) / sizeof(gear[0]); ++i) {
        CHECK(shop_item_icon(gear[i].item) == gear[i].icon);
    }
    return 0;
}

static int shop_quantity_limits(EventVm *vm)
{
    enum { POTION = 189, BRONZE_BLADE = 2, POTION_SHOP = 0x91 };

    event_init(vm);
    battle_stats_new_game(vm);
    vm->special_active = 2;
    vm->special_arg = POTION_SHOP;
    vm->global[0x1CD] = 0;
    vm->global[0x1CE] = 1;
    vm->system[0x2C53] = 105;
    vm->system[0x2C54] = vm->system[0x2C55] = 0;
    CHECK(event_shop_price(vm, POTION, 0) == 10 && event_shop_limit(vm, POTION, 0) == 10);
    CHECK(event_shop_buy(vm, POTION, 10) && event_gold(vm) == 5);
    CHECK(event_shop_limit(vm, POTION, 0) == 0);
    CHECK(event_shop_limit(vm, POTION, 1) == 10);
    vm->system[0x2C54] = 0x80;
    CHECK(event_shop_limit(vm, POTION, 0) == 89);
    /* Worn copies count towards the 99. */
    vm->system[0x2600 + 0x29] = BRONZE_BLADE;
    vm->system[0x2C55] = 0x20;
    CHECK(event_shop_limit(vm, BRONZE_BLADE, 0) == 98);
    /* A sale stops at the gold ceiling: 9,999,999 less 12 G is two at 5 G. */
    vm->system[0x2C53] = 0x73;
    vm->system[0x2C54] = 0x96;
    vm->system[0x2C55] = 0x98;
    CHECK(event_shop_limit(vm, POTION, 1) == 2);
    vm->special_arg = CT_ARENA_SHOP_CATALOG;
    vm->system[CT_ARENA_SUPPLIES] = 90;
    CHECK(event_shop_limit(vm, CT_ARENA_FIRST_SUPPLY, 0) == 9);
    CHECK(event_shop_limit(vm, CT_ARENA_FIRST_SUPPLY, 1) == 0);
    vm->system[0x2C55] = 0;
    CHECK(event_shop_limit(vm, CT_ARENA_FIRST_SUPPLY, 1) == 90);
    return 0;
}

static int shop_item_types(WorldState *world)
{
    uint16_t items[256];
    EventVm *vm = &world->events;

    CHECK(shop_item_type(189) == SHOP_TYPE_CONSUMABLE && shop_item_type(1) == SHOP_TYPE_WEAPON);
    CHECK(shop_item_type(124) == SHOP_TYPE_HELM && shop_item_type(0x5B) == SHOP_TYPE_ARMOR);
    CHECK(shop_item_type(149) == SHOP_TYPE_ACCESSORY && shop_item_type(0xD0) == SHOP_TYPE_KEY);
    CHECK(shop_item_type(0xBC) == SHOP_TYPE_WEAPON && shop_item_type(0xFB) == SHOP_TYPE_CONSUMABLE);
    CHECK(shop_item_type(0xFD) == SHOP_TYPE_ARMOR && shop_item_type(0xE8) == SHOP_TYPE_KEY);
    CHECK(shop_item_type(CT_ARENA_FIRST_SUPPLY) == SHOP_TYPE_CONSUMABLE);
    event_init(vm);
    vm->special_arg = CT_ARENA_SHOP_CATALOG;
    world->shop_mode = 1;
    vm->system[CT_ARENA_SUPPLIES] = 1;
    vm->system[0x2400] = 2;
    vm->system[0x2500] = 1;
    world->shop_type = SHOP_TYPE_WEAPON;
    CHECK(world_shop_shelf(world, items) == 1 && items[0] == 2);
    world->shop_type = SHOP_TYPE_CONSUMABLE;
    CHECK(world_shop_shelf(world, items) == 1 && items[0] == CT_ARENA_FIRST_SUPPLY);
    world->shop_type = SHOP_TYPE_HELM;
    CHECK(world_shop_shelf(world, items) == 0);
    world->shop_mode = world->shop_type = 0;
    return 0;
}

static int arena_shop_transactions(EventVm *vm)
{
    enum { SLOPS_GUIDE = 279, DISCOVERY_OFFSET = 0x2F30 };

    event_init(vm);
    vm->special_active = 2;
    vm->special_arg = CT_ARENA_SHOP_CATALOG;
    vm->global[0x1CD] = vm->global[0x1CE] = 0;
    CHECK(event_shop_price(vm, CT_ARENA_FIRST_SUPPLY, 0) == 100);
    CHECK(event_shop_price(vm, CT_ARENA_FIRST_SUPPLY + 7, 0) == 500);
    CHECK(!strcmp(shop_item_name(vm->system, CT_ARENA_FIRST_SUPPLY), "Slops"));
    CHECK(shop_gear_class(CT_ARENA_FIRST_SUPPLY) == 4);
    CHECK(event_shop_buy(vm, CT_ARENA_FIRST_SUPPLY, 3));
    CHECK(event_gold(vm) == 100 && event_item_count(vm, CT_ARENA_FIRST_SUPPLY) == 3);
    CHECK(vm->system[DISCOVERY_OFFSET + (SLOPS_GUIDE >> 3)] & (1u << (SLOPS_GUIDE & 7)));
    CHECK(!event_shop_buy(vm, CT_ARENA_FIRST_SUPPLY + 1, 1));
    CHECK(vm->special_result == EVENT_SHOP_NO_GOLD && event_gold(vm) == 100);
    CHECK(event_shop_sell(vm, CT_ARENA_FIRST_SUPPLY, 2));
    CHECK(event_gold(vm) == 200 && event_item_count(vm, CT_ARENA_FIRST_SUPPLY) == 1);
    CHECK(!event_shop_sell(vm, CT_ARENA_FIRST_SUPPLY, 2));
    CHECK(event_gold(vm) == 200 && event_item_count(vm, CT_ARENA_FIRST_SUPPLY) == 1);
    vm->system[CT_ARENA_SUPPLIES] = CT_ARENA_SUPPLY_LIMIT;
    CHECK(!event_shop_buy(vm, CT_ARENA_FIRST_SUPPLY, 1));
    CHECK(vm->special_result == EVENT_SHOP_FULL && event_gold(vm) == 200);
    CHECK(!event_shop_buy(vm, CT_ARENA_FIRST_SUPPLY + CT_ARENA_SUPPLY_COUNT, 1));
    CHECK(!event_shop_buy(vm, 189, 1));
    vm->system[0x2400] = 73;
    vm->system[0x2500] = 1;
    CHECK(event_shop_price(vm, 73, 1) == 0);
    CHECK(event_shop_sell(vm, 73, 1));
    CHECK(!event_item_count(vm, 73) && event_gold(vm) == 200);
    vm->system[0x2400] = CT_ARENA_ANGELS_TIARA;
    vm->system[0x2500] = 1;
    CHECK(!event_shop_sell(vm, CT_ARENA_ANGELS_TIARA, 1));
    CHECK(vm->special_result == EVENT_SHOP_PROTECTED);
    vm->system[0x2C53] = 0x7F;
    vm->system[0x2C54] = 0x96;
    vm->system[0x2C55] = 0x98;
    CHECK(!event_shop_sell(vm, CT_ARENA_FIRST_SUPPLY, 1));
    CHECK(event_gold(vm) == 9999999 && event_item_count(vm, CT_ARENA_FIRST_SUPPLY) == 99);
    CHECK(vm->special_result == EVENT_SHOP_FULL);
    CHECK((vm->system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_REWARDS] &
           (CT_ARENA_SAVE_FEE | CT_ARENA_SAVE_PRIZE)) == (CT_ARENA_SAVE_FEE | CT_ARENA_SAVE_PRIZE));
    vm->global[0x1CD] = 1;
    vm->global[0x1CE] = 1;
    CHECK(event_shop_price(vm, CT_ARENA_FIRST_SUPPLY, 0) == 101);
    vm->special_active = 0;
    CHECK(!event_shop_buy(vm, CT_ARENA_FIRST_SUPPLY, 1));
    CHECK(!event_shop_sell(vm, CT_ARENA_FIRST_SUPPLY, 1));
    return 0;
}

uint32_t shop_run_tests(void)
{
    EventVm *vm = world_test_events();
    CtShopPreview p;
    CtShopStats s;
    uint8_t sheet[80];
    unsigned i;
    uint32_t before;
    shop_test_count = shop_test_fail_line = 0;
    CHECK(!arena_shop_catalog((WorldState *)vm));
    CHECK(!arena_shop_pages((WorldState *)vm));
    CHECK(!arena_shop_transactions(vm));
    CHECK(!shop_item_types((WorldState *)vm));
    CHECK(!added_gear_icons());
    CHECK(!shop_quantity_limits(vm));
    CHECK(!shop_paging((WorldState *)vm));
    event_init(vm);
    CHECK(!strcmp(shop_item_name(vm->system, 0xBD), "Potion"));
    settings_set(vm->system, CT_SETTING_SCRIPT, 1);
    CHECK(!strcmp(shop_item_name(vm->system, 0xBD), "Tonic"));
    CHECK(!strcmp(shop_item_name(vm->system, 0xBE), "Mid Tonic"));
    CHECK(!strcmp(shop_item_name(vm->system, 1), "Wood Sword"));
    CHECK(!strcmp(shop_item_name(vm->system, 0x3D), "Grandleon"));
    CHECK(!strcmp(shop_item_name(vm->system, CT_ARENA_ANGELS_TIARA), "Angel's Tiara"));
    CHECK(!strcmp(shop_item_name(vm->system, CT_ARENA_FIRST_SUPPLY), "Slops"));
    settings_set(vm->system, CT_SETTING_SCRIPT, 0);
    CHECK(!strcmp(shop_item_name(vm->system, 1), "Wooden Sword"));
    battle_stats_new_game(vm);
    for (i = 0; i < 9; i++) {
        vm->system[0x2980 + i] = 0xFF;
    }
    vm->system[0x2980] = 0;
    vm->system[0x2981] = 1;
    /* CC:0000 templates, C2:916E's menu display formulas: the example's
       Iron Blade preview is10; Marle's Ribbon makes Bronze Bow display8. */
    s = shop_stats(vm->system + 0x2600);
    CHECK(s.attack == 8 && s.defence == 16);
    s = shop_stats(vm->system + 0x2650);
    CHECK(s.attack == 8 && s.defence == 14);
    before = sheets_hash(vm);
    p = shop_preview(vm, 0, 2);
    CHECK(p.current.attack == 8 && p.preview.attack == 10 && p.preview.defence == 16);
    CHECK(p.equippable && !p.equipped);
    p = shop_preview(vm, 0, 17);
    CHECK(!p.equippable && p.preview.attack == p.current.attack);
    p = shop_preview(vm, 1, 17);
    CHECK(p.equippable && p.equipped && p.preview.attack == 8);
    p = shop_preview(vm, 1, 18);
    CHECK(p.equippable && p.preview.attack == 16);
    CHECK(sheets_hash(vm) == before);
    CHECK(shop_equipped_count(vm, 1) == 1 && shop_equipped_count(vm, 17) == 1);
    CHECK(shop_equipped_count(vm, 124) == 2 && shop_equipped_count(vm, 0xBC) == 0);
    /* Reserve gear also counts; a corrupt duplicate slot cannot count a
       character twice. A preview never moves items out of the live bag. */
    vm->system[0x2988] = 2;
    CHECK(shop_equipped_count(vm, 124) == 3);
    vm->system[0x2987] = 0;
    CHECK(shop_equipped_count(vm, 124) == 3);
    CHECK(!shop_preview(vm, 7, 2).equippable);
    p = shop_preview(vm, 0, 0xBC);
    CHECK(!p.equippable && !p.equipped);
    /* A weaker weapon preview decreases attack, with defence untouched. */
    vm->system[0x2629] = 3;
    p = shop_preview(vm, 0, 1);
    CHECK(p.current.attack == 15 && p.preview.attack == 8 && p.preview.defence == 16);
    /* Add bonuses before applying the menu caps, with the menu's distinct
       accessory contribution to defence and its character-class formula. */
    memcpy(sheet, vm->system + 0x2600, 80);
    sheet[11] = 99;
    sheet[41] = 0;
    s = shop_stats(sheet);
    CHECK(s.attack == 132);
    memcpy(sheet, vm->system + 0x2650, 80);
    sheet[15] = 99;
    sheet[41] = 18;
    s = shop_stats(sheet);
    CHECK(s.attack == 76 && s.defence == 14);
    CHECK(!strcmp(ct_shop_names[1], "Wooden Sword") && !strcmp(ct_shop_names[2], "Bronze Blade"));
    CHECK(!strcmp(shop_item_line(149), "A simple cloth headband. Speed +1."));
    CHECK(!strcmp(shop_item_line(1), "A sturdy hardwood blade."));
    CHECK(!strcmp(shop_item_line(144), "Disgusting pants that reek of Vynega."));
    CHECK(!strcmp(shop_item_line(181), "Mayon\351's favorite bra. Magic Defense +12."));
    CHECK(!strcmp(shop_item_line(231), "The colorful feathers of a prehistoric bird."));
    CHECK(!strcmp(shop_item_line(CT_ARENA_NU_ARCANA), "A nu scroll that may cut a foe's HP to 1."));
    CHECK(!strcmp(shop_item_line(CT_ARENA_FIRST_SUPPLY + 1),
                  "Unleashes fire-based tech. (Arena only)"));
    CHECK(!shop_item_line(0)[0]);
    CHECK(!strcmp(shop_item_line(0xBC), "A scythe whose critical hits deal 4x damage."));
    CHECK(ct_shop_types[17] == 0x21);
    return 0;
}
