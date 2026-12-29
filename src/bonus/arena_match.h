#ifndef CTA_ARENA_MATCH_H
#define CTA_ARENA_MATCH_H

#include "arena.h"

enum CtArenaMatchPhase {
    CT_ARENA_MATCH_READY,
    CT_ARENA_MATCH_CHARGING,
    CT_ARENA_MATCH_ACTION,
    CT_ARENA_MATCH_RESULT,
};

enum { CT_ARENA_NO_ITEM = CT_ARENA_SUPPLY_COUNT };

/* The drawn charge gauge and the marked part of it in which a cheer works. The
   mark stands at one of CT_ARENA_MARK_PLACES places each turn, always between
   23 and 89 hundredths of the gauge. The end left after it outlasts the delay
   of a link step. */
enum {
    CT_ARENA_GAUGE_WIDTH = 104,
    CT_ARENA_MARK_FIRST = 24,
    CT_ARENA_MARK_PLACES = 64,
    CT_ARENA_CHEER_WIDTH = 5,
    /* How far outside the mark a missed press still counts as close. */
    CT_ARENA_CLOSE_WIDTH = 4,
    CT_ARENA_CHEERS = 3,
};

/* The cheer given in a fighter's current turn. */
enum CtArenaCheer {
    CT_ARENA_CHEER_NONE,
    CT_ARENA_CHEER_GOOD,
    CT_ARENA_CHEER_EARLY,
    CT_ARENA_CHEER_LATE
};

/* A link step's command byte: the item in the low half, the cheer above it. */
enum { CT_ARENA_COMMAND_CHEER_SHIFT = 4, CT_ARENA_COMMAND_ITEM_MASK = 15 };

enum CtArenaMatchAction {
    CT_ARENA_NORMAL_HIT = 0,
    CT_ARENA_CRITICAL_HIT,
    CT_ARENA_ELEMENT_ACTION,
    CT_ARENA_ITEM_ACTION = 6,
    CT_ARENA_ACTION_FRAMES = 56,
};

typedef struct CtArenaFighter {
    uint16_t stats[CT_ARENA_STATS];
    uint16_t hp, charge, charge_limit;
    uint8_t species, elements, command, boost, ailment[CT_ARENA_AILMENTS];
    uint8_t cheers : 2, cheer : 2;
    uint8_t mark; /* its place this turn, below CT_ARENA_MARK_PLACES */
} CtArenaFighter;

typedef struct CtArenaMatch {
    uint64_t random;
    CtArenaFighter fighters[2];
    unsigned revision;
    uint32_t stable_seed;
    uint16_t amount;
    uint8_t phase, tier, cursor, actor, action, pause, ai, reconsider, wireless;
    const CtArenaReward *reward;
    uint8_t items_open, action_item, critical, prize_due;
    uint8_t close_cheer; /* the last missed press fell just outside the mark; shown only */
    uint8_t inflicted;   /* 1 + the ailment the last action caused, or 0; shown only */
} CtArenaMatch;

extern CtArenaMatch g_arena_match;

/* Prepare the two contestants before starting the DS charge loop. */
int arena_match_begin(uint8_t *system, uint32_t seed);

/* The messages after a match, in order, and how long each of the first two stands. */
enum CtArenaResultMessage { CT_ARENA_SHOW_OUTCOME, CT_ARENA_SHOW_PRIZE, CT_ARENA_SHOW_LEAVE };

enum { CT_ARENA_RESULT_FRAMES = 90 };

/* Start the messages with the outcome; without a prize the second is left out. */
void arena_match_announce(int prize);
/* Report which message of a finished match is due. */
enum CtArenaResultMessage arena_match_result_message(void);
/* Pass to the next message, by itself or on a press. Return true when a press leaves. */
int arena_match_result_input(uint16_t pressed);
/* Process one refresh of solo input and simulation. Return true to leave. */
int arena_match_tick(uint8_t *system, uint16_t pressed);
/* Handle the local item window and return the confirmed supply or CT_ARENA_NO_ITEM. */
unsigned arena_match_item_input(uint16_t pressed, unsigned side);
/* The cheer a press of A gives now, or CT_ARENA_CHEER_NONE when it gives none.
   Notes in close_cheer whether a miss was close. */
enum CtArenaCheer arena_match_cheer_input(uint16_t pressed, unsigned side);
/* Report whether a side can still cheer in its current turn. */
int arena_match_can_cheer(unsigned side);
/* Report the filled pixels of a charge gauge CT_ARENA_GAUGE_WIDTH wide. */
unsigned arena_match_gauge_fill(const CtArenaFighter *fighter);
/* Report the gauge pixel before the marked part of a fighter's current turn. */
unsigned arena_match_mark_start(const CtArenaFighter *fighter);
/* Report whether a link command byte is one this version sends. */
int arena_match_command_valid(unsigned command);
/* Close the local item window. */
void arena_match_close_items(void);
/* Copy the home contender into a match advertisement. */
void arena_match_home(CtArenaFighter *fighter, const uint8_t *system);
/* Initialize the shared fight with the host in slot zero. */
void arena_match_wireless_begin(const CtArenaFighter fighters[2], uint64_t seed);
/* Apply the commands both consoles know, then play match updates one by one. */
void arena_match_wireless_commands(const uint8_t commands[2]);
void arena_match_wireless_update(void);

#endif
