#include "arena_wireless.h"
#include "arena_match.h"
#include "arena_rfu.h"
#include "arena_cable.h"
#include "game.h"
#include "menu_sound.h"
#include <string.h>

enum {
    HOST = 0,
    GUEST = 1,
    NO_ITEM = CT_ARENA_NO_ITEM,
    /* The low byte names the rules as well as the packet: 10-13 are the bouts
       without cheers, 20-23 those with the wider mark, 30-33 these. Consoles with
       different rules never fight. */
    PROFILE_PACKET = 0x43544130,
    OFFER_PACKET = 0x43544131,
    TURN_PACKET = 0x43544132,
    RESULT_PACKET = 0x43544133,
    PACKET_FAMILY_MASK = ~0xFF,
    PACKET_RULES_MASK = ~0x0F,
    WAGER_LAST = 0xE7,
    CONNECTION_TIMEOUT = 600,
    RESULT_HOLD = 30,
    PROFILE_ELEMENT_SHIFT = 8,
    PROFILE_HP_SHIFT = 12,
    PACKED_BYTE = 8,
    BYTE_MASK = 255,
    /* Match updates in one agreed step. They play one to a refresh while the
       next step's commands cross the link, so the match keeps the solo pace. */
    STEP_UPDATES = 6,
};

typedef struct CtArenaWirelessLink {
    CtArenaFighter profiles[2];
    uint32_t seed[2], session, step, rival_step;
    uint16_t silence, result_frames;
    uint8_t spent[CT_ARENA_SUPPLY_COUNT];
    uint8_t received_profile, received_offer, rival_ready, turn_seen;
    uint8_t staged, local_command, requested_command, previous_command, alternate;
    uint8_t requested_cheer, updates_left;
    uint8_t rival_command, rival_previous;
} CtArenaWirelessLink;

CtArenaWirelessView g_arena_wireless;
static CtArenaWirelessLink link;

static void show(unsigned page)
{
    g_arena_wireless.page = (uint8_t)page;
    ++g_arena_wireless.revision;
}

static void close_connection(void)
{
    if (g_arena_wireless.cable) {
        arena_cable_close();
    } else {
        arena_rfu_close();
    }
}

static unsigned next_wager(const EventVm *vm, unsigned current, int direction)
{
    for (unsigned i = 0; i < WAGER_LAST; ++i) {
        current = direction > 0 ? (current == WAGER_LAST ? 1 : current + 1)
                                : (current <= 1 ? WAGER_LAST : current - 1);
        if (event_item_count(vm, current)) {
            return current;
        }
    }
    return 0;
}

void arena_wireless_begin(EventVm *vm, uint32_t seed)
{
    unsigned revision = g_arena_wireless.revision;
    memset(&g_arena_wireless, 0, sizeof(g_arena_wireless));
    memset(&link, 0, sizeof(link));
    g_arena_wireless.revision = revision;
    g_arena_wireless.wager = (uint8_t)next_wager(vm, 0, 1);
    link.seed[HOST] = seed;
    link.local_command = link.requested_command = link.previous_command = NO_ITEM;
    show(!arena_away(vm->system) && arena_species(vm->system)->name && g_arena_wireless.wager
             ? CT_WIRELESS_ROLE
             : CT_WIRELESS_ERROR);
}

static void pack_profile(const CtArenaFighter *profile, uint32_t packet[CT_RFU_PACKET_WORDS])
{
    packet[0] = PROFILE_PACKET;
    packet[1] = profile->species | ((uint32_t)profile->elements << PROFILE_ELEMENT_SHIFT) |
                ((uint32_t)profile->stats[CT_ARENA_HP] << PROFILE_HP_SHIFT);
    for (unsigned i = 0; i < 4; ++i) {
        packet[2] |= (uint32_t)profile->stats[i + 1] << (i * PACKED_BYTE);
        packet[3] |= (uint32_t)profile->stats[i + 5] << (i * PACKED_BYTE);
    }
}

static int read_profile(CtArenaFighter *profile, const uint32_t packet[CT_RFU_PACKET_WORDS])
{
    unsigned species = packet[1] & BYTE_MASK, hp = packet[1] >> PROFILE_HP_SHIFT;
    if (species == 0 || species >= 64 || !ct_arena_species[species].name || hp == 0 || hp > 9999) {
        return 0;
    }
    profile->species = (uint8_t)species;
    profile->elements = (uint8_t)((packet[1] >> PROFILE_ELEMENT_SHIFT) & 15);
    profile->stats[CT_ARENA_HP] = (uint16_t)hp;
    for (unsigned i = 0; i < 4; ++i) {
        unsigned first = (packet[2] >> (i * PACKED_BYTE)) & BYTE_MASK;
        unsigned second = (packet[3] >> (i * PACKED_BYTE)) & BYTE_MASK;
        if (first > 99 || second > 99) {
            return 0;
        }
        profile->stats[i + 1] = (uint16_t)first;
        profile->stats[i + 5] = (uint16_t)second;
    }
    return 1;
}

static void begin_battle(void)
{
    link.rival_step = UINT32_MAX;
    link.session = (link.seed[HOST] ^ (link.seed[GUEST] << 1)) | 1u;
    arena_match_wireless_begin(link.profiles, ((uint64_t)link.seed[HOST] << 32) | link.seed[GUEST]);
    show(CT_WIRELESS_BATTLE);
}

static int poll_link(const EventVm *vm)
{
    unsigned side = g_arena_wireless.side;
    enum CtRfuStatus status =
        (g_arena_wireless.cable ? arena_cable_connect() : arena_rfu_connect());
    if (status == CT_RFU_CONNECTED) {
        link.silence = 0;
        arena_match_home(&link.profiles[side], vm->system);
        show(CT_WIRELESS_OFFER);
    }
    return status != CT_RFU_ERROR;
}

static int accept_offer(const uint32_t packet[CT_RFU_PACKET_WORDS])
{
    unsigned rival = g_arena_wireless.side ^ 1;
    unsigned wager = packet[2] & BYTE_MASK;
    if (wager == 0 || wager > WAGER_LAST) {
        return 0;
    }
    link.seed[rival] = packet[1];
    link.rival_ready = (uint8_t)((packet[2] >> PACKED_BYTE) & 1);
    if (!link.received_offer || g_arena_wireless.rival_wager != wager) {
        g_arena_wireless.rival_wager = (uint8_t)wager;
        ++g_arena_wireless.revision;
    }
    link.received_offer = 1;
    return 1;
}

/* Another version's bout has other rules: leave before a wager is at stake. */
int arena_wireless_other_version(uint32_t packet_id)
{
    uint32_t difference = packet_id ^ PROFILE_PACKET;
    return !(difference & (uint32_t)PACKET_FAMILY_MASK) &&
           (difference & (uint32_t)PACKET_RULES_MASK);
}

const CtArenaFighter *arena_wireless_rival(void)
{
    return link.received_profile ? &link.profiles[g_arena_wireless.side ^ 1] : 0;
}

static int poll_offer(EventVm *vm, uint16_t pressed, const uint32_t *packet)
{
    unsigned rival = g_arena_wireless.side ^ 1;
    if (packet && arena_wireless_other_version(packet[0])) {
        g_arena_wireless.other_version = 1;
        return 0;
    }
    if (packet && packet[0] == OFFER_PACKET && !accept_offer(packet)) {
        return 0;
    }
    if (packet && packet[0] == PROFILE_PACKET && !link.received_profile) {
        if (!read_profile(&link.profiles[rival], packet)) {
            return 0;
        }
        link.received_profile = 1;
        g_arena_wireless.rival_species = link.profiles[rival].species;
        ++g_arena_wireless.revision;
    }
    if ((pressed & GAME_KEY_A) && link.received_offer && link.received_profile &&
        event_arena_can_receive(vm, g_arena_wireless.rival_wager)) {
        g_arena_wireless.ready = 1;
        ++g_arena_wireless.revision;
    }
    if (g_arena_wireless.ready && link.rival_ready) {
        begin_battle();
    }
    return 1;
}

unsigned arena_wireless_supply(const EventVm *vm, unsigned item)
{
    return vm->system[CT_ARENA_SUPPLIES + item] - link.spent[item];
}

unsigned arena_wireless_queued_item(void)
{
    if (link.requested_command < NO_ITEM) {
        return link.requested_command;
    }
    unsigned item = link.local_command & CT_ARENA_COMMAND_ITEM_MASK;
    if (item < NO_ITEM) {
        return item;
    }
    return g_arena_match.fighters[g_arena_wireless.side].command;
}

enum CtArenaCheer arena_wireless_pending_cheer(void)
{
    unsigned sent = link.local_command >> CT_ARENA_COMMAND_CHEER_SHIFT;
    return (enum CtArenaCheer)(link.requested_cheer ? link.requested_cheer : sent);
}

static void read_match_input(const EventVm *vm, uint16_t pressed)
{
    CtArenaMatch *match = &g_arena_match;
    unsigned side = g_arena_wireless.side;
    unsigned item = arena_match_item_input(pressed, side);
    if (item == NO_ITEM && !arena_wireless_pending_cheer()) {
        /* The press is judged on this console's own picture; the other one is
           told the outcome, so neither depends on the link's delay. */
        link.requested_cheer = (uint8_t)arena_match_cheer_input(pressed, side);
        if (link.requested_cheer) {
            ++match->revision;
        }
    }
    if (item < CT_ARENA_SUPPLY_COUNT && link.requested_command == NO_ITEM &&
        (link.local_command & CT_ARENA_COMMAND_ITEM_MASK) != item &&
        arena_wireless_supply(vm, item) && match->fighters[side].command != item) {
        link.requested_command = (uint8_t)item;
        ++match->revision;
    }
}

static void apply_step(unsigned command)
{
    unsigned side = g_arena_wireless.side;
    uint8_t commands[2];
    commands[side] = link.local_command;
    commands[side ^ 1] = (uint8_t)command;
    unsigned item = link.local_command & CT_ARENA_COMMAND_ITEM_MASK;
    if (item < CT_ARENA_SUPPLY_COUNT) {
        ++link.spent[item];
    }
    arena_match_wireless_commands(commands);
    link.updates_left = STEP_UPDATES;
    link.previous_command = link.local_command;
    link.local_command = NO_ITEM;
    link.staged = 0;
    ++link.step;
}

static void settle(EventVm *vm)
{
    unsigned side = g_arena_wireless.side;
    unsigned won = g_arena_match.fighters[side].hp != 0;
    g_arena_wireless.won = (uint8_t)won;
    vm->system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_TIER] |= CT_ARENA_MATCH_SETTLED;
    vm->system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_REWARDS] |= CT_ARENA_SAVE_FEE;
    event_arena_exchange(vm, won ? g_arena_wireless.rival_wager : g_arena_wireless.wager, won);
    for (unsigned item = 0; item < CT_ARENA_SUPPLY_COUNT; ++item) {
        vm->system[CT_ARENA_SUPPLIES + item] -= link.spent[item];
        link.spent[item] = 0;
    }
    arena_wireless_result(vm->system, won);
    arena_match_announce(1);
    show(CT_WIRELESS_RESULT);
}

/* Play the agreed step out, then begin the next once both sides know it. */
static void advance_match(void)
{
    if (link.updates_left) {
        --link.updates_left;
        arena_match_wireless_update();
    }
    if (!link.updates_left && link.staged && g_arena_match.phase != CT_ARENA_MATCH_RESULT) {
        if (link.rival_step == link.step) {
            apply_step(link.rival_command);
        } else if (link.rival_step == link.step + 1) {
            apply_step(link.rival_previous);
        }
    }
}

static int poll_battle(EventVm *vm, const uint32_t *packet)
{
    if (!packet || (packet[0] != TURN_PACKET && packet[0] != RESULT_PACKET)) {
        return 1;
    }
    if (packet[1] != link.session) {
        return 0;
    }
    link.turn_seen = 1;
    unsigned command = packet[3] & BYTE_MASK, previous = (packet[3] >> PACKED_BYTE) & BYTE_MASK;
    if (!arena_match_command_valid(command) || !arena_match_command_valid(previous)) {
        return 0;
    }
    link.rival_step = packet[2];
    link.rival_command = (uint8_t)command;
    link.rival_previous = (uint8_t)previous;
    if (packet[0] == RESULT_PACKET && g_arena_match.phase == CT_ARENA_MATCH_RESULT &&
        packet[2] == link.step) {
        unsigned winner = g_arena_match.fighters[HOST].hp ? HOST : GUEST;
        if ((packet[3] >> 16) != winner) {
            return 0;
        }
        if (g_arena_wireless.page != CT_WIRELESS_RESULT) {
            settle(vm);
        }
        if (link.result_frames < RESULT_HOLD && ++link.result_frames == RESULT_HOLD) {
            g_arena_wireless.can_leave = 1;
            ++g_arena_wireless.revision;
        }
    }
    return 1;
}

static int network_tick(EventVm *vm, uint16_t pressed)
{
    uint32_t packet[CT_RFU_PACKET_WORDS] = {0};
    unsigned side = g_arena_wireless.side, page = g_arena_wireless.page;
    if (page == CT_WIRELESS_BATTLE) {
        read_match_input(vm, pressed);
        advance_match();
    }
    if (page == CT_WIRELESS_OFFER || (!link.turn_seen && (++link.alternate & 1))) {
        if (page == CT_WIRELESS_OFFER && (++link.alternate & 1)) {
            pack_profile(&link.profiles[side], packet);
        } else {
            packet[0] = OFFER_PACKET;
            packet[1] = link.seed[side];
            packet[2] = g_arena_wireless.wager | ((uint32_t)g_arena_wireless.ready << PACKED_BYTE);
        }
    } else {
        unsigned result = g_arena_match.phase == CT_ARENA_MATCH_RESULT;
        unsigned winner = g_arena_match.fighters[HOST].hp ? HOST : GUEST;
        if (!link.staged && !result) {
            link.local_command = (uint8_t)(link.requested_command |
                                           link.requested_cheer << CT_ARENA_COMMAND_CHEER_SHIFT);
            link.requested_command = NO_ITEM;
            link.requested_cheer = CT_ARENA_CHEER_NONE;
            link.staged = 1;
        }
        packet[0] = result ? RESULT_PACKET : TURN_PACKET;
        packet[1] = link.session;
        packet[2] = link.step;
        packet[3] =
            link.local_command | ((uint32_t)link.previous_command << PACKED_BYTE) | (winner << 16);
    }
    if (!(g_arena_wireless.cable ? arena_cable_send(packet) : arena_rfu_send(packet))) {
        return 0;
    }
    int got = (g_arena_wireless.cable ? arena_cable_receive(packet) : arena_rfu_receive(packet));
    if (got < 0) {
        return 0;
    }
    if (got && packet[0]) {
        /* The cable's empty carrier frames do not prove the other game is there. */
        link.silence = 0;
    }
    return page == CT_WIRELESS_OFFER ? poll_offer(vm, pressed, got ? packet : 0)
                                     : poll_battle(vm, got ? packet : 0);
}

static int wireless_tick(EventVm *vm, uint16_t pressed)
{
    CtArenaWirelessView *view = &g_arena_wireless;
    int leaving =
        view->page == CT_WIRELESS_RESULT && arena_match_result_input(pressed) && view->can_leave;
    if (view->page == CT_WIRELESS_ERROR) {
        return !!(pressed & (GAME_KEY_A | GAME_KEY_B));
    }
    if ((pressed & GAME_KEY_B) && view->page < CT_WIRELESS_BATTLE) {
        if (view->page >= CT_WIRELESS_WAITING) {
            close_connection();
        }
        return 1;
    }
    if (view->page == CT_WIRELESS_ROLE) {
        if (pressed & (GAME_KEY_LEFT | GAME_KEY_RIGHT)) {
            view->cable ^= 1;
            ++view->revision;
        }
        if (pressed & (GAME_KEY_UP | GAME_KEY_DOWN)) {
            view->side ^= 1;
            ++view->revision;
        }
        if (pressed & GAME_KEY_A) {
            link.seed[view->side] = link.seed[HOST];
            show(CT_WIRELESS_WAGER);
        }
    } else if (view->page == CT_WIRELESS_WAGER) {
        if (pressed & (GAME_KEY_UP | GAME_KEY_DOWN)) {
            view->wager = (uint8_t)next_wager(vm, view->wager, pressed & GAME_KEY_DOWN ? 1 : -1);
            ++view->revision;
        }
        if (pressed & GAME_KEY_A) {
            if ((view->cable ? arena_cable_begin(view->side == HOST)
                             : arena_rfu_begin(view->side == HOST))) {
                show(CT_WIRELESS_WAITING);
            } else {
                close_connection();
                show(CT_WIRELESS_ERROR);
            }
        }
    } else if (leaving) {
        close_connection();
        return 1;
    } else {
        int ok = ++link.silence < CONNECTION_TIMEOUT &&
                 (view->page == CT_WIRELESS_WAITING ? poll_link(vm) : network_tick(vm, pressed));
        if (!ok) {
            close_connection();
            if (view->page == CT_WIRELESS_RESULT) {
                view->can_leave = 1;
                show(CT_WIRELESS_RESULT);
            } else {
                show(CT_WIRELESS_ERROR);
            }
        }
    }
    return 0;
}

int arena_wireless_tick(EventVm *vm, uint16_t pressed)
{
    const CtArenaWirelessView *view = &g_arena_wireless;
    uint8_t page = view->page, side = view->side, cable = view->cable;
    uint8_t wager = view->wager, ready = view->ready;
    int close = wireless_tick(vm, pressed);

    /* The link changes pages too; only a press is answered. The match has its own. */
    if (pressed && page != CT_WIRELESS_BATTLE &&
        (close || page != view->page || side != view->side || cable != view->cable ||
         wager != view->wager || ready != view->ready)) {
        menu_sound_select();
    }
    return close;
}
