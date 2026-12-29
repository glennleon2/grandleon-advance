#include "arena.h"
#include "byte_access.h"
#include "game.h"
#include "menu_sound.h"
#include "sanctum.h"
#include <string.h>

const CtArenaEquipment *arena_equipment(unsigned item)
{
    unsigned index = item - CT_ARENA_FIRST_EQUIPMENT;
    const CtSanctumItem *added;

    if (index < CT_ARENA_GEAR_COUNT) {
        return &ct_arena_equipment[index];
    }
    added = sanctum_item(item);
    return added ? &added->common : 0;
}

/* The ten adoption bytes keep their original save offsets. Training stores
   only the stable fields used by ARM9:0204C750 and 0204CE5C. */
enum {
    ERA_MASK = CT_ARENA_SUPPLIES + CT_ARENA_SUPPLY_COUNT,
    MONSTER_CLASS,
    TECHS,
    FOUND = TECHS + 3,
    NEXT_SPECIES,
    NEXT_CLASS,
    NEXT_TECH,
    TECH_SLOT,
    TRAINING_ACTIVE,
    TRAINING_DELTA,
    TRAINING_CLOCK = TRAINING_DELTA + 9,
    BONUSES = TRAINING_CLOCK + 4,
    COUNTERS = BONUSES + 18,
    RANDOM_STATE = COUNTERS + 10,
    PRIZE_RANDOM = RANDOM_STATE + 8,
    MONSTER_END = PRIZE_RANDOM + 4,
    /* Zero in files written before these two were in use. */
    TIERS_WON = MONSTER_END,
    OUTCOME,
    STABLE_END,
    STABLE_FORMAT = CT_ARENA_SERVICE_OFFSET - 1,
    STABLE_VERSION = 0x67,
    WINS = COUNTERS,
    LOSSES = COUNTERS + 2,
    CHALLENGER_COUNTER = COUNTERS + 4,
    REBIRTH_COUNTER = COUNTERS + 6,
    TRAINING_COUNT = COUNTERS + 8,
    ARENA_AWAY = 1 << 6,
    ARENA_READY = 1 << 7,
    DEPARTURE_REQUEST = 1 << 5,
    RELEASE_REQUEST = 1 << 4,
    PRESENT = 1,
    LAST_MONSTER = 63,
    MATCH_COUNTER_LIMIT = 999,
    CYCLES_PER_SECOND = 16777216,
    CYCLES_PER_FRAME = 280896,
    /* ARM9:0204CA6C adds 600 seconds. A trip takes 180 here, and a battle
       won by the party takes 60 off (DIV-017). */
    TRAINING_FRAMES = 180ull * CYCLES_PER_SECOND / CYCLES_PER_FRAME,
    BATTLE_FRAMES = (60ull * CYCLES_PER_SECOND + CYCLES_PER_FRAME - 1) / CYCLES_PER_FRAME,
    HP_ROLL = 20,
    STAT_ROLL = 3,
};

typedef char ArenaStableFits[(STABLE_END <= STABLE_FORMAT) ? 1 : -1];
CtArenaMenu g_arena_menu;
const char *const ct_arena_era_names[CT_ARENA_ERAS] = {
    "Future", "Present", "Middle Ages", "Antiquity", "Prehistory",
};
const char *const ct_arena_supply_names[CT_ARENA_SUPPLY_COUNT] = {
    "Slops",   "Flameclaw",  "Seafang",      "Duskeye",
    "Luxwing", "Hawk Talon", "Shield Cloak", "Feral Wrath",
};

static void store32(uint8_t *bytes, uint32_t value)
{
    store16(bytes, value);
    store16(bytes + 2, value >> 16);
}

static void initialize(uint8_t *system)
{
    if (system[STABLE_FORMAT] != STABLE_VERSION) {
        /* Older files may contain the former Arena scratch page here. */
        memset(system + ERA_MASK, 0, STABLE_FORMAT - ERA_MASK);
        system[STABLE_FORMAT] = STABLE_VERSION;
    }
}

void arena_visit_era(uint8_t *system, unsigned world_era)
{
    static const uint8_t destinations[] = {1, 2, 0, 4, 3, 3, 3};
    if (world_era < sizeof(destinations)) {
        initialize(system);
        system[ERA_MASK] |= (uint8_t)(1u << destinations[world_era]);
    }
}

unsigned arena_eras(const uint8_t *system, unsigned chapter)
{
    (void)chapter;
    return (system[ERA_MASK] | (1u << PRESENT)) & ((1u << CT_ARENA_ERAS) - 1);
}

const CtArenaSpecies *arena_species(const uint8_t *system)
{
    unsigned species = system[CT_ARENA_SPECIES];
    return ct_arena_species + (species <= LAST_MONSTER ? species : 0);
}

unsigned arena_class(const uint8_t *system)
{
    return system[MONSTER_CLASS] & (CT_ARENA_CLASSES - 1);
}

unsigned arena_tech(const uint8_t *system, unsigned slot)
{
    return slot < 3 ? system[TECHS + slot] : 0;
}

int arena_away(const uint8_t *system)
{
    return system[STABLE_FORMAT] == STABLE_VERSION && system[TRAINING_ACTIVE] == 1;
}

static int clamp_stat(unsigned stat, int value)
{
    int min = stat == 0 ? 1 : 0;
    int max = stat == 0 ? 9999 : 99;
    return value < min ? min : value > max ? max : value;
}

unsigned arena_stat(const uint8_t *system, unsigned stat)
{
    if (stat >= CT_ARENA_STATS) {
        return 0;
    }
    return (unsigned)clamp_stat(stat, arena_species(system)->stats[stat] +
                                          (int16_t)load16(system + BONUSES + stat * 2));
}

void arena_adopt(uint8_t *system, unsigned species)
{
    initialize(system);
    memset(system + MONSTER_CLASS, 0, MONSTER_END - MONSTER_CLASS);
    system[OUTCOME] = CT_ARENA_OUTCOME_NONE;
    system[CT_ARENA_SPECIES] = (uint8_t)species;
    system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_SPECIES] = (uint8_t)species;
}

void arena_clock(uint8_t *system, unsigned frames)
{
    if (arena_away(system)) {
        uint32_t left = load32(system + TRAINING_CLOCK);
        if (left > TRAINING_FRAMES) {
            /* A trip begun under the DS clock. */
            left = TRAINING_FRAMES;
        }
        if (left) {
            store32(system + TRAINING_CLOCK, frames < left ? left - frames : 0);
        }
    }
}

void arena_battle_won(uint8_t *system)
{
    arena_clock(system, BATTLE_FRAMES);
}

unsigned arena_training_seconds(const uint8_t *system)
{
    if (!arena_away(system)) {
        return 0;
    }
    uint32_t left = load32(system + TRAINING_CLOCK);
    left = left > TRAINING_FRAMES ? TRAINING_FRAMES : left;
    return (left * (CYCLES_PER_FRAME / 64) + CYCLES_PER_SECOND / 64 - 1) / (CYCLES_PER_SECOND / 64);
}

unsigned arena_battle_random(uint64_t *seed, unsigned bound)
{
    /* ARM9:02031D58 scales the upper word of the 64-bit generator. */
    *seed = *seed * UINT64_C(0x5D588B656C078965) + 0x269EC3u;
    return (unsigned)(((*seed >> 32) * bound) >> 32);
}

static unsigned roll(uint8_t *seed, unsigned bound)
{
    uint64_t value = load32(seed) | ((uint64_t)load32(seed + 4) << 32);
    unsigned result = arena_battle_random(&value, bound);
    store32(seed, (uint32_t)value);
    store32(seed + 4, (uint32_t)(value >> 32));
    return result;
}

static unsigned prize_roll(uint8_t *seed, unsigned bound)
{
    /* ARM9:0204D654 uses a separate 32-bit state for weighted picks. */
    uint32_t next = load32(seed) * 0x5D588B65u + 0x269EC3u;
    store32(seed, next);
    return ((next >> 16) * bound) >> 16;
}

/* Bouts that open the next class, for each class below Master. */
static const uint8_t class_bouts[] = {5, 15, 30};

unsigned arena_wins(const uint8_t *system)
{
    return load16(system + WINS);
}

unsigned arena_losses(const uint8_t *system)
{
    return load16(system + LOSSES);
}

unsigned arena_bouts_to_class(const uint8_t *system)
{
    enum { VETERAN = 2, VETERAN_LOSSES = 10 };

    unsigned rank = arena_class(system);
    unsigned losses = arena_losses(system), bouts = arena_wins(system) + losses;
    if (rank >= sizeof(class_bouts) || bouts >= class_bouts[rank] ||
        (rank == VETERAN && losses >= VETERAN_LOSSES)) {
        return 0;
    }
    return class_bouts[rank] - bouts;
}

static unsigned class_chance(unsigned rank, unsigned item)
{
    static const uint8_t chances[] = {30, 20, 20, 10};
    return chances[rank] + (item == CT_ARENA_SUPPLY_COUNT - 1 ? 35u : 0u);
}

static int can_promote(const uint8_t *system)
{
    return arena_class(system) < sizeof(class_bouts) && arena_bouts_to_class(system) == 0;
}

static int can_be_reborn(const uint8_t *system, const CtArenaSpecies *species, unsigned era)
{
    return arena_class(system) >= 2 && species->home_era == era &&
           (load16(system + TRAINING_COUNT) >= 15 || load16(system + REBIRTH_COUNTER) >= 5);
}

static int promote(uint8_t *system, const CtArenaSpecies *species, unsigned era, unsigned item)
{
    unsigned rank = arena_class(system);
    unsigned chance = class_chance(rank, item);
    if (can_promote(system) && roll(system + RANDOM_STATE, 100) < chance) {
        unsigned element = species->affinity & 3;
        system[NEXT_SPECIES] = rank == 0   ? ct_arena_promote_smidge[element][era]
                               : rank == 1 ? ct_arena_promote_initiate[element][era]
                                           : ct_arena_promote_veteran[era];
        system[NEXT_CLASS] = (uint8_t)(rank + 1);
        return 1;
    }
    if (can_be_reborn(system, species, era) && roll(system + RANDOM_STATE, 100) < chance) {
        unsigned element = rank == 3 ? roll(system + RANDOM_STATE, 4) : species->affinity & 3;
        system[NEXT_SPECIES] = ct_arena_rebirth[element][era];
        system[NEXT_CLASS] = 1;
        return 1;
    }
    return 0;
}

/* The chance to learn the technique of an elemental supply not yet known. */
static unsigned tech_chance(const uint8_t *system, unsigned era, unsigned item)
{
    static const uint8_t chances[] = {5, 35, 35, 50, 5};
    if (item < 1 || item > 4) {
        return 0;
    }
    for (unsigned i = 0; i < 3; ++i) {
        unsigned tech = system[TECHS + i];
        if (tech && ct_arena_tech_elements[tech] == item - 1) {
            return 0;
        }
    }
    return chances[era];
}

static int learn(uint8_t *system, const CtArenaSpecies *species, unsigned era, unsigned item)
{
    if (roll(system + RANDOM_STATE, 100) >= tech_chance(system, era, item)) {
        return 0;
    }
    unsigned element = item - 1;
    unsigned empty = 0;
    while (empty < 3 && system[TECHS + empty]) {
        ++empty;
    }
    system[NEXT_TECH] = species->techs[element];
    system[TECH_SLOT] = (uint8_t)(empty < 3 ? empty : roll(system + RANDOM_STATE, 3));
    return system[NEXT_TECH] != 0;
}

static int transform(uint8_t *system, const CtArenaSpecies *species, unsigned era, unsigned item)
{
    unsigned rank = arena_class(system);
    if (rank == 3 || species->affinity >= 4) {
        return 0;
    }
    unsigned column = prize_roll(system + PRIZE_RANDOM, 3);
    unsigned chance = rank == 2 ? 5 : 0;
    if (item >= 1 && item <= 4) {
        unsigned element = item - 1;
        if (species->affinity == element) {
            return 0;
        }
        column = element - (species->affinity < element);
        chance += 10;
    }
    if (roll(system + RANDOM_STATE, 100) >= chance) {
        return 0;
    }
    system[NEXT_SPECIES] = ct_arena_transform[rank][species->affinity][era][column];
    system[NEXT_CLASS] = (uint8_t)rank;
    return system[NEXT_SPECIES] != 0;
}

static uint8_t pick_prize(uint8_t *system, const CtArenaPrize *prize)
{
    unsigned random = prize_roll(system + PRIZE_RANDOM, 100);
    while (prize->weight) {
        if (random < prize->weight) {
            return prize->reward;
        }
        random -= prize->weight;
        ++prize;
    }
    return 0;
}

static void seed_stable(uint8_t *system, uint32_t seed)
{
    if (!load32(system + RANDOM_STATE) && !load32(system + RANDOM_STATE + 4)) {
        store32(system + RANDOM_STATE, seed);
        store32(system + RANDOM_STATE + 4, seed >> 1);
        store32(system + PRIZE_RANDOM, seed >> 1);
    }
}

unsigned arena_solo_scout(uint8_t *system, unsigned tier, uint32_t seed)
{
    uint8_t saved[MONSTER_END - COUNTERS];
    memcpy(saved, system + COUNTERS, sizeof(saved));
    unsigned species = arena_solo_opponent(system, tier, seed);
    memcpy(system + COUNTERS, saved, sizeof(saved));
    return species;
}

unsigned arena_solo_opponent(uint8_t *system, unsigned tier, uint32_t seed)
{
    static const uint8_t thresholds[] = {2, 2, 4, 4};
    static const uint8_t chances[] = {75, 60, 60, 50};
    static const uint8_t challengers[] = {50, 51, 53, 55};
    unsigned rank = arena_class(system);
    seed_stable(system, seed);
    if (load16(system + CHALLENGER_COUNTER) > thresholds[rank] &&
        prize_roll(system + PRIZE_RANDOM, 100) < chances[rank]) {
        store16(system + CHALLENGER_COUNTER, 0);
        return challengers[rank] +
               ((rank == 1 || rank == 2) ? prize_roll(system + PRIZE_RANDOM, 2) : 0);
    }
    const uint8_t *roster = ct_arena_solo_roster[tier][rank];
    return roster[1 + prize_roll(system + PRIZE_RANDOM, roster[0])];
}

static void count_result(uint8_t *counter)
{
    unsigned previous = load16(counter);
    if (previous < MATCH_COUNTER_LIMIT) {
        store16(counter, previous + 1);
    }
}

void arena_wireless_result(uint8_t *system, int won)
{
    count_result(system + (won ? WINS : LOSSES));
}

unsigned arena_tiers_won(const uint8_t *system)
{
    return system[TIERS_WON] & CT_ARENA_ALL_TIERS;
}

/* The first win of each tier pays a prize the party can use anywhere. */
static unsigned tier_prize_index(unsigned tier)
{
    enum { STRENGTH_CAPSULE = 205, MAGIC_CAPSULE, SPEED_CAPSULE, GOLDEN_EARRING = 161 };

    static const uint8_t prizes[CT_ARENA_TIERS] = {
        STRENGTH_CAPSULE, MAGIC_CAPSULE,         SPEED_CAPSULE,
        GOLDEN_EARRING,   CT_ARENA_ANGELS_TIARA, CT_ARENA_NU_ARCANA,
    };
    unsigned index = 1;
    while (index < UINT8_MAX && ct_arena_rewards[index].native_item != prizes[tier]) {
        ++index;
    }
    return index;
}

const CtArenaReward *arena_tier_prize(unsigned tier)
{
    return ct_arena_rewards + tier_prize_index(tier);
}

const char *arena_rival_story(unsigned species, unsigned chapter)
{
    /* Each age's first chapter in the story, then the one its line changes at. */
    static const uint8_t seen[CT_ARENA_ERAS] = {48, 0, 12, 159, 111};
    static const uint8_t later[CT_ARENA_ERAS] = {212, 204, 141, 204, 159};
    static const char *const lines[CT_ARENA_ERAS][2] = {
        {"It was raised in the ruins of 2300 A.D.", "It has heard there is a future to fight for."},
        {"It roams the hills around Truce.", "Word of your travels reached its den."},
        {"It has seen the Fiendlord's army march.",
         "The Fiendlord's war is over. It still fights."},
        {"It was bred for show in the halls of Zeal.", "It lived through the fall of Zeal."},
        {"It hunts in the jungle near Ioka.", "It came here to escape the long winter."},
    };
    if (species >= CT_ARENA_FIRST_CHALLENGER) {
        return "A challenger! It came here to face you.";
    }
    unsigned era = ct_arena_species[species].home_era;
    if (era >= CT_ARENA_ERAS || chapter < seen[era]) {
        return "It comes from an age you have not seen.";
    }
    return lines[era][chapter >= later[era]];
}

void arena_solo_result(uint8_t *system, unsigned tier, unsigned opponent, int won)
{
    count_result(system + (won ? WINS : LOSSES));
    count_result(system + CHALLENGER_COUNTER);
    unsigned trust = arena_stat(system, CT_ARENA_TRUST) + ct_arena_solo_trust[arena_class(system)];
    unsigned base = arena_species(system)->stats[CT_ARENA_TRUST];
    store16(system + BONUSES + CT_ARENA_TRUST * 2,
            (unsigned)(clamp_stat(CT_ARENA_TRUST, trust) - (int)base));
    const CtArenaPrize *prizes = ct_arena_solo_prizes[!won][tier];
    if (won && opponent >= CT_ARENA_FIRST_CHALLENGER) {
        /* A challenger pays its own prize and leaves the tier to be won. */
        store16(system + CHALLENGER_COUNTER, 0);
        system[FOUND] = pick_prize(system, ct_arena_challenger_prizes);
    } else if (won && !(system[TIERS_WON] & (1u << tier))) {
        system[TIERS_WON] |= (uint8_t)(1u << tier);
        system[FOUND] = (uint8_t)tier_prize_index(tier);
    } else {
        system[FOUND] = pick_prize(system, prizes);
    }
    system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_TIER] |= CT_ARENA_MATCH_SETTLED;
    system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_REWARDS] |= CT_ARENA_SAVE_FEE;
}

static int fixed_gain(const uint8_t *system, unsigned item, unsigned era, unsigned stat)
{
    return ct_arena_class_deltas[arena_class(system)][stat] + ct_arena_era_deltas[era][stat] +
           ct_arena_item_deltas[item][stat];
}

static unsigned gain_roll(unsigned stat)
{
    return stat == CT_ARENA_TRUST ? 1 : stat == CT_ARENA_HP ? HP_ROLL : STAT_ROLL;
}

/* The part of `chance` left when an earlier roll of `taken` succeeds first. */
static unsigned chance_after(unsigned taken, unsigned chance)
{
    enum { CERTAIN = 100 };

    return ((CERTAIN - taken) * chance + CERTAIN / 2) / CERTAIN;
}

/* A trip rolls for the next class, a rebirth and a technique in that order, and
   the first success ends it. */
void arena_forecast(const uint8_t *system, unsigned item, unsigned era, CtArenaForecast *forecast)
{
    for (unsigned stat = 0; stat < CT_ARENA_STATS; ++stat) {
        int low = fixed_gain(system, item, era, stat);
        forecast->low[stat] = (int8_t)low;
        forecast->high[stat] = (int8_t)(low + (int)gain_roll(stat) - 1);
    }
    unsigned chance = class_chance(arena_class(system), item);
    unsigned growth = can_promote(system) ? chance : 0;
    if (can_be_reborn(system, arena_species(system), era)) {
        growth += chance_after(growth, chance);
    }
    forecast->class_chance = (uint8_t)growth;
    forecast->tech_chance = (uint8_t)chance_after(growth, tech_chance(system, era, item));
}

enum CtArenaOutcome arena_outcome(const uint8_t *system)
{
    return arena_away(system) ? CT_ARENA_OUTCOME_NONE : (enum CtArenaOutcome)system[OUTCOME];
}

int arena_trained(const uint8_t *system, unsigned stat)
{
    return (int8_t)system[TRAINING_DELTA + stat];
}

int arena_trained_badly(const uint8_t *system)
{
    int balance = 0;
    for (unsigned stat = 0; stat < CT_ARENA_STATS; ++stat) {
        int change = arena_trained(system, stat);
        balance += (change > 0) - (change < 0);
    }
    return balance < 0;
}

static void start_training(uint8_t *system, unsigned item, unsigned era, uint32_t seed)
{
    const CtArenaSpecies *species = arena_species(system);
    seed_stable(system, seed);
    --system[CT_ARENA_SUPPLIES + item];
    for (unsigned stat = 0; stat < CT_ARENA_STATS; ++stat) {
        int amount = stat == CT_ARENA_TRUST ? 0 : (int)roll(system + RANDOM_STATE, gain_roll(stat));
        system[TRAINING_DELTA + stat] = (uint8_t)(amount + fixed_gain(system, item, era, stat));
    }
    if (!promote(system, species, era, item) && !learn(system, species, era, item) &&
        !transform(system, species, era, item)) {
        system[FOUND] = pick_prize(system, ct_arena_training_prizes[arena_class(system)][era]);
    }
    store16(system + TRAINING_COUNT, load16(system + TRAINING_COUNT) + 1);
    store32(system + TRAINING_CLOCK, TRAINING_FRAMES);
    system[TRAINING_ACTIVE] = 1;
    system[OUTCOME] = CT_ARENA_OUTCOME_NONE;
    system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_STABLE] |= DEPARTURE_REQUEST;
}

/* The DS keeps the service byte of these flags between visits. Files written
   before all four were kept show the first two by what the player has done. */
static void recall_introductions(uint8_t *system)
{
    if (system[CT_ARENA_SPECIES] || system[CT_ARENA_STABLE_FLAGS]) {
        system[CT_ARENA_STABLE_FLAGS] |= CT_ARENA_WELCOMED;
    }
    if (arena_wins(system) || arena_losses(system)) {
        system[CT_ARENA_STABLE_FLAGS] |= CT_ARENA_PIT_EXPLAINED;
    }
}

void arena_refresh(uint8_t *system)
{
    initialize(system);
    recall_introductions(system);
    uint8_t *service = system + CT_ARENA_SERVICE_OFFSET;
    service[CT_ARENA_SERVICE_STABLE] = system[CT_ARENA_STABLE_FLAGS];
    if (arena_away(system)) {
        service[CT_ARENA_SERVICE_STABLE] |= ARENA_AWAY;
        if (!load32(system + TRAINING_CLOCK)) {
            unsigned previous_class = arena_class(system);
            system[OUTCOME] = CT_ARENA_OUTCOME_STATS;
            if (system[NEXT_SPECIES] > 0 && system[NEXT_SPECIES] <= LAST_MONSTER) {
                system[CT_ARENA_SPECIES] = system[NEXT_SPECIES];
                system[MONSTER_CLASS] = system[NEXT_CLASS];
                system[OUTCOME] = previous_class == arena_class(system) ? CT_ARENA_OUTCOME_SPECIES
                                                                        : CT_ARENA_OUTCOME_CLASS;
                for (unsigned i = 0; i < 3; ++i) {
                    if (system[TECHS + i]) {
                        system[TECHS + i] =
                            arena_species(system)
                                ->techs[ct_arena_tech_elements[system[TECHS + i]] & 3];
                    }
                }
                if (previous_class != arena_class(system)) {
                    memset(system + COUNTERS + 4, 0, 6);
                }
            }
            if (system[NEXT_TECH] && system[TECH_SLOT] < 3) {
                system[TECHS + system[TECH_SLOT]] = system[NEXT_TECH];
                system[OUTCOME] = CT_ARENA_OUTCOME_TECH;
            }
            const CtArenaSpecies *species = arena_species(system);
            for (unsigned stat = 0; stat < CT_ARENA_STATS; ++stat) {
                unsigned base = species->stats[stat];
                int total = (int)base + (int16_t)load16(system + BONUSES + stat * 2) +
                            (int8_t)system[TRAINING_DELTA + stat];
                store16(system + BONUSES + stat * 2,
                        (unsigned)(clamp_stat(stat, total) - (int)base));
            }
            /* The changes stay for the stable to show; the next trip rewrites them. */
            memset(system + NEXT_SPECIES, 0, TRAINING_DELTA - NEXT_SPECIES);
            service[CT_ARENA_SERVICE_STABLE] |= ARENA_READY;
        }
    }
    service[CT_ARENA_SERVICE_SPECIES] =
        system[CT_ARENA_SPECIES] | (uint8_t)(arena_class(system) << 6);
}

int arena_trip_over(const uint8_t *system)
{
    return arena_away(system) && !load32(system + TRAINING_CLOCK);
}

void arena_settle_trip(uint8_t *system)
{
    arena_refresh(system);
    /* Atel667:1084 clears both flags as the monster walks in on the next entry. */
    system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_STABLE] &=
        (uint8_t)~(ARENA_AWAY | ARENA_READY);
}

const CtArenaReward *arena_found(const uint8_t *system)
{
    unsigned index = system[FOUND];
    return index && !arena_away(system) ? ct_arena_rewards + index : 0;
}

void arena_clear_found(uint8_t *system)
{
    system[FOUND] = 0;
}

static void show(unsigned page)
{
    g_arena_menu.page = (uint8_t)page;
    g_arena_menu.cursor = 0;
    g_arena_menu.scroll = 0;
    ++g_arena_menu.revision;
}

void arena_menu_begin(const uint8_t *system)
{
    show(arena_outcome(system) ? CT_ARENA_RETURNED : CT_ARENA_OVERVIEW);
}

static void move_cursor(unsigned count, uint16_t pressed)
{
    unsigned move = (pressed & GAME_KEY_DOWN) ? 1 : count - 1;
    g_arena_menu.cursor = (uint8_t)((g_arena_menu.cursor + move) % count);
    if (g_arena_menu.cursor < g_arena_menu.scroll) {
        g_arena_menu.scroll = g_arena_menu.cursor;
    } else if (g_arena_menu.page == CT_ARENA_ITEM &&
               g_arena_menu.cursor >= g_arena_menu.scroll + CT_ARENA_SUPPLY_ROWS) {
        g_arena_menu.scroll = (uint8_t)(g_arena_menu.cursor + 1 - CT_ARENA_SUPPLY_ROWS);
    }
    ++g_arena_menu.revision;
}

static int choose(uint8_t *system, unsigned chapter, uint32_t seed)
{
    unsigned cursor = g_arena_menu.cursor;
    switch (g_arena_menu.page) {
    case CT_ARENA_OVERVIEW:
        if (!arena_away(system)) {
            show(cursor == 0 ? CT_ARENA_ITEM : CT_ARENA_RELEASE);
        }
        break;
    case CT_ARENA_RETURNED:
        system[OUTCOME] = CT_ARENA_OUTCOME_NONE;
        show(CT_ARENA_OVERVIEW);
        break;
    case CT_ARENA_ITEM:
        if (system[CT_ARENA_SUPPLIES + cursor]) {
            g_arena_menu.item = (uint8_t)cursor;
            show(CT_ARENA_ERA);
        }
        break;
    case CT_ARENA_ERA:
        if (arena_eras(system, chapter) & (1u << cursor)) {
            g_arena_menu.era = (uint8_t)cursor;
            show(CT_ARENA_CONFIRM);
        }
        break;
    case CT_ARENA_CONFIRM:
        start_training(system, g_arena_menu.item, g_arena_menu.era, seed);
        return 1;
    case CT_ARENA_RELEASE:
        if (cursor == 0) {
            system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_STABLE] |= RELEASE_REQUEST;
            return 1;
        }
        show(CT_ARENA_OVERVIEW);
        break;
    }
    return 0;
}

int arena_menu_has_choice(const uint8_t *system, unsigned chapter)
{
    unsigned supplies = 0;
    switch (g_arena_menu.page) {
    case CT_ARENA_OVERVIEW:
        return !arena_away(system);
    case CT_ARENA_ITEM:
        for (unsigned item = 0; item < CT_ARENA_SUPPLY_COUNT; ++item) {
            supplies |= system[CT_ARENA_SUPPLIES + item];
        }
        return supplies != 0;
    case CT_ARENA_ERA:
        return arena_eras(system, chapter) != 0;
    default:
        return 1;
    }
}

static int menu_press(uint8_t *system, unsigned chapter, uint16_t pressed, uint32_t seed)
{
    static const uint8_t rows[] = {2, 1, CT_ARENA_SUPPLY_COUNT, CT_ARENA_ERAS, 1, 2, 1};
    unsigned seconds = arena_training_seconds(system);
    if (g_arena_menu.seconds != seconds) {
        g_arena_menu.seconds = (uint8_t)seconds;
        ++g_arena_menu.revision;
    }
    if (g_arena_menu.page == CT_ARENA_RETURNED && (pressed & GAME_KEY_B)) {
        pressed = GAME_KEY_A;
    }
    if (pressed & GAME_KEY_B) {
        if (g_arena_menu.page == CT_ARENA_OVERVIEW) {
            return 1;
        }
        show(g_arena_menu.page == CT_ARENA_CONFIRM ? CT_ARENA_ERA : CT_ARENA_OVERVIEW);
    } else if (pressed & (GAME_KEY_UP | GAME_KEY_DOWN)) {
        if (arena_menu_has_choice(system, chapter)) {
            move_cursor(rows[g_arena_menu.page], pressed);
        }
    } else if (pressed & GAME_KEY_A) {
        return choose(system, chapter, seed);
    } else if ((pressed & GAME_KEY_SELECT) && g_arena_menu.page == CT_ARENA_RECORD) {
        show(CT_ARENA_OVERVIEW);
    } else if ((pressed & GAME_KEY_SELECT) && g_arena_menu.page == CT_ARENA_OVERVIEW &&
               !arena_away(system)) {
        show(CT_ARENA_RECORD);
    }
    return 0;
}

int arena_menu_input(uint8_t *system, unsigned chapter, uint16_t pressed, uint32_t seed)
{
    uint8_t page = g_arena_menu.page, cursor = g_arena_menu.cursor;
    int close;

    menu_sound_begin();
    close = menu_press(system, chapter, pressed, seed);
    if (pressed) {
        int changed = close || page != g_arena_menu.page || cursor != g_arena_menu.cursor;

        if (!changed && (pressed & GAME_KEY_A)) {
            menu_sound_refused();
        }
        menu_sound_end(changed);
    }
    return close;
}
