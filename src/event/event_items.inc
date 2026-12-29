/* Gold, the inventory, treasure, the Arena's exchanges and shops. Part of event_vm.c. */

uint32_t event_gold(const EventVm *v)
{
    return (uint32_t)v->system[SAVED_GOLD] | ((uint32_t)v->system[SAVED_GOLD + 1] << 8) |
           ((uint32_t)v->system[SAVED_GOLD + 2] << 16);
}

static void set_gold(EventVm *v, uint32_t n)
{
    if (n > 9999999) {
        n = 9999999;
    }
    v->system[SAVED_GOLD] = (uint8_t)n;
    v->system[SAVED_GOLD + 1] = (uint8_t)(n >> 8);
    v->system[SAVED_GOLD + 2] = (uint8_t)(n >> 16);
}

/* Battle item lists look up many IDs in succession. Keep the original
   first nonempty slot semantics while scanning in fast internal RAM. */
__attribute__((section(".iwram"), target("arm"), noinline, optimize("O2"))) unsigned
event_inventory_slot(const EventVm *v, unsigned item)
{
    unsigned i;
    for (i = 0; i < 256; i++) {
        if (v->system[SAVED_ITEM_IDS + i] == item && v->system[SAVED_ITEM_COUNTS + i]) {
            return i;
        }
    }
    return 256;
}

unsigned event_item_count(const EventVm *v, unsigned item)
{
    unsigned supply = item - CT_ARENA_FIRST_SUPPLY;
    if (supply < CT_ARENA_SUPPLY_COUNT) {
        return v->system[CT_ARENA_SUPPLIES + supply];
    }
    unsigned slot = event_inventory_slot(v, item);
    return slot < 256 ? v->system[SAVED_ITEM_COUNTS + slot] : 0;
}

static unsigned receivable_slot(const EventVm *v, unsigned item)
{
    unsigned slot = event_inventory_slot(v, item);
    if (slot == 256) {
        for (slot = 0; slot < 256 && v->system[SAVED_ITEM_IDS + slot]; ++slot) {}
    }
    return slot < 256 && v->system[SAVED_ITEM_COUNTS + slot] < 99 ? slot : 256;
}

void event_arena_migrate_equipment(EventVm *v)
{
    for (unsigned index = 0; index < CT_ARENA_GEAR_COUNT; ++index) {
        uint8_t *remaining = &v->system[CT_ARENA_GEAR_OFFSET + index];
        unsigned item = CT_ARENA_FIRST_EQUIPMENT + index;
        if (!*remaining) {
            continue;
        }
        unsigned slot = receivable_slot(v, item);
        if (slot == 256) {
            continue;
        }
        uint8_t *count = &v->system[SAVED_ITEM_COUNTS + slot];
        unsigned room = 99 - *count;
        unsigned transfer = *remaining < room ? *remaining : room;
        v->system[SAVED_ITEM_IDS + slot] = (uint8_t)item;
        *count += (uint8_t)transfer;
        *remaining -= (uint8_t)transfer;
        extras_register_item(v->system + 0x2F00, item);
        v->system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_REWARDS] |= CT_ARENA_SAVE_PRIZE;
    }
}

void event_treasure_award(EventVm *v, unsigned payload, int empty)
{
    unsigned result = 2;
    if (!empty) {
        if (payload & 0x8000) {
            unsigned gold = (payload << 1) & 0xffff;
            result = 1;
            write16(v, SYS + 0x200, gold);
            set_gold(v, event_gold(v) + gold);
        } else if (payload & 0x4000) {
            return;
        } else {
            unsigned item = payload & 0x1ff, s;
            result = 0;
            if (item >= 256) {
                return;
            }
            s = receivable_slot(v, item);
            if (s < 256) {
                v->system[SAVED_ITEM_IDS + s] = (uint8_t)item;
                ++v->system[SAVED_ITEM_COUNTS + s];
            }
            write16(v, LOC, item);
        }
    }
    v->system[0x12a] = (uint8_t)result;
    v->system[0x129] = 1;
    v->dialogue_source = event_treasure_messages[result];
    v->dialogue_offset = 0;
    v->dialogue_actor = v->player_actor;
    v->dialogue_choice = 0;
    v->dialogue_op = 0xBB;
    v->dialogue_active = 1;
    page(v);
}

int event_arena_can_receive(const EventVm *v, unsigned item)
{
    return receivable_slot(v, item) < 256;
}

void event_arena_refund(EventVm *v)
{
    unsigned tier = v->system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_TIER];
    if (tier < CT_ARENA_TIERS) {
        set_gold(v, event_gold(v) + ct_arena_tier_fees[tier]);
    }
}

void event_arena_exchange(EventVm *v, unsigned item, int won)
{
    if (won) {
        if (!event_arena_can_receive(v, item)) {
            return;
        }
        uint8_t owner = v->dialogue_actor;
        event_treasure_award(v, item, 0);
        v->dialogue_actor = owner;
        extras_register_item(v->system + 0x2F00, item);
    } else {
        unsigned slot = event_inventory_slot(v, item);
        if (slot >= 256 || !v->system[SAVED_ITEM_COUNTS + slot]) {
            return;
        }
        if (!--v->system[SAVED_ITEM_COUNTS + slot]) {
            v->system[SAVED_ITEM_IDS + slot] = 0;
        }
    }
    v->system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_REWARDS] |= CT_ARENA_SAVE_PRIZE;
}

int event_arena_award(EventVm *v)
{
    const CtArenaReward *reward = arena_found(v->system);
    if (!reward) {
        return 0;
    }
    if (reward->native_item) {
        unsigned item = reward->native_item;
        if (!event_arena_can_receive(v, item)) {
            return 0;
        }
        event_treasure_award(v, item, 0);
    } else {
        unsigned offset = CT_ARENA_SUPPLIES + reward->packed_id - CT_ARENA_FIRST_SUPPLY;
        if (v->system[offset] >= CT_ARENA_SUPPLY_LIMIT) {
            return 0;
        }
        ++v->system[offset];
    }
    arena_clear_found(v->system);
    extras_register_item_index(v->system + 0x2F00, reward->guide_item);
    v->system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_REWARDS] |= CT_ARENA_SAVE_PRIZE;
    return 1;
}

void event_arena_collect(EventVm *v)
{
    enum { NOTICE_SHOWN = 0x129 };

    uint8_t owner = v->dialogue_actor;

    if (event_arena_award(v)) {
        v->dialogue_active = 0;
        v->system[NOTICE_SHOWN] = 0;
    }
    v->dialogue_actor = owner;
}

unsigned event_buy_price(const EventVm *v, unsigned item)
{
    uint32_t q, r;
    if (item >= 0xF2) {
        return 0;
    }
    q = (uint32_t)event_items[item].price *
        (v->global[STORY_PRICE_SCALE] | ((uint32_t)v->global[STORY_PRICE_SCALE + 1] << 8));
    if (q >> 24) {
        return 65000;
    }
    r = (q >> 8) & 0xFFFF;
    if (q & 255) {
        r = (r + 1) & 0xFFFF;
    }
    return r ? (unsigned)r : 1;
}

unsigned event_sell_price(unsigned item)
{
    unsigned p = item < 0xF2 ? event_items[item].price : 0;
    return (p >> 1) + (p & 1);
}

unsigned event_shop_price(const EventVm *v, unsigned item, int selling)
{
    if (v->special_arg != CT_ARENA_SHOP_CATALOG) {
        return selling ? event_sell_price(item) : event_buy_price(v, item);
    }
    if (selling) {
        unsigned supply = item - CT_ARENA_FIRST_SUPPLY;
        return supply < CT_ARENA_SUPPLY_COUNT ? ct_arena_supply_prices[supply] / 2
               : item < 256 && ct_arena_shop_sell_prices[item] != UINT16_MAX
                   ? ct_arena_shop_sell_prices[item]
                   : 0;
    }
    unsigned supply = item - CT_ARENA_FIRST_SUPPLY;
    if (supply >= CT_ARENA_SUPPLY_COUNT) {
        return 0;
    }
    /* Overlay13:02144CB8 defaults an unset multiplier to 1.0. */
    unsigned multiplier = v->global[STORY_PRICE_SCALE] | (unsigned)v->global[STORY_PRICE_SCALE + 1]
                                                             << 8;
    uint32_t scaled = (uint32_t)ct_arena_supply_prices[supply] * (multiplier ? multiplier : 256);
    if (scaled >> 24) {
        return 65000;
    }
    unsigned price = ((scaled >> 8) + ((scaled & 255) != 0)) & UINT16_MAX;
    return price ? price : 1;
}

static int shop_result(EventVm *v, unsigned result)
{
    v->special_result = (uint8_t)result;
    v->audio_command = 0xE8;
    v->audio_args[0] = (uint8_t)(result == EVENT_SHOP_OK ? 0x55 : 1);
    v->audio_serial++;
    return result == EVENT_SHOP_OK;
}

static unsigned equipped_count(const EventVm *v, unsigned item)
{
    static const uint8_t offsets[4] = {0x29, 0x28, 0x27, 0x2A};
    unsigned i, n = 0, cls = event_items[item].item_class;
    if (cls >= 4) {
        return 0;
    }
    for (i = 0; i < 9; i++) {
        unsigned pc = v->system[SAVED_PARTY + i];
        if (pc < 7 && v->system[SAVED_SHEETS + pc * 0x50 + offsets[cls]] == item) {
            n++;
        }
    }
    return n;
}

static int arena_shop_supply(EventVm *v, unsigned item, unsigned quantity, int selling)
{
    unsigned supply = item - CT_ARENA_FIRST_SUPPLY;
    if (supply >= CT_ARENA_SUPPLY_COUNT || !quantity || quantity > CT_ARENA_SUPPLY_LIMIT) {
        return shop_result(v, EVENT_SHOP_INVALID);
    }
    uint8_t *owned = v->system + CT_ARENA_SUPPLIES + supply;
    uint32_t gold = event_gold(v);
    uint32_t total = event_shop_price(v, item, selling) * quantity;
    if (selling) {
        if (*owned < quantity) {
            return shop_result(v, EVENT_SHOP_NOT_HELD);
        }
        if (total > 9999999 - gold) {
            return shop_result(v, EVENT_SHOP_FULL);
        }
        *owned -= (uint8_t)quantity;
        set_gold(v, gold + total);
    } else {
        if (*owned + quantity > CT_ARENA_SUPPLY_LIMIT) {
            return shop_result(v, EVENT_SHOP_FULL);
        }
        if (total > gold) {
            return shop_result(v, EVENT_SHOP_NO_GOLD);
        }
        *owned += (uint8_t)quantity;
        set_gold(v, gold - total);
        extras_register_item_index(v->system + 0x2F00, CT_ARENA_FIRST_SUPPLY_GUIDE + supply);
    }
    v->system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_REWARDS] |=
        CT_ARENA_SAVE_FEE | CT_ARENA_SAVE_PRIZE;
    return shop_result(v, EVENT_SHOP_OK);
}

const EventShopCatalog *event_shop_catalog(unsigned shop)
{
    enum { FIRST_SHOP = 0x80, SHOPS = sizeof(event_shops) / sizeof(event_shops[0]) };

    unsigned index = shop - FIRST_SHOP;
    return index < SHOPS ? event_shops + index : sanctum_shop(shop);
}

int event_item_sellable(unsigned item)
{
    enum { UNSELLABLE = 4 };

    return item < CT_ARENA_FIRST_EQUIPMENT && !sanctum_item(item) &&
           !(event_items[item].flags & UNSELLABLE);
}

unsigned event_shop_limit(const EventVm *v, unsigned item, int selling)
{
    enum { STACK_LIMIT = 99, GOLD_LIMIT = 9999999 };

    unsigned price = event_shop_price(v, item, selling);
    unsigned held = event_item_count(v, item);
    uint32_t funds = selling ? GOLD_LIMIT - event_gold(v) : event_gold(v);
    unsigned limit = held;

    if (!selling) {
        held += item < CT_ARENA_FIRST_EQUIPMENT ? equipped_count(v, item) : 0;
        limit = held < STACK_LIMIT ? STACK_LIMIT - held : 0;
    }
    if (price && funds / price < limit) {
        limit = funds / price;
    }
    return limit;
}

int event_shop_buy(EventVm *v, unsigned item, unsigned quantity)
{
    if (v->special_active == 2 && v->special_arg == CT_ARENA_SHOP_CATALOG) {
        return arena_shop_supply(v, item, quantity, 0);
    }
    const EventShopCatalog *catalog = event_shop_catalog(v->special_arg);
    if (v->special_active != 2 || !catalog || !item || item >= CT_ARENA_FIRST_EQUIPMENT ||
        !quantity || quantity > 99) {
        return shop_result(v, EVENT_SHOP_INVALID);
    }
    unsigned catalog_slot;
    for (catalog_slot = 0; catalog_slot < catalog->count; ++catalog_slot) {
        if (catalog->items[catalog_slot] == item) {
            break;
        }
    }
    if (catalog_slot == catalog->count) {
        return shop_result(v, EVENT_SHOP_INVALID);
    }
    unsigned slot = event_inventory_slot(v, item);
    unsigned owned = slot < 256 ? v->system[SAVED_ITEM_COUNTS + slot] : 0;
    if (owned + equipped_count(v, item) + quantity > 99) {
        return shop_result(v, EVENT_SHOP_FULL);
    }
    if (slot == 256) {
        for (slot = 0; slot < 256 && v->system[SAVED_ITEM_IDS + slot]; ++slot) {}
        if (slot == 256) {
            return shop_result(v, EVENT_SHOP_FULL);
        }
    }
    uint32_t cost = (uint32_t)event_buy_price(v, item) * quantity;
    uint32_t gold = event_gold(v);
    if (cost > gold) {
        return shop_result(v, EVENT_SHOP_NO_GOLD);
    }
    v->system[SAVED_ITEM_IDS + slot] = (uint8_t)item;
    v->system[SAVED_ITEM_COUNTS + slot] = (uint8_t)(owned + quantity);
    extras_register_item(v->system + 0x2F00, item);
    set_gold(v, gold - cost);
    return shop_result(v, EVENT_SHOP_OK);
}

int event_shop_sell(EventVm *v, unsigned item, unsigned quantity)
{
    int arena = v->special_arg == CT_ARENA_SHOP_CATALOG;
    if (v->special_active != 2 || !item || !quantity || quantity > 99) {
        return shop_result(v, EVENT_SHOP_INVALID);
    }
    if (arena && item - CT_ARENA_FIRST_SUPPLY < CT_ARENA_SUPPLY_COUNT) {
        return arena_shop_supply(v, item, quantity, 1);
    }
    if (item >= (arena ? 256u : CT_ARENA_FIRST_EQUIPMENT)) {
        return shop_result(v, EVENT_SHOP_INVALID);
    }
    if (arena ? ct_arena_shop_sell_prices[item] == UINT16_MAX : !event_item_sellable(item)) {
        return shop_result(v, EVENT_SHOP_PROTECTED);
    }
    unsigned slot = event_inventory_slot(v, item);
    if (slot == 256 || v->system[SAVED_ITEM_COUNTS + slot] < quantity) {
        return shop_result(v, EVENT_SHOP_NOT_HELD);
    }
    uint32_t income = (uint32_t)event_shop_price(v, item, 1) * quantity;
    if (income > 9999999 - event_gold(v)) {
        return shop_result(v, EVENT_SHOP_FULL);
    }
    v->system[SAVED_ITEM_COUNTS + slot] -= (uint8_t)quantity;
    if (!v->system[SAVED_ITEM_COUNTS + slot]) {
        v->system[SAVED_ITEM_IDS + slot] = 0;
    }
    set_gold(v, event_gold(v) + income);
    if (arena) {
        v->system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_REWARDS] |=
            CT_ARENA_SAVE_FEE | CT_ARENA_SAVE_PRIZE;
    }
    return shop_result(v, EVENT_SHOP_OK);
}
