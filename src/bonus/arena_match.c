#include "arena_match.h"
#include "game.h"
#include "menu_sound.h"
#include <string.h>

enum {
    HOME = 0,
    OPPONENT = 1,
    SLOPS = 0,
    FIRST_ELEMENT = 1,
    LAST_ELEMENT = 4,
    HAWK_TALON = 5,
    SHIELD_CLOAK = 6,
    FERAL_WRATH = 7,
    NO_COMMAND = CT_ARENA_NO_ITEM,
    MAX_TURN_DELAY = 120,
    BLIND = 0,
    CONFUSED,
    SLOWED,
    AILMENT_TURNS = 3,
    CHALLENGER_TIER = 6,
    /* A cheered action's damage or healing, in fifths. */
    CHEER_POWER = 7,
    CHEER_POWER_BASE = 5,
    /* A press answers a picture one refresh old, so one more pixel counts. */
    CHEER_GRACE = 1,
    /* How long after the gauges stop for the rival's action a press still counts. */
    STOPPED_GRACE = 6,
};

CtArenaMatch g_arena_match;

static unsigned random_below(unsigned max)
{
    return arena_battle_random(&g_arena_match.random, max);
}

static unsigned random_between(unsigned first, unsigned last)
{
    return first == last ? first : first + random_below(last - first + 1);
}

/* Both consoles draw the place from the shared generator, so they agree on it. */
static void place_mark(CtArenaFighter *fighter)
{
    fighter->mark = (uint8_t)random_below(CT_ARENA_MARK_PLACES);
}

static void prepare_fighter(CtArenaFighter *fighter)
{
    /* Overlay13:02134500 computes this in single precision and truncates.
       Both sides wait seven tenths of that time (DIV-017). */
    float seconds = 19.0f / (1.0f + fighter->stats[CT_ARENA_SPEED]) + 3.7f;
    fighter->charge_limit = (uint16_t)((unsigned)((seconds * 60.0f) * 2.0f) * 7u / 10u);
    fighter->hp = fighter->stats[CT_ARENA_HP];
    fighter->command = NO_COMMAND;
    fighter->cheers = CT_ARENA_CHEERS;
    fighter->cheer = CT_ARENA_CHEER_NONE;
}

void arena_match_home(CtArenaFighter *fighter, const uint8_t *system)
{
    memset(fighter, 0, sizeof(*fighter));
    fighter->species = system[CT_ARENA_SPECIES];
    for (unsigned stat = 0; stat < CT_ARENA_STATS; ++stat) {
        fighter->stats[stat] = (uint16_t)arena_stat(system, stat);
    }
    for (unsigned slot = 0; slot < 3; ++slot) {
        unsigned tech = arena_tech(system, slot);
        if (tech) {
            fighter->elements |= (uint8_t)(1u << ct_arena_tech_elements[tech]);
        }
    }
    prepare_fighter(fighter);
}

static void prepare_opponent(CtArenaFighter *fighter, unsigned species, unsigned rank,
                             unsigned tier)
{
    const CtArenaSoloProfile *profile = &ct_arena_solo_profiles[rank][tier];
    const CtArenaSpecies *source = &ct_arena_species[species];
    unsigned modifier = random_between(profile->min_modifier, profile->max_modifier);
    g_arena_match.ai = (uint8_t)random_between(profile->min_ai, profile->max_ai);
    fighter->species = (uint8_t)species;
    fighter->elements = (1u << LAST_ELEMENT) - 1;
    for (unsigned stat = 0; stat < CT_ARENA_STATS; ++stat) {
        int value = source->stats[stat] + ct_arena_solo_modifiers[modifier][stat];
        fighter->stats[stat] = (uint16_t)(value > 0 ? value : (stat == CT_ARENA_HP));
    }
    prepare_fighter(fighter);
}

int arena_match_begin(uint8_t *system, uint32_t seed)
{
    CtArenaMatch *match = &g_arena_match;
    unsigned tier =
        system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_TIER] & ~CT_ARENA_MATCH_SETTLED;
    if (tier >= CT_ARENA_TIERS || arena_away(system) || !arena_species(system)->name ||
        arena_found(system)) {
        return 0;
    }
    unsigned revision = match->revision + 1;
    memset(match, 0, sizeof(*match));
    match->revision = revision;
    match->tier = (uint8_t)tier;
    match->random = ((uint64_t)seed << 32) | (seed ^ 0x269EC3u);
    arena_match_home(&match->fighters[HOME], system);
    /* Selecting waits for confirmation, so backing out and returning finds the
       same rival and leaves the stable unchanged. */
    unsigned species = arena_solo_scout(system, tier, seed);
    prepare_opponent(&match->fighters[OPPONENT], species, arena_class(system),
                     species >= CT_ARENA_FIRST_CHALLENGER ? CHALLENGER_TIER : tier);
    place_mark(&match->fighters[HOME]);
    place_mark(&match->fighters[OPPONENT]);
    match->stable_seed = seed;
    return 1;
}

static void reconsider(CtArenaMatch *match)
{
    if (match->reconsider) {
        --match->reconsider;
        return;
    }
    match->reconsider = (uint8_t)random_below(MAX_TURN_DELAY);
    unsigned selection = random_below(100);
    const uint8_t *weights = ct_arena_solo_ai[match->ai];
    for (unsigned item = 0; item < CT_ARENA_SUPPLY_COUNT; ++item) {
        if (selection < weights[item]) {
            match->fighters[OPPONENT].command = (uint8_t)item;
            return;
        }
        selection -= weights[item];
    }
}

unsigned arena_match_gauge_fill(const CtArenaFighter *fighter)
{
    if (fighter->charge_limit == 0) {
        return 0;
    }
    unsigned fill = (unsigned)fighter->charge * CT_ARENA_GAUGE_WIDTH / fighter->charge_limit;
    return fill > CT_ARENA_GAUGE_WIDTH ? CT_ARENA_GAUGE_WIDTH : fill;
}

unsigned arena_match_mark_start(const CtArenaFighter *fighter)
{
    return CT_ARENA_MARK_FIRST + fighter->mark;
}

int arena_match_can_cheer(unsigned side)
{
    const CtArenaMatch *match = &g_arena_match;
    const CtArenaFighter *fighter = &match->fighters[side];
    int acting = match->phase == CT_ARENA_MATCH_ACTION && match->actor == side;
    int fighting = match->phase == CT_ARENA_MATCH_CHARGING || match->phase == CT_ARENA_MATCH_ACTION;
    return fighting && !acting && fighter->hp && match->fighters[side ^ 1].hp && fighter->cheers &&
           fighter->cheer == CT_ARENA_CHEER_NONE;
}

/* The gauges stop while a fighter acts. One that stopped in the mark would leave all the time
   to press, so only a press already on its way as they stopped counts. */
static int gauges_stopped(void)
{
    return g_arena_match.phase == CT_ARENA_MATCH_ACTION &&
           g_arena_match.pause <= CT_ARENA_ACTION_FRAMES - STOPPED_GRACE;
}

enum CtArenaCheer arena_match_cheer_input(uint16_t pressed, unsigned side)
{
    if (!(pressed & GAME_KEY_A) || g_arena_match.items_open || gauges_stopped() ||
        !arena_match_can_cheer(side)) {
        return CT_ARENA_CHEER_NONE;
    }
    unsigned fill = arena_match_gauge_fill(&g_arena_match.fighters[side]);
    unsigned start = arena_match_mark_start(&g_arena_match.fighters[side]);
    unsigned end = start + CT_ARENA_CHEER_WIDTH + CHEER_GRACE;
    g_arena_match.close_cheer =
        fill + CT_ARENA_CLOSE_WIDTH > start && fill <= end + CT_ARENA_CLOSE_WIDTH;
    if (fill <= start) {
        return CT_ARENA_CHEER_EARLY;
    }
    return fill <= end ? CT_ARENA_CHEER_GOOD : CT_ARENA_CHEER_LATE;
}

/* A mistimed cheer is spent too, so pressing at random gains nothing. */
static void cheer(CtArenaMatch *match, unsigned side, unsigned timing)
{
    if (timing != CT_ARENA_CHEER_NONE && arena_match_can_cheer(side)) {
        match->fighters[side].cheer = timing & 3;
        --match->fighters[side].cheers;
        ++match->revision;
    }
}

int arena_match_command_valid(unsigned command)
{
    return (command & CT_ARENA_COMMAND_ITEM_MASK) <= CT_ARENA_NO_ITEM &&
           command >> CT_ARENA_COMMAND_CHEER_SHIFT <= CT_ARENA_CHEER_LATE;
}

static int ready_actor(CtArenaMatch *match)
{
    CtArenaFighter *home = &match->fighters[HOME], *opponent = &match->fighters[OPPONENT];
    int home_ready = home->charge > home->charge_limit;
    int opponent_ready = opponent->charge > opponent->charge_limit;
    home->charge += opponent_ready ? 0 : home->ailment[SLOWED] ? 1 : 2;
    opponent->charge += home_ready ? 0 : opponent->ailment[SLOWED] ? 1 : 2;
    home_ready = home->charge > home->charge_limit;
    opponent_ready = opponent->charge > opponent->charge_limit;
    if (home_ready && opponent_ready) {
        unsigned speed = home->stats[CT_ARENA_SPEED], rival_speed = opponent->stats[CT_ARENA_SPEED];
        return speed == rival_speed ? (int)random_below(2) : speed < rival_speed;
    }
    return home_ready ? HOME : opponent_ready ? OPPONENT : -1;
}

static unsigned attack(CtArenaMatch *match, const CtArenaFighter *actor, CtArenaFighter *target,
                       unsigned command)
{
    unsigned elemental = command >= FIRST_ELEMENT && command <= LAST_ELEMENT;
    unsigned spell = elemental && (actor->elements & (1u << (command - FIRST_ELEMENT)));
    unsigned dodge = target->ailment[BLIND] ? 0 : target->stats[CT_ARENA_DODGE];
    match->action =
        spell ? (uint8_t)(CT_ARENA_ELEMENT_ACTION + command - FIRST_ELEMENT) : CT_ARENA_NORMAL_HIT;
    if (random_below(100) >= (unsigned)(100.0f - 0.4f * dodge)) {
        return 0;
    }
    unsigned critical = random_below(100) < actor->stats[CT_ARENA_CRITICAL] &&
                        !actor->ailment[BLIND] && (!elemental || spell);
    match->critical = (uint8_t)critical;
    if (critical && !spell) {
        match->action = CT_ARENA_CRITICAL_HIT;
    }
    unsigned force = actor->stats[spell ? CT_ARENA_MAGIC : CT_ARENA_STRENGTH];
    unsigned guard = target->stats[spell ? CT_ARENA_MAGIC_GUARD : CT_ARENA_GUARD];
    const CtArenaSpecies *species = &ct_arena_species[actor->species];
    unsigned tech = spell ? species->techs[command - FIRST_ELEMENT] : species->attack;
    unsigned power = spell ? 10u * ct_arena_tech_power[tech] : 60;
    unsigned variation = random_between(power, power + 20);
    float value = (2.0f - guard / 100.0f) *
                  (force + (actor->boost == HAWK_TALON && !spell ? 5 : 0)) * (variation / 10.0f);
    unsigned damage = (unsigned)(value * (critical ? (actor->boost == FERAL_WRATH ? 4 : 2) : 1));
    if (spell && ct_arena_species[actor->species].affinity == command - FIRST_ELEMENT) {
        damage *= 2;
    }
    if (spell && ct_arena_species[target->species].affinity == command - FIRST_ELEMENT) {
        damage /= 2;
    }
    if (target->boost == SHIELD_CLOAK) {
        damage = damage * 2 / 3;
    }
    if (actor->cheer == CT_ARENA_CHEER_GOOD) {
        damage = damage * CHEER_POWER / CHEER_POWER_BASE;
    }
    unsigned ailment = ct_arena_tech_ailment[tech];
    if (ailment > 0 && ailment <= CT_ARENA_AILMENTS) {
        target->ailment[ailment - 1] = AILMENT_TURNS;
        match->inflicted = (uint8_t)ailment;
    }
    return damage ? damage : 1;
}

static void act(CtArenaMatch *match, unsigned side)
{
    CtArenaFighter *actor = &match->fighters[side], *target = &match->fighters[side ^ 1];
    unsigned command = actor->command;
    if (!match->wireless && side == OPPONENT) {
        match->reconsider = (uint8_t)random_below(30);
    }
    unsigned cheered = actor->cheer == CT_ARENA_CHEER_GOOD;
    /* A good cheer always gets the readied item used, even in confusion. */
    if (command != NO_COMMAND && !cheered &&
        (actor->ailment[CONFUSED] || random_below(100) >= 60 + actor->stats[CT_ARENA_TRUST] / 3u)) {
        command = NO_COMMAND;
    }
    match->actor = (uint8_t)side;
    match->amount = 0;
    match->critical = 0;
    match->inflicted = 0;
    match->action_item = (uint8_t)command;
    if (command == SLOPS) {
        unsigned healing =
            (unsigned)(actor->stats[CT_ARENA_HP] * (0.1f + actor->stats[CT_ARENA_TRUST] / 1000.0f));
        unsigned hp = actor->hp + (cheered ? healing * CHEER_POWER / CHEER_POWER_BASE : healing);
        if (hp > actor->stats[CT_ARENA_HP]) {
            hp = actor->stats[CT_ARENA_HP];
        }
        match->action = CT_ARENA_ITEM_ACTION;
        match->amount = (uint16_t)(hp - actor->hp);
        actor->hp = (uint16_t)hp;
    } else if (command >= HAWK_TALON && command <= FERAL_WRATH) {
        actor->boost = (uint8_t)command;
        match->action = CT_ARENA_ITEM_ACTION;
    } else {
        unsigned damage = attack(match, actor, target, command);
        match->amount = (uint16_t)damage;
        target->hp = (uint16_t)(damage >= target->hp ? 0 : target->hp - damage);
        actor->boost = 0;
    }
    if (command != NO_COMMAND) {
        actor->command = NO_COMMAND;
    }
    for (unsigned i = 0; i < CT_ARENA_AILMENTS; ++i) {
        if (actor->ailment[i]) {
            --actor->ailment[i];
        }
    }
    actor->charge = 0;
    match->phase = CT_ARENA_MATCH_ACTION;
    match->pause = CT_ARENA_ACTION_FRAMES;
}

void arena_match_close_items(void)
{
    CtArenaMatch *match = &g_arena_match;
    if (match->items_open) {
        match->items_open = 0;
        ++match->revision;
    }
}

unsigned arena_match_item_input(uint16_t pressed, unsigned side)
{
    CtArenaMatch *match = &g_arena_match;
    if (match->phase != CT_ARENA_MATCH_CHARGING && match->phase != CT_ARENA_MATCH_ACTION) {
        return CT_ARENA_NO_ITEM;
    }
    if (pressed & GAME_KEY_B) {
        if (match->items_open) {
            menu_sound_select();
        }
        arena_match_close_items();
        return CT_ARENA_NO_ITEM;
    }
    if (pressed & (GAME_KEY_L | GAME_KEY_R)) {
        match->items_open ^= 1;
        ++match->revision;
        menu_sound_select();
        return CT_ARENA_NO_ITEM;
    }
    if (!match->items_open) {
        return CT_ARENA_NO_ITEM;
    }
    if (pressed & (GAME_KEY_UP | GAME_KEY_DOWN)) {
        unsigned move = pressed & GAME_KEY_DOWN ? 1 : CT_ARENA_SUPPLY_COUNT - 1;
        match->cursor = (uint8_t)((match->cursor + move) % CT_ARENA_SUPPLY_COUNT);
        ++match->revision;
        menu_sound_select();
    } else if ((pressed & GAME_KEY_A) && match->fighters[side].hp &&
               (match->phase == CT_ARENA_MATCH_CHARGING || match->actor != side)) {
        menu_sound_select();
        return match->cursor;
    }
    return CT_ARENA_NO_ITEM;
}

static void choose_command(uint8_t *system, uint16_t pressed)
{
    unsigned item = arena_match_item_input(pressed, HOME);
    CtArenaFighter *fighter = &g_arena_match.fighters[HOME];
    if (item < CT_ARENA_SUPPLY_COUNT && system[CT_ARENA_SUPPLIES + item] &&
        fighter->command != item) {
        --system[CT_ARENA_SUPPLIES + item];
        fighter->command = (uint8_t)item;
        ++g_arena_match.revision;
    }
    cheer(&g_arena_match, HOME,
          item < CT_ARENA_SUPPLY_COUNT ? CT_ARENA_CHEER_NONE
                                       : arena_match_cheer_input(pressed, HOME));
}

static void tick_charge(CtArenaMatch *match)
{
    if (!match->wireless) {
        reconsider(match);
    }
    int side = ready_actor(match);
    if (side >= 0) {
        act(match, (unsigned)side);
        ++match->revision;
    }
}

void arena_match_announce(int prize)
{
    g_arena_match.pause = prize ? 2 * CT_ARENA_RESULT_FRAMES : CT_ARENA_RESULT_FRAMES;
    g_arena_match.prize_due = prize != 0;
    ++g_arena_match.revision;
}

enum CtArenaResultMessage arena_match_result_message(void)
{
    const CtArenaMatch *match = &g_arena_match;
    if (!match->pause) {
        return CT_ARENA_SHOW_LEAVE;
    }
    return match->prize_due && match->pause <= CT_ARENA_RESULT_FRAMES ? CT_ARENA_SHOW_PRIZE
                                                                      : CT_ARENA_SHOW_OUTCOME;
}

int arena_match_result_input(uint16_t pressed)
{
    CtArenaMatch *match = &g_arena_match;
    int confirmed = (pressed & (GAME_KEY_A | GAME_KEY_B)) != 0;
    if (!match->pause) {
        return confirmed;
    }
    enum CtArenaResultMessage shown = arena_match_result_message();
    if (confirmed) {
        match->pause = match->pause > CT_ARENA_RESULT_FRAMES ? CT_ARENA_RESULT_FRAMES : 0;
    } else {
        --match->pause;
    }
    if (arena_match_result_message() != shown) {
        ++match->revision;
    }
    return 0;
}

static void finish_action(CtArenaMatch *match, uint8_t *system)
{
    if (--match->pause) {
        return;
    }
    match->fighters[match->actor].cheer = CT_ARENA_CHEER_NONE;
    place_mark(&match->fighters[match->actor]);
    int won = match->fighters[OPPONENT].hp == 0;
    if (won || !match->fighters[HOME].hp) {
        if (system) {
            arena_solo_result(system, match->tier, match->fighters[OPPONENT].species, won);
            match->reward = arena_found(system);
            arena_match_announce(match->reward != 0);
        }
        match->phase = CT_ARENA_MATCH_RESULT;
        arena_match_close_items();
    } else {
        match->phase = CT_ARENA_MATCH_CHARGING;
    }
    ++match->revision;
}

int arena_match_tick(uint8_t *system, uint16_t pressed)
{
    CtArenaMatch *match = &g_arena_match;
    if (match->phase == CT_ARENA_MATCH_READY) {
        if (pressed & (GAME_KEY_A | GAME_KEY_B)) {
            menu_sound_select();
        }
        if (pressed & GAME_KEY_B) {
            return 1;
        }
        if (pressed & GAME_KEY_A) {
            (void)arena_solo_opponent(system, match->tier, match->stable_seed);
            match->phase = CT_ARENA_MATCH_CHARGING;
            ++match->revision;
        }
    } else if (match->phase == CT_ARENA_MATCH_CHARGING) {
        choose_command(system, pressed);
        tick_charge(match);
    } else if (match->phase == CT_ARENA_MATCH_ACTION) {
        choose_command(system, pressed);
        finish_action(match, system);
    } else {
        return arena_match_result_input(pressed);
    }
    return 0;
}

void arena_match_wireless_begin(const CtArenaFighter fighters[2], uint64_t seed)
{
    CtArenaMatch *match = &g_arena_match;
    unsigned revision = match->revision + 1;
    memset(match, 0, sizeof(*match));
    match->revision = revision;
    match->wireless = 1;
    match->random = seed;
    match->phase = CT_ARENA_MATCH_CHARGING;
    for (unsigned side = 0; side < 2; ++side) {
        match->fighters[side] = fighters[side];
        prepare_fighter(&match->fighters[side]);
        place_mark(&match->fighters[side]);
    }
}

void arena_match_wireless_commands(const uint8_t commands[2])
{
    CtArenaMatch *match = &g_arena_match;
    for (unsigned side = 0; side < 2; ++side) {
        unsigned item = commands[side] & CT_ARENA_COMMAND_ITEM_MASK;
        if (item < CT_ARENA_SUPPLY_COUNT) {
            match->fighters[side].command = (uint8_t)item;
            ++match->revision;
        }
        cheer(match, side, commands[side] >> CT_ARENA_COMMAND_CHEER_SHIFT);
    }
}

void arena_match_wireless_update(void)
{
    CtArenaMatch *match = &g_arena_match;
    if (match->phase == CT_ARENA_MATCH_CHARGING) {
        tick_charge(match);
    } else if (match->phase == CT_ARENA_MATCH_ACTION) {
        finish_action(match, 0);
    }
}
