#ifndef CTA_ARENA_H
#define CTA_ARENA_H
#include <stdint.h>

enum {
    CT_ARENA_SCENE = 667,
    CT_ARENA_ARRIVAL_X = 2,
    CT_ARENA_ARRIVAL_Y = 13,
    CT_ARENA_ARRIVAL_FACING = 1,
    CT_ARENA_GATE_X = 27,
    CT_ARENA_GATE_Y = 16,
    CT_ARENA_GATE_CHAPTER = 0x4D,
    CT_ARENA_GATE_MESSAGE = 255,
    CT_ARENA_FIELD_ORIGIN = 1,
    CT_ARENA_TITLE_ORIGIN = 2,
    CT_ARENA_ORIGIN_MASK = CT_ARENA_FIELD_ORIGIN | CT_ARENA_TITLE_ORIGIN,
    CT_ARENA_EXIT_SERVICE = 0x82,
    CT_ARENA_SERVICE_OFFSET = 0x2EE0,
    CT_ARENA_SERVICE_BYTES = 16,
    CT_ARENA_SERVICE_SPECIES = 0x0B,
    CT_ARENA_SERVICE_STABLE = 0x0C,
    CT_ARENA_SERVICE_ENTRY = 0x0E,
    CT_ARENA_SERVICE_REWARDS = 0x09,
    CT_ARENA_SERVICE_TIER = 0x0D,
    CT_ARENA_MATCH_SETTLED = 0x80,
    CT_ARENA_SAVE_PRIZE = 1,
    CT_ARENA_SAVE_FEE = 2,
    CT_ARENA_SAVE_EQUIPMENT = 4,
    CT_ARENA_STATE_OFFSET = 0x2E90,
    CT_ARENA_SPECIES = CT_ARENA_STATE_OFFSET,
    CT_ARENA_STABLE_FLAGS,
    CT_ARENA_SUPPLIES,
    CT_ARENA_SUPPLY_COUNT = 8,
    CT_ARENA_STATE_BYTES = CT_ARENA_SERVICE_OFFSET - CT_ARENA_STATE_OFFSET,
    CT_ARENA_FIRST_SUPPLY = 0x4014,
    CT_ARENA_FIRST_SUPPLY_GUIDE = 279,
    CT_ARENA_SUPPLY_LIMIT = 99,
    /* The supplies the training page shows at once, over what the marked one does. */
    CT_ARENA_SUPPLY_ROWS = 6,
    CT_ARENA_STARTER_COUNT = 4,
    /* What the Arena's people have told the player once: the stable's welcome,
       the Pit's, the word about saving, and the starter kit. */
    CT_ARENA_WELCOMED = 1 << 0,
    CT_ARENA_PIT_EXPLAINED = 1 << 1,
    CT_ARENA_TUTORIAL_FLAGS =
        CT_ARENA_WELCOMED | CT_ARENA_PIT_EXPLAINED | (1 << 2) | (1 << 3),
    CT_ARENA_STABLE_MENU = 4,
    CT_ARENA_MATCH_MENU = 6,
    CT_ARENA_WIRELESS_MENU = 8,
    CT_ARENA_SHOP_MENU = 10,
    CT_ARENA_SHOP_CATALOG = 0x98,
    CT_ARENA_SPECIAL = 10,
    CT_ARENA_SCREEN = 12,
    CT_ARENA_STATS = 9,
    CT_ARENA_ERAS = 5,
    CT_ARENA_CLASSES = 4,
    CT_ARENA_TIERS = 6,
    CT_ARENA_ALL_TIERS = (1 << CT_ARENA_TIERS) - 1,
    CT_ARENA_FIRST_CHALLENGER = 50,
    CT_ARENA_GEAR_OFFSET = 0x2EF0,
    CT_ARENA_GEAR_COUNT = 7,
    CT_ARENA_FIRST_EQUIPMENT = 0xF2,
    CT_ARENA_ANGELS_TIARA = CT_ARENA_FIRST_EQUIPMENT,
    CT_ARENA_NU_ARCANA,
};

enum CtArenaEquipmentEffect {
    CT_ARENA_GEAR_TIARA,
    CT_ARENA_GEAR_ARCANA,
    CT_ARENA_GEAR_LIGHT,
    CT_ARENA_GEAR_WATER,
    CT_ARENA_GEAR_FIRE,
    CT_ARENA_GEAR_SHADOW,
    CT_ARENA_GEAR_PHYSICAL,
    /* Effects of the Lost Sanctum's gear (src/bonus/sanctum.c). */
    CT_GEAR_PLAIN,
    CT_GEAR_COUNTER,
    CT_GEAR_HALF_MP,
    CT_GEAR_ELEMENTS,
    /* Effects of the Dimensional Vortex's gear (src/battle/battle_math.c). */
    CT_GEAR_FIXED_DAMAGE,
    CT_GEAR_DAMAGE_UP,
};

typedef struct CtArenaEquipment {
    const char *name, *line; /* the menus' one-line description */
    uint8_t item_class, equip_mask, defence, chance, effect;
} CtArenaEquipment;

extern const CtArenaEquipment ct_arena_equipment[CT_ARENA_GEAR_COUNT];

/* The DS record of an item the SNES release does not have, or 0. */
const CtArenaEquipment *arena_equipment(unsigned item);

enum {
    CT_ARENA_BRIDGE_HEIGHT = 128,
    CT_ARENA_BRIDGE_COLORS = 47,
    CT_ARENA_ART_READY = 0,
    CT_ARENA_ART_IDLE,
    CT_ARENA_ART_OTHER_IDLE,
    CT_ARENA_ART_ATTACK,
    CT_ARENA_ART_CRITICAL,
    CT_ARENA_ART_TECH,
    CT_ARENA_ART_DEFEAT,
    CT_ARENA_ART_SEQUENCES,
    /* Blinded, confused and slowed, in the order of CtArenaFighter.ailment. */
    CT_ARENA_AILMENTS = 3,
};

typedef struct CtArenaArtFrame {
    const uint8_t *pixels;
    uint8_t width, height;
    int8_t x, y;
    uint8_t duration;
} CtArenaArtFrame;

typedef struct CtArenaArtSequence {
    const CtArenaArtFrame *frames;
    uint8_t count;
    uint16_t duration;
} CtArenaArtSequence;

typedef struct CtArenaArtMonster {
    const CtArenaArtSequence *sequences;
    const uint16_t *palette;
} CtArenaArtMonster;

extern const uint8_t ct_arena_bridge[];
extern const uint16_t ct_arena_bridge_palette[CT_ARENA_BRIDGE_COLORS];
extern const CtArenaArtMonster ct_arena_art_monsters[64];
/* The picture over an ailing monster (Chara_0180, animations 10, 19 and 23). */
extern const CtArenaArtSequence ct_arena_ailment_art[CT_ARENA_AILMENTS];
extern const uint16_t ct_arena_ailment_palette[16];
/* The small and the large heart over a monster after a good cheer. */
extern const CtArenaArtFrame ct_arena_heart_art[2];
extern const uint16_t ct_arena_heart_palette[16];

enum CtArenaStat {
    CT_ARENA_HP,
    CT_ARENA_STRENGTH,
    CT_ARENA_SPEED,
    CT_ARENA_DODGE,
    CT_ARENA_MAGIC_GUARD,
    CT_ARENA_CRITICAL,
    CT_ARENA_MAGIC,
    CT_ARENA_GUARD,
    CT_ARENA_TRUST,
};

extern const char *const ct_arena_starter_status[CT_ARENA_STARTER_COUNT];

typedef struct CtArenaSpecies {
    const char *name;
    uint16_t stats[CT_ARENA_STATS];
    uint8_t affinity, home_era, attack, techs[4];
} CtArenaSpecies;

typedef struct CtArenaReward {
    uint16_t packed_id;
    uint16_t guide_item;
    uint8_t native_item;
    const char *name;
} CtArenaReward;

typedef struct CtArenaPrize {
    uint8_t weight, reward;
} CtArenaPrize;

typedef struct CtArenaSoloProfile {
    uint8_t min_modifier, max_modifier, min_ai, max_ai;
} CtArenaSoloProfile;

extern const CtArenaSpecies ct_arena_species[64];
extern const CtArenaReward ct_arena_rewards[];
extern const int8_t ct_arena_class_deltas[CT_ARENA_CLASSES][CT_ARENA_STATS];
extern const int8_t ct_arena_era_deltas[CT_ARENA_ERAS][CT_ARENA_STATS];
extern const int8_t ct_arena_item_deltas[CT_ARENA_SUPPLY_COUNT][CT_ARENA_STATS];
extern const CtArenaPrize *const ct_arena_training_prizes[CT_ARENA_CLASSES][CT_ARENA_ERAS];
extern const CtArenaPrize *const ct_arena_solo_prizes[2][CT_ARENA_TIERS];
extern const CtArenaPrize *const ct_arena_challenger_prizes;
extern const uint8_t ct_arena_solo_roster[CT_ARENA_TIERS][CT_ARENA_CLASSES][9];
extern const CtArenaSoloProfile ct_arena_solo_profiles[CT_ARENA_CLASSES][CT_ARENA_TIERS + 1];
extern const int16_t ct_arena_solo_modifiers[9][CT_ARENA_STATS];
extern const uint8_t ct_arena_solo_ai[16][CT_ARENA_SUPPLY_COUNT];
extern const uint8_t ct_arena_solo_trust[CT_ARENA_CLASSES];
extern const uint16_t ct_arena_tier_fees[CT_ARENA_TIERS];
extern const uint16_t ct_arena_supply_prices[CT_ARENA_SUPPLY_COUNT];
/* FFFF excludes a native item from the Arena sell list. */
extern const uint16_t ct_arena_shop_sell_prices[256];
extern const uint8_t ct_arena_tech_power[256];
extern const uint8_t ct_arena_tech_ailment[256];
extern const uint8_t ct_arena_promote_smidge[4][5], ct_arena_promote_initiate[4][5];
extern const uint8_t ct_arena_promote_veteran[5], ct_arena_rebirth[4][5];
extern const uint8_t ct_arena_transform[3][4][5][3], ct_arena_tech_elements[256];

enum CtArenaPage {
    CT_ARENA_OVERVIEW,
    CT_ARENA_RECORD,
    CT_ARENA_ITEM,
    CT_ARENA_ERA,
    CT_ARENA_CONFIRM,
    CT_ARENA_RELEASE,
    CT_ARENA_RETURNED
};

/* What a training trip changed besides the stats, until the stable shows it. */
enum CtArenaOutcome {
    CT_ARENA_OUTCOME_NONE,
    CT_ARENA_OUTCOME_STATS,
    CT_ARENA_OUTCOME_CLASS,
    CT_ARENA_OUTCOME_SPECIES,
    CT_ARENA_OUTCOME_TECH,
};

/* The range a stat change can take and the chances of the larger changes. */
typedef struct CtArenaForecast {
    int8_t low[CT_ARENA_STATS], high[CT_ARENA_STATS];
    uint8_t class_chance, tech_chance;
} CtArenaForecast;

typedef struct CtArenaMenu {
    uint8_t page, cursor, item, era, seconds;
    uint8_t scroll; /* the first supply shown */
    unsigned revision;
} CtArenaMenu;

extern CtArenaMenu g_arena_menu;
extern const char *const ct_arena_era_names[CT_ARENA_ERAS];
extern const char *const ct_arena_supply_names[CT_ARENA_SUPPLY_COUNT];
/* The effect a match shows for a supply, and the menus' one-line description. */
extern const char *const ct_arena_supply_descriptions[CT_ARENA_SUPPLY_COUNT];
extern const char *const ct_arena_supply_lines[CT_ARENA_SUPPLY_COUNT];
/* What training with a supply, or in an era, does; a supply's may take two lines. */
extern const char *const ct_arena_training_item_lines[CT_ARENA_SUPPLY_COUNT];
extern const char *const ct_arena_training_era_lines[CT_ARENA_ERAS];

/* Record entry into an original world map for the training destination list. */
void arena_visit_era(uint8_t *system, unsigned world_era);
/* Advance an active training session by elapsed GBA refreshes. */
void arena_clock(uint8_t *system, unsigned frames);
/* Publish the stable on field entry, applying a finished session once. */
void arena_refresh(uint8_t *system);
/* Report whether the monster in training is due back. */
int arena_trip_over(const uint8_t *system);
/* Apply a finished trip without the walk home that a field entry plays. */
void arena_settle_trip(uint8_t *system);
/* Return the active stable monster or the empty-species record. */
const CtArenaSpecies *arena_species(const uint8_t *system);
/* Read a displayed stat after training and species changes. */
unsigned arena_stat(const uint8_t *system, unsigned stat);
/* Read the current monster class and the available training destinations. */
unsigned arena_class(const uint8_t *system);
unsigned arena_eras(const uint8_t *system, unsigned chapter);
/* Read one of the three learned-tech slots and whether the monster is away. */
unsigned arena_tech(const uint8_t *system, unsigned slot);
int arena_away(const uint8_t *system);
/* Shorten the trip of a monster in training after the party wins a battle. */
void arena_battle_won(uint8_t *system);
/* Read the seconds left of a training trip, rounded up. */
unsigned arena_training_seconds(const uint8_t *system);
/* Report what a training trip with this supply and destination can bring. */
void arena_forecast(const uint8_t *system, unsigned item, unsigned era, CtArenaForecast *forecast);
/* Read the last trip's outcome, or its change to one stat, until it is seen. */
enum CtArenaOutcome arena_outcome(const uint8_t *system);
int arena_trained(const uint8_t *system, unsigned stat);
/* Report whether more stats fell than rose on the last trip. */
int arena_trained_badly(const uint8_t *system);
/* Read the bouts left before the next class change can happen, or 0. */
unsigned arena_bouts_to_class(const uint8_t *system);
/* The monster's matches won and lost, each at most 999. */
unsigned arena_wins(const uint8_t *system);
unsigned arena_losses(const uint8_t *system);
/* Report the won solo tiers, one bit each, and a tier's first-win prize. */
unsigned arena_tiers_won(const uint8_t *system);
const CtArenaReward *arena_tier_prize(unsigned tier);
/* Describe where a rival comes from, as far as the story has shown it. */
const char *arena_rival_story(unsigned species, unsigned chapter);
/* Return a found training item until the field award step accepts it. */
const CtArenaReward *arena_found(const uint8_t *system);
void arena_clear_found(uint8_t *system);
/* Advance the source battle RNG by one scaled roll. */
unsigned arena_battle_random(uint64_t *seed, unsigned bound);
/* Name the opponent arena_solo_opponent will select, changing nothing. */
unsigned arena_solo_scout(uint8_t *system, unsigned tier, uint32_t seed);
/* Select a DS solo opponent and update the stable challenger counter. */
unsigned arena_solo_opponent(uint8_t *system, unsigned tier, uint32_t seed);
/* Apply the DS solo result and stage its prize for the inventory. */
void arena_solo_result(uint8_t *system, unsigned tier, unsigned opponent, int won);
/* Record a completed interdimensional battle in the stable. */
void arena_wireless_result(uint8_t *system, int won);
/* Reset the monster record when a new Smidge is adopted or one is released. */
void arena_adopt(uint8_t *system, unsigned species);
/* Report whether the open page has anything the cursor could choose. */
int arena_menu_has_choice(const uint8_t *system, unsigned chapter);
/* Open the stable and consume menu input. A true result closes it. */
void arena_menu_begin(const uint8_t *system);
int arena_menu_input(uint8_t *system, unsigned chapter, uint16_t pressed, uint32_t seed);

#endif
