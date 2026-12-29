/* Rules of the Arena of the Ages: the cheer, training trips and tier prizes. */
#include "arena.h"
#include "arena_match.h"
#include "arena_wireless.h"
#include "event_vm.h"
#include "game.h"
#include <string.h>

extern EventVm *world_test_events(void);
extern uint32_t save_test_count, save_test_fail_line;
#define CHECK(c)                                     \
    do {                                             \
        ++save_test_count;                           \
        if (!(c)) {                                  \
            save_test_fail_line = 10000u + __LINE__; \
            return 1;                                \
        }                                            \
    } while (0)

enum {
    SEED = 12345,
    HOME = 0,
    RIVAL = 1,
    SLOPS = 0,
    FIRST_ELEMENT = 1,
    SHIELD_CLOAK = 6,
    CONFUSED = 1,
    STABLE_VERSION_BYTE = CT_ARENA_SERVICE_OFFSET - 1,
    STABLE_VERSION = 0x67,
    TIERS_WON_BYTE = 0x2EDA,
    OUTCOME_BYTE = 0x2EDB,
    CLASS_BYTE = 0x2E9B,
    WINS_BYTE = 0x2EC4,
    TRIPS_BYTE = 0x2ECC,
    TRAINING_CLOCK_BYTE = 0x2EAE,
    TRIP_FRAMES = 10750,
    BATTLE_FRAMES = 3584,
    DS_TRIP_FRAMES = 35837,
    TRIPS_PER_PERCENT = 10,
};

/* A stable with one Smidge and the match page for the first tier. */
static uint8_t *new_stable(void)
{
    uint8_t *system = world_test_events()->system;
    memset(system + CT_ARENA_STATE_OFFSET, 0, CT_ARENA_STATE_BYTES + CT_ARENA_SERVICE_BYTES);
    arena_adopt(system, 1);
    return system;
}

static uint8_t *begin_match(void)
{
    uint8_t *system = new_stable();
    (void)arena_match_begin(system, SEED);
    (void)arena_match_tick(system, GAME_KEY_A);
    /* The rival never acts first in these cases. */
    g_arena_match.fighters[RIVAL].charge_limit = UINT16_MAX;
    return system;
}

static void set_fill(unsigned side, unsigned fill)
{
    CtArenaFighter *fighter = &g_arena_match.fighters[side];
    fighter->charge = (uint16_t)((fill * fighter->charge_limit + CT_ARENA_GAUGE_WIDTH - 1) /
                                 CT_ARENA_GAUGE_WIDTH);
}

static int test_cheer_window(void)
{
    static const struct {
        int8_t past_mark_start;
        uint8_t result, close;
    } cases[] = {
        {-CT_ARENA_CLOSE_WIDTH, CT_ARENA_CHEER_EARLY, 0},
        {1 - CT_ARENA_CLOSE_WIDTH, CT_ARENA_CHEER_EARLY, 1},
        {0, CT_ARENA_CHEER_EARLY, 1},
        {1, CT_ARENA_CHEER_GOOD, 1},
        {CT_ARENA_CHEER_WIDTH, CT_ARENA_CHEER_GOOD, 1},
        {CT_ARENA_CHEER_WIDTH + 2, CT_ARENA_CHEER_LATE, 1},
        {CT_ARENA_CHEER_WIDTH + CT_ARENA_CLOSE_WIDTH + 1, CT_ARENA_CHEER_LATE, 1},
        {CT_ARENA_CHEER_WIDTH + CT_ARENA_CLOSE_WIDTH + 2, CT_ARENA_CHEER_LATE, 0},
    };

    enum { CASES = sizeof(cases) / sizeof(cases[0]) };

    for (unsigned run = 0; run < CASES * CT_ARENA_MARK_PLACES; ++run) {
        unsigned i = run % CASES;
        uint8_t *system = begin_match();
        CtArenaFighter *fighter = &g_arena_match.fighters[HOME];
        CHECK(fighter->cheers == CT_ARENA_CHEERS && !fighter->cheer);
        fighter->mark = (uint8_t)(run / CASES);
        unsigned fill = (unsigned)((int)arena_match_mark_start(fighter) + cases[i].past_mark_start);
        set_fill(HOME, fill);
        CHECK(arena_match_gauge_fill(fighter) == fill);
        (void)arena_match_tick(system, GAME_KEY_A);
        CHECK(fighter->cheer == cases[i].result);
        CHECK(g_arena_match.close_cheer == cases[i].close);
        CHECK(fighter->cheers == CT_ARENA_CHEERS - 1);
        /* One try in a turn, whatever it came to. */
        (void)arena_match_tick(system, GAME_KEY_A);
        CHECK(fighter->cheer == cases[i].result && fighter->cheers == CT_ARENA_CHEERS - 1);
    }
    return 0;
}

static int test_cheer_needs_the_gauge(void)
{
    uint8_t *system = begin_match();
    CtArenaFighter *fighter = &g_arena_match.fighters[HOME];
    set_fill(HOME, arena_match_mark_start(fighter) + 4);
    (void)arena_match_tick(system, GAME_KEY_L);
    CHECK(g_arena_match.items_open);
    /* A belongs to the item window while it covers the gauges. */
    (void)arena_match_tick(system, GAME_KEY_A);
    CHECK(!fighter->cheer && fighter->cheers == CT_ARENA_CHEERS);
    (void)arena_match_tick(system, GAME_KEY_B);
    fighter->charge = fighter->charge_limit;
    (void)arena_match_tick(system, 0);
    CHECK(g_arena_match.phase == CT_ARENA_MATCH_ACTION && g_arena_match.actor == HOME);
    CHECK(!arena_match_can_cheer(HOME));
    (void)arena_match_tick(system, GAME_KEY_A);
    CHECK(!fighter->cheer && fighter->cheers == CT_ARENA_CHEERS);
    return 0;
}

/* While the rival acts the gauge stands still: a press then neither cheers nor costs one. */
static int test_no_cheer_on_a_stopped_gauge(void)
{
    enum { PRESS_ON_ITS_WAY = 3 };

    for (unsigned late = 0; late < 2; ++late) {
        uint8_t *system = begin_match();
        CtArenaFighter *fighter = &g_arena_match.fighters[HOME];
        set_fill(HOME, arena_match_mark_start(fighter) + 1);
        g_arena_match.phase = CT_ARENA_MATCH_ACTION;
        g_arena_match.actor = RIVAL;
        g_arena_match.pause = CT_ARENA_ACTION_FRAMES;
        for (unsigned i = 0; i < (late ? CT_ARENA_ACTION_FRAMES / 2 : PRESS_ON_ITS_WAY); ++i) {
            (void)arena_match_tick(system, 0);
        }
        (void)arena_match_tick(system, GAME_KEY_A);
        CHECK(fighter->cheer == (late ? CT_ARENA_CHEER_NONE : CT_ARENA_CHEER_GOOD));
        CHECK(fighter->cheers == CT_ARENA_CHEERS - !late);
    }
    return 0;
}

/* The mark holds still while the gauge fills, moves between turns and keeps to its range. */
static int test_mark_places(void)
{
    enum { LOW_PERCENT = 23, HIGH_PERCENT = 89, QUARTERS = 4 };

    uint32_t seen = 0; /* the quarters of the range that were used */
    for (uint32_t seed = SEED; seed < SEED + 8; ++seed) {
        uint8_t *system = new_stable();
        CHECK(arena_match_begin(system, seed));
        (void)arena_match_tick(system, GAME_KEY_A);
        const CtArenaFighter *fighter = &g_arena_match.fighters[HOME];
        unsigned mark = fighter->mark, charge = 0;
        for (unsigned frame = 0; frame < 12000 && g_arena_match.phase != CT_ARENA_MATCH_RESULT;
             ++frame) {
            unsigned start = arena_match_mark_start(fighter);
            CHECK(start * 100 >= LOW_PERCENT * CT_ARENA_GAUGE_WIDTH);
            CHECK((start + CT_ARENA_CHEER_WIDTH) * 100 <= HIGH_PERCENT * CT_ARENA_GAUGE_WIDTH);
            CHECK(fighter->mark == mark || !fighter->charge || fighter->charge < charge);
            seen |= 1u << fighter->mark * QUARTERS / CT_ARENA_MARK_PLACES;
            mark = fighter->mark;
            charge = fighter->charge;
            (void)arena_match_tick(system, 0);
        }
    }
    CHECK(seen == (1u << QUARTERS) - 1);
    return 0;
}

/* One action's damage with a given cheer, from the same random state. */
static unsigned damage_with(unsigned cheer)
{
    uint8_t *system = begin_match();
    CtArenaFighter *fighter = &g_arena_match.fighters[HOME];
    fighter->stats[CT_ARENA_CRITICAL] = 0;
    g_arena_match.fighters[RIVAL].stats[CT_ARENA_DODGE] = 0;
    g_arena_match.random = 0x123456789ull;
    fighter->cheer = cheer & 3;
    fighter->charge = fighter->charge_limit;
    (void)arena_match_tick(system, 0);
    return g_arena_match.amount;
}

static int test_cheer_strength(void)
{
    unsigned plain = damage_with(CT_ARENA_CHEER_NONE);
    CHECK(plain > 0);
    CHECK(damage_with(CT_ARENA_CHEER_GOOD) == plain * 7 / 5);
    CHECK(damage_with(CT_ARENA_CHEER_EARLY) == plain);
    CHECK(damage_with(CT_ARENA_CHEER_LATE) == plain);
    /* The cheer lasts for its action only. */
    (void)damage_with(CT_ARENA_CHEER_GOOD);
    uint8_t *system = world_test_events()->system;
    for (unsigned frame = 0; frame < CT_ARENA_ACTION_FRAMES; ++frame) {
        CHECK(g_arena_match.fighters[HOME].cheer == CT_ARENA_CHEER_GOOD);
        (void)arena_match_tick(system, 0);
    }
    CHECK(!g_arena_match.fighters[HOME].cheer);
    return 0;
}

static int test_cheer_makes_it_obey(void)
{
    for (unsigned cheer = CT_ARENA_CHEER_NONE; cheer <= CT_ARENA_CHEER_LATE; ++cheer) {
        uint8_t *system = begin_match();
        CtArenaFighter *fighter = &g_arena_match.fighters[HOME];
        fighter->command = SLOPS;
        fighter->hp = 100;
        fighter->ailment[CONFUSED] = 3;
        fighter->cheer = cheer & 3;
        fighter->charge = fighter->charge_limit;
        (void)arena_match_tick(system, 0);
        CHECK((g_arena_match.action == CT_ARENA_ITEM_ACTION) == (cheer == CT_ARENA_CHEER_GOOD));
        CHECK((fighter->command == CT_ARENA_NO_ITEM) == (cheer == CT_ARENA_CHEER_GOOD));
    }
    return 0;
}

/* Play one bout with A pressed on every refresh, or never. */
static uint32_t play_bout(uint16_t keys)
{
    uint8_t *system = new_stable();
    (void)arena_match_begin(system, SEED);
    (void)arena_match_tick(system, GAME_KEY_A);
    unsigned frame = 0;
    while (frame < 12000 && g_arena_match.phase != CT_ARENA_MATCH_RESULT) {
        (void)arena_match_tick(system, keys);
        ++frame;
    }
    return frame << 16 | (g_arena_match.fighters[HOME].hp ^ g_arena_match.fighters[RIVAL].hp);
}

static int test_mashing_changes_nothing(void)
{
    uint32_t untouched = play_bout(0);
    CHECK(g_arena_match.fighters[HOME].cheers == CT_ARENA_CHEERS);
    CHECK(play_bout(GAME_KEY_A) == untouched);
    return 0;
}

/* Report whether every side a script entry cheers for can still cheer in its turn. */
static int entry_playable(const uint8_t commands[2])
{
    for (unsigned side = 0; side < 2; ++side) {
        if (commands[side] >> CT_ARENA_COMMAND_CHEER_SHIFT && !arena_match_can_cheer(side)) {
            return 0;
        }
    }
    return 1;
}

/* Run a link bout from one command list and digest every step's state. */
static uint32_t link_digest(void)
{
    static const uint8_t script[][2] = {
        {CT_ARENA_NO_ITEM, SLOPS},
        {CT_ARENA_NO_ITEM | CT_ARENA_CHEER_GOOD << CT_ARENA_COMMAND_CHEER_SHIFT, CT_ARENA_NO_ITEM},
        {SHIELD_CLOAK, CT_ARENA_NO_ITEM | CT_ARENA_CHEER_EARLY << CT_ARENA_COMMAND_CHEER_SHIFT},
        {2 | CT_ARENA_CHEER_LATE << CT_ARENA_COMMAND_CHEER_SHIFT,
         3 | CT_ARENA_CHEER_GOOD << CT_ARENA_COMMAND_CHEER_SHIFT},
    };

    enum { SCRIPT_ENTRIES = sizeof(script) / sizeof(script[0]), SCRIPT_STEP = 60 };

    unsigned entry = 0;
    CtArenaFighter fighters[2];
    uint32_t digest = 2166136261u;
    arena_match_home(&fighters[0], new_stable());
    fighters[1] = fighters[0];
    fighters[1].species = 2;
    arena_match_wireless_begin(fighters, 0x1122334455667788ull);
    for (unsigned step = 0; step < 12000 && g_arena_match.phase != CT_ARENA_MATCH_RESULT; ++step) {
        static const uint8_t none[2] = {CT_ARENA_NO_ITEM, CT_ARENA_NO_ITEM};
        int scripted =
            step % SCRIPT_STEP == 0 && entry < SCRIPT_ENTRIES && entry_playable(script[entry]);
        arena_match_wireless_commands(scripted ? script[entry++] : none);
        arena_match_wireless_update();
        const uint8_t *bytes = (const uint8_t *)g_arena_match.fighters;
        for (unsigned i = 0; i < sizeof(g_arena_match.fighters); ++i) {
            digest = (digest ^ bytes[i]) * 16777619u;
        }
        digest ^= (uint32_t)g_arena_match.random;
    }
    return digest;
}

static int test_link_commands(void)
{
    CHECK(arena_match_command_valid(CT_ARENA_NO_ITEM) && arena_match_command_valid(SLOPS));
    CHECK(arena_match_command_valid(CT_ARENA_NO_ITEM | CT_ARENA_CHEER_LATE
                                                           << CT_ARENA_COMMAND_CHEER_SHIFT));
    CHECK(!arena_match_command_valid(CT_ARENA_NO_ITEM + 1));
    CHECK(!arena_match_command_valid((CT_ARENA_CHEER_LATE + 1) << CT_ARENA_COMMAND_CHEER_SHIFT));
    CHECK(link_digest() == link_digest());
    CHECK(g_arena_match.phase == CT_ARENA_MATCH_RESULT);
    CHECK(g_arena_match.fighters[0].cheers == CT_ARENA_CHEERS - 2);
    CHECK(g_arena_match.fighters[1].cheers == CT_ARENA_CHEERS - 2);
    /* The bouts without cheers used packets 10 to 13 of the same family. */
    CHECK(arena_wireless_other_version(0x43544110) && arena_wireless_other_version(0x43544113));
    /* Those with the wider mark used 20 to 23. */
    CHECK(arena_wireless_other_version(0x43544120) && arena_wireless_other_version(0x43544123));
    CHECK(!arena_wireless_other_version(0x43544130) && !arena_wireless_other_version(0x43544133));
    CHECK(!arena_wireless_other_version(0) && !arena_wireless_other_version(0x12345678));
    return 0;
}

static int test_scouting_keeps_the_rival(void)
{
    uint8_t *system = new_stable();
    uint8_t before[CT_ARENA_STATE_BYTES];
    memcpy(before, system + CT_ARENA_STATE_OFFSET, sizeof(before));
    CHECK(arena_match_begin(system, SEED));
    unsigned rival = g_arena_match.fighters[RIVAL].species;
    CHECK(rival && g_arena_match.fighters[RIVAL].hp);
    CHECK(arena_match_tick(system, GAME_KEY_B));
    for (unsigned i = 0; i < sizeof(before); ++i) {
        CHECK(before[i] == system[CT_ARENA_STATE_OFFSET + i]);
    }
    CHECK(arena_match_begin(system, SEED) && !arena_match_tick(system, GAME_KEY_A));
    CHECK(g_arena_match.fighters[RIVAL].species == rival);
    return 0;
}

/* Each message gives way to the next by itself, and only the last can be left. */
static int test_result_messages(void)
{
    (void)play_bout(0);
    CHECK(g_arena_match.phase == CT_ARENA_MATCH_RESULT && g_arena_match.reward);
    for (unsigned message = CT_ARENA_SHOW_OUTCOME; message < CT_ARENA_SHOW_LEAVE; ++message) {
        unsigned revision = g_arena_match.revision;
        for (unsigned frame = 0; frame < CT_ARENA_RESULT_FRAMES; ++frame) {
            CHECK(arena_match_result_message() == message && g_arena_match.revision == revision);
            CHECK(!arena_match_result_input(0));
        }
        CHECK(g_arena_match.revision == revision + 1);
    }
    CHECK(arena_match_result_message() == CT_ARENA_SHOW_LEAVE);
    CHECK(!arena_match_result_input(0) && arena_match_result_input(GAME_KEY_A));
    /* Without a prize the way out follows the outcome. */
    arena_match_announce(0);
    CHECK(arena_match_result_message() == CT_ARENA_SHOW_OUTCOME &&
          !arena_match_result_input(GAME_KEY_A));
    CHECK(arena_match_result_message() == CT_ARENA_SHOW_LEAVE);
    return 0;
}

static int test_tier_prizes(void)
{
    static const uint8_t items[CT_ARENA_TIERS] = {
        205, 206, 207, 161, CT_ARENA_ANGELS_TIARA, CT_ARENA_NU_ARCANA};
    uint8_t *system = new_stable();
    CHECK(!arena_tiers_won(system));
    for (unsigned tier = 0; tier < CT_ARENA_TIERS; ++tier) {
        CHECK(arena_tier_prize(tier)->native_item == items[tier]);
        arena_solo_result(system, tier, 1, 0);
        CHECK(!(arena_tiers_won(system) & (1u << tier)));
        arena_solo_result(system, tier, CT_ARENA_FIRST_CHALLENGER, 1);
        CHECK(!(arena_tiers_won(system) & (1u << tier)));
        arena_solo_result(system, tier, 1, 1);
        CHECK(arena_found(system)->native_item == items[tier]);
        CHECK(arena_tiers_won(system) == (2u << tier) - 1);
    }
    CHECK(arena_tiers_won(system) == CT_ARENA_ALL_TIERS);
    /* A new monster keeps the record of the tiers. */
    arena_adopt(system, 2);
    CHECK(arena_tiers_won(system) == CT_ARENA_ALL_TIERS);
    return 0;
}

/* Send the Smidge to the Present with one Slops. */
static uint8_t *send_away(void)
{
    uint8_t *system = new_stable();
    system[CT_ARENA_SUPPLIES] = 1;
    arena_menu_begin(system);
    (void)arena_menu_input(system, 0, GAME_KEY_A, 1);
    (void)arena_menu_input(system, 0, GAME_KEY_A, 1);
    (void)arena_menu_input(system, 0, GAME_KEY_DOWN, 1);
    (void)arena_menu_input(system, 0, GAME_KEY_A, 1);
    (void)arena_menu_input(system, 0, GAME_KEY_A, 1);
    return system;
}

/* Select opens and closes the record, except while the monster is away. */
static int test_stable_record(void)
{
    uint8_t *system = new_stable();
    arena_menu_begin(system);
    CHECK(!arena_menu_input(system, 0, GAME_KEY_SELECT, 1) && g_arena_menu.page == CT_ARENA_RECORD);
    CHECK(!arena_menu_input(system, 0, GAME_KEY_A, 1) && g_arena_menu.page == CT_ARENA_RECORD);
    CHECK(!arena_menu_input(system, 0, GAME_KEY_SELECT, 1));
    CHECK(g_arena_menu.page == CT_ARENA_OVERVIEW);
    (void)arena_menu_input(system, 0, GAME_KEY_SELECT, 1);
    CHECK(!arena_menu_input(system, 0, GAME_KEY_B, 1) && g_arena_menu.page == CT_ARENA_OVERVIEW);
    CHECK(!arena_menu_input(system, 0, GAME_KEY_UP, 1) && g_arena_menu.cursor == 1);
    CHECK(arena_menu_input(system, 0, GAME_KEY_B, 1));
    system = send_away();
    arena_menu_begin(system);
    CHECK(!arena_menu_input(system, 0, GAME_KEY_SELECT, 1));
    CHECK(g_arena_menu.page == CT_ARENA_OVERVIEW);
    return 0;
}

static int test_training_trip(void)
{
    enum { TRIP_CHANGES = 0x2EA5 };

    CtArenaForecast forecast;
    arena_forecast(new_stable(), SLOPS, 1, &forecast);
    uint8_t *system = send_away();
    CHECK(arena_away(system) && arena_training_seconds(system) == 180);
    g_arena_menu.page = CT_ARENA_OVERVIEW;
    CHECK(!arena_menu_has_choice(system, 0));
    uint8_t cursor = g_arena_menu.cursor;
    CHECK(!arena_menu_input(system, 0, GAME_KEY_DOWN, 1) && g_arena_menu.cursor == cursor);
    arena_battle_won(system);
    CHECK(arena_training_seconds(system) == 120);
    arena_clock(system, TRIP_FRAMES - BATTLE_FRAMES - 1);
    CHECK(arena_training_seconds(system) == 1 && arena_outcome(system) == CT_ARENA_OUTCOME_NONE);
    arena_clock(system, 1);
    CHECK(arena_away(system) && !arena_training_seconds(system));
    arena_refresh(system);
    CHECK(!arena_away(system) && arena_outcome(system) != CT_ARENA_OUTCOME_NONE);
    for (unsigned stat = 0; stat < CT_ARENA_STATS; ++stat) {
        CHECK(arena_trained(system, stat) >= forecast.low[stat] &&
              arena_trained(system, stat) <= forecast.high[stat]);
    }
    CHECK(!arena_trained_badly(system));
    memset(system + TRIP_CHANGES, 0xFF, CT_ARENA_STATS / 2 + 1);
    CHECK(arena_trained_badly(system));
    arena_menu_begin(system);
    CHECK(g_arena_menu.page == CT_ARENA_RETURNED);
    CHECK(!arena_menu_input(system, 0, GAME_KEY_B, 1) && g_arena_menu.page == CT_ARENA_OVERVIEW);
    CHECK(arena_outcome(system) == CT_ARENA_OUTCOME_NONE);
    arena_battle_won(system);
    CHECK(!arena_away(system) && !arena_training_seconds(system));
    return 0;
}

/* A trip that ends while its page is open leaves the page to the caller and brings no walk
   home: the service flags show a monster that is there. */
static int test_trip_ends_during_visit(void)
{
    enum { AWAY_OR_READY = 0xC0 };

    uint8_t *system = send_away();
    const uint8_t *stable = system + CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_STABLE;

    arena_menu_begin(system);
    CHECK(!arena_trip_over(system));
    arena_clock(system, TRIP_FRAMES);
    CHECK(arena_trip_over(system));
    CHECK(!arena_menu_input(system, 0, 0, 1) && g_arena_menu.page == CT_ARENA_OVERVIEW);
    arena_settle_trip(system);
    CHECK(!arena_trip_over(system) && !arena_away(system) && !(*stable & AWAY_OR_READY));
    arena_menu_begin(system);
    CHECK(g_arena_menu.page == CT_ARENA_RETURNED);
    return 0;
}

static int test_older_stables(void)
{
    /* A trip begun with the DS time ends within the shorter one. */
    uint8_t *system = send_away();
    system[TRAINING_CLOCK_BYTE] = (uint8_t)DS_TRIP_FRAMES;
    system[TRAINING_CLOCK_BYTE + 1] = DS_TRIP_FRAMES >> 8;
    CHECK(arena_training_seconds(system) == 180);
    arena_clock(system, TRIP_FRAMES);
    CHECK(arena_away(system) && !arena_training_seconds(system));
    /* Files written before the tiers and outcomes hold zero in their bytes. */
    CHECK(system[STABLE_VERSION_BYTE] == STABLE_VERSION && !system[TIERS_WON_BYTE] &&
          !system[OUTCOME_BYTE]);
    system[CT_ARENA_SPECIES] = 5;
    system[CT_ARENA_STABLE_FLAGS] = 0;
    arena_refresh(system);
    CHECK(system[CT_ARENA_SPECIES] == 5 && !arena_tiers_won(system));
    /* A stable with a monster has had the welcome; the Pit's needs a match. */
    CHECK(system[CT_ARENA_STABLE_FLAGS] == CT_ARENA_WELCOMED);
    CHECK((system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_STABLE] & CT_ARENA_TUTORIAL_FLAGS) ==
          CT_ARENA_WELCOMED);
    system[CT_ARENA_SPECIES] = 0;
    system[CT_ARENA_STABLE_FLAGS] = 0;
    arena_refresh(system);
    CHECK(!system[CT_ARENA_STABLE_FLAGS]);
    return 0;
}

/* A Smidge of this class that has earned the next one and trained this often. */
static uint8_t *grown_stable(unsigned rank, unsigned trips)
{
    enum { ENOUGH_WINS = 30 };

    uint8_t *system = new_stable();
    system[CLASS_BYTE] = (uint8_t)rank;
    system[WINS_BYTE] = ENOUGH_WINS;
    system[TRIPS_BYTE] = (uint8_t)trips;
    system[CT_ARENA_SUPPLIES + FIRST_ELEMENT] = 1;
    return system;
}

/* Whether a result came back about as often as a chance in percent. */
static int as_often_as(int count, int chance)
{
    enum { TOLERANCE = 5 };

    return count > (chance - TOLERANCE) * TRIPS_PER_PERCENT &&
           count < (chance + TOLERANCE) * TRIPS_PER_PERCENT;
}

/* The chances shown before a trip are how often each result comes back. */
static int check_forecast(unsigned rank, unsigned trips)
{
    enum { TRIPS = 100 * TRIPS_PER_PERCENT };
    enum { SPREAD = 0x9E3779B1 };

    CtArenaForecast forecast;
    int results[CT_ARENA_OUTCOME_TECH + 1] = {0};
    arena_forecast(grown_stable(rank, trips), FIRST_ELEMENT, 1, &forecast);
    CHECK(forecast.class_chance && forecast.tech_chance);
    for (unsigned trip = 1; trip <= TRIPS; ++trip) {
        uint8_t *system = grown_stable(rank, trips);
        g_arena_menu.page = CT_ARENA_CONFIRM;
        g_arena_menu.item = FIRST_ELEMENT;
        g_arena_menu.era = 1;
        CHECK(arena_menu_input(system, 0, GAME_KEY_A, trip * SPREAD));
        arena_clock(system, TRIP_FRAMES);
        arena_refresh(system);
        ++results[arena_outcome(system)];
    }
    CHECK(as_often_as(results[CT_ARENA_OUTCOME_CLASS], forecast.class_chance));
    CHECK(as_often_as(results[CT_ARENA_OUTCOME_TECH], forecast.tech_chance));
    return 0;
}

static int test_forecast_chances(void)
{
    /* A Veteran with fifteen trips can be promoted or reborn. */
    return check_forecast(0, 0) || check_forecast(2, 0) || check_forecast(2, 15);
}

static int test_class_progress(void)
{
    CtArenaForecast forecast;
    uint8_t *system = new_stable();
    CHECK(arena_bouts_to_class(system) == 5);
    arena_forecast(system, SLOPS, 1, &forecast);
    CHECK(!forecast.class_chance && !forecast.tech_chance);
    system[WINS_BYTE] = 5;
    CHECK(!arena_bouts_to_class(system));
    arena_forecast(system, 1, 1, &forecast);
    CHECK(forecast.class_chance == 30 && forecast.tech_chance == 25);
    system[CLASS_BYTE] = 3;
    CHECK(!arena_bouts_to_class(system));
    return 0;
}

static int test_rival_stories(void)
{
    /* No line names an age before the story reaches it. */
    for (unsigned species = 1; species < CT_ARENA_FIRST_CHALLENGER; ++species) {
        const char *start = arena_rival_story(species, 0), *end = arena_rival_story(species, 213);
        CHECK(ct_arena_species[species].home_era == 1 ||
              !strcmp(start, "It comes from an age you have not seen."));
        CHECK(strcmp(end, "It comes from an age you have not seen."));
    }
    return 0;
}

/* A tech that ails its target marks it, names the ailment, and wears off with the target's actions.
 */
static int test_ailment(unsigned species, unsigned element)
{
    enum { TURNS = 3, STURDY = 60000, ALL_ELEMENTS = 15 };

    unsigned ailment = ct_arena_tech_ailment[ct_arena_species[species].techs[element]];
    uint8_t *system = begin_match();
    CtArenaFighter *actor = &g_arena_match.fighters[HOME], *target = &g_arena_match.fighters[RIVAL];
    actor->species = (uint8_t)species;
    actor->elements = ALL_ELEMENTS;
    actor->command = (uint8_t)(FIRST_ELEMENT + element);
    /* A good cheer always gets the readied item used. */
    actor->cheer = CT_ARENA_CHEER_GOOD;
    actor->charge = actor->charge_limit;
    target->stats[CT_ARENA_DODGE] = 0;
    target->hp = STURDY;
    (void)arena_match_tick(system, 0);
    CHECK(g_arena_match.inflicted == ailment);
    for (unsigned kind = 0; kind < CT_ARENA_AILMENTS; ++kind) {
        CHECK(target->ailment[kind] == (kind + 1 == ailment ? TURNS : 0));
    }
    if (!ailment) {
        return 0;
    }
    while (g_arena_match.phase == CT_ARENA_MATCH_ACTION) {
        (void)arena_match_tick(system, 0);
    }
    actor->charge = 0;
    target->charge_limit = 1;
    target->charge = 1;
    (void)arena_match_tick(system, 0);
    CHECK(target->ailment[ailment - 1] == TURNS - 1 && !g_arena_match.inflicted);
    return 0;
}

static int test_ailments(void)
{
    enum { ELEMENTS = 4, ALL_AILMENTS = 7 };

    unsigned seen = 0;
    for (unsigned species = 1; species < CT_ARENA_FIRST_CHALLENGER; ++species) {
        for (unsigned element = 0; element < ELEMENTS; ++element) {
            unsigned ailment = ct_arena_tech_ailment[ct_arena_species[species].techs[element]];
            CHECK(!test_ailment(species, element));
            seen |= ailment ? 1u << (ailment - 1) : 0;
        }
    }
    CHECK(seen == ALL_AILMENTS);
    return 0;
}

/* The record the stable shows, and a line for everything that can be marked. */
static int test_stable_texts(void)
{
    enum { MATCHES = 999, LOW_BYTE = 255 };

    uint8_t *system = new_stable();
    CHECK(!arena_wins(system) && !arena_losses(system));
    system[WINS_BYTE] = MATCHES & LOW_BYTE;
    system[WINS_BYTE + 1] = MATCHES >> 8;
    system[WINS_BYTE + 2] = 7;
    CHECK(arena_wins(system) == MATCHES && arena_losses(system) == 7);
    CHECK(!strcmp(ct_arena_training_item_lines[SLOPS], "Boosts Max HP."));
    /* The supply list keeps its marker in view, round both ends. */
    memset(system + CT_ARENA_SUPPLIES, 1, CT_ARENA_SUPPLY_COUNT);
    arena_menu_begin(system);
    CHECK(!arena_menu_input(system, 0, GAME_KEY_A, 1) && g_arena_menu.page == CT_ARENA_ITEM);
    CHECK(!arena_menu_input(system, 0, GAME_KEY_UP, 1) && g_arena_menu.scroll == 2);
    CHECK(!arena_menu_input(system, 0, GAME_KEY_DOWN, 1) && !g_arena_menu.scroll);
    for (unsigned press = 0; press < CT_ARENA_SUPPLY_ROWS; ++press) {
        CHECK(!arena_menu_input(system, 0, GAME_KEY_DOWN, 1));
    }
    CHECK(g_arena_menu.cursor == CT_ARENA_SUPPLY_ROWS && g_arena_menu.scroll == 1);
    CHECK(!strcmp(ct_arena_training_era_lines[CT_ARENA_ERAS - 1], "Training for Speed."));
    return 0;
}

int arena_tests(void);

int arena_tests(void)
{
    return test_cheer_window() || test_mark_places() || test_cheer_needs_the_gauge() ||
           test_no_cheer_on_a_stopped_gauge() ||
           test_cheer_strength() || test_cheer_makes_it_obey() || test_mashing_changes_nothing() ||
           test_link_commands() || test_scouting_keeps_the_rival() || test_result_messages() ||
           test_tier_prizes() || test_stable_record() || test_training_trip() ||
           test_trip_ends_during_visit() ||
           test_forecast_chances() || test_older_stables() || test_class_progress() ||
           test_rival_stories() || test_ailments() || test_stable_texts();
}
