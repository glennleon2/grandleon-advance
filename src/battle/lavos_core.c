#include "lavos_core.h"

#include <string.h>

#include "lavos_stage_assets.h"

enum {
    BASE_PAGE = 0x2000,
    LIVE_PAGE = 0x2200,
    PAGE_MARKS = 0x3A00,
    PAGE_COLOURS = 256,
    ROW_COLOURS = 16,
    SHADES = CT_LAVOS_VORTEX_SHADES,
    WHITE = 0x7FFF,
    ERA_ROW = 2,
    VORTEX_ROW = 5,
    VORTEX_ROWS = 3,
    RECORDS = 0x0520,
    RECORD_BYTES = 12,
    TOP_LEVEL = 8,
    BLEND_STEPS = 32
};

/* A record's bytes: its mode, first colour, the colours past it, tick and period. */
enum { RECORD_MODE, RECORD_FIRST, RECORD_LAST, RECORD_TICK = 4, RECORD_PERIOD, TURN_UP = 0x30 };

/* The palette pages hold CGRAM's little-endian words, aligned as EventVm.system is. */
typedef uint16_t Colour __attribute__((may_alias));

static Colour *page_colours(uint8_t *system, unsigned page, unsigned first)
{
    return (Colour *)(void *)(system + page + first * 2);
}

static void colours_mark(uint8_t *system, unsigned first, unsigned count)
{
    for (unsigned at = first; at < first + count; ++at) {
        system[PAGE_MARKS + at / 8] |= (uint8_t)(1u << (at & 7));
    }
}

/* D1/EA21, EA2F, EA3D: where each of the vortex's three rows starts in its fourteen shades. */
static const uint8_t row_starts[VORTEX_ROWS] = {0, 4, 10};

/* The shade a cell of a vortex row shows once the room's record has turned it. */
static unsigned shade_at(const CtLavosCore *core, unsigned row, unsigned cell)
{
    return (SHADES * 2 - core->turn - row_starts[row] + cell) % SHADES;
}

void lavos_core_begin(CtLavosCore *core, const uint8_t *system)
{
    const uint8_t *row = system + BASE_PAGE + (VORTEX_ROW * ROW_COLOURS + 1) * 2;
    const uint16_t first = ct_lavos_vortex_colours[TOP_LEVEL][0];

    memset(core, 0, sizeof(*core));
    core->on = 1;
    core->level = TOP_LEVEL;
    /* D1/EA01. */
    for (unsigned cell = 0; cell < SHADES; ++cell) {
        if ((row[cell * 2] | row[cell * 2 + 1] << 8) == first) {
            core->turn = (uint8_t)cell;
            break;
        }
    }
}

/* One channel of a colour, a step nearer another's. */
static unsigned channel_nearer(unsigned from, unsigned to, unsigned mask)
{
    unsigned step = mask & (0u - mask);

    from &= mask;
    to &= mask;
    return from < to ? from + step : from > to ? from - step : from;
}

static uint16_t colour_nearer(uint16_t from, uint16_t to)
{
    enum { RED = 0x001F, GREEN = 0x03E0, BLUE = 0x7C00 };

    return (uint16_t)(channel_nearer(from, to, RED) | channel_nearer(from, to, GREEN) |
                      channel_nearer(from, to, BLUE));
}

static void vortex_blend(CtLavosCore *core, uint8_t *system)
{
    const uint16_t *shades = ct_lavos_vortex_colours[core->level];

    for (unsigned row = 0; row < VORTEX_ROWS; ++row) {
        unsigned first = (VORTEX_ROW + row) * ROW_COLOURS + 1;
        Colour *base = page_colours(system, BASE_PAGE, first);
        for (unsigned cell = 0; cell < SHADES; ++cell) {
            base[cell] = colour_nearer(base[cell], shades[shade_at(core, row, cell)]);
        }
        memcpy(page_colours(system, LIVE_PAGE, first), base, SHADES * sizeof(*base));
        colours_mark(system, first, SHADES);
    }
}

/* D1/EB4C: the level the core's HP asks for, one for each eighth of it. */
static unsigned level_wanted(const CtLavosCore *core, unsigned hp, unsigned max_hp)
{
    unsigned eighth = max_hp / TOP_LEVEL, bound = eighth, level = 1;

    if (core->defeated) {
        return 0;
    }
    while (level < TOP_LEVEL && hp >= bound) {
        bound += eighth;
        ++level;
    }
    return level;
}

/* D1/EA4B: a step of a blend, or the start of one. It moves a level at a time, and to the
   defeat's colours at once. */
static void vortex_colour_step(CtLavosCore *core, uint8_t *system, unsigned hp, unsigned max_hp)
{
    if (core->blend_left) {
        vortex_blend(core, system);
        --core->blend_left;
        return;
    }
    unsigned wanted = level_wanted(core, hp, max_hp);
    if (wanted == core->level) {
        return;
    }
    if (core->defeated) {
        core->level = (uint8_t)wanted;
    } else {
        core->level = (uint8_t)(wanted > core->level ? core->level + 1 : core->level - 1);
    }
    core->blend_left = BLEND_STEPS;
}

/* CD/0ADE: the room's first record has just turned the rows. */
static void vortex_turn(CtLavosCore *core, const uint8_t *system)
{
    if (!system[RECORDS + RECORD_TICK]) {
        core->turn = (uint8_t)(core->turn ? core->turn - 1 : SHADES - 1);
    }
}

/* Whole rows of both palette pages. */
static void rows_fill(uint8_t *system, unsigned row, unsigned rows, uint16_t colour)
{
    unsigned first = row * ROW_COLOURS, count = rows * ROW_COLOURS;
    Colour *base = page_colours(system, BASE_PAGE, first);
    Colour *live = page_colours(system, LIVE_PAGE, first);

    for (unsigned at = 0; at < count; ++at) {
        base[at] = live[at] = colour;
    }
    colours_mark(system, first, count);
}

/* D1/ECF3's colours. They show once the program fades them in: it holds them black. */
static void era_colours(uint8_t *system, unsigned era)
{
    enum { FIRST = ERA_ROW * ROW_COLOURS };

    memcpy(page_colours(system, BASE_PAGE, FIRST), ct_lavos_eras[era].colours,
           CT_LAVOS_ERA_COLOURS * 2);
    memcpy(page_colours(system, LIVE_PAGE, FIRST), ct_lavos_eras[era].colours,
           CT_LAVOS_ERA_COLOURS * 2);
    colours_mark(system, FIRST, CT_LAVOS_ERA_COLOURS);
}

/* Op 80 17 (D1/E984): the front layer shows a second vortex in the darkest green, whose
   three records turn it the other way, a shade a frame. */
static void second_vortex_begin(CtLavosCore *core, uint8_t *system)
{
    const uint16_t *shades = ct_lavos_vortex_colours[1];

    rows_fill(system, ERA_ROW, VORTEX_ROWS, 0);
    for (unsigned row = 0; row < VORTEX_ROWS; ++row) {
        unsigned first = (ERA_ROW + row) * ROW_COLOURS + 1;
        uint8_t *record = system + RECORDS + (VORTEX_ROWS + row) * RECORD_BYTES;
        for (unsigned cell = 0; cell < SHADES; ++cell) {
            page_colours(system, BASE_PAGE, first)[cell] =
                shades[(row_starts[row] + cell) % SHADES];
        }
        memcpy(page_colours(system, LIVE_PAGE, first), page_colours(system, BASE_PAGE, first),
               SHADES * 2);
        memset(record, 0, RECORD_BYTES);
        record[RECORD_MODE] = TURN_UP;
        record[RECORD_FIRST] = (uint8_t)first;
        record[RECORD_LAST] = SHADES - 1;
        record[RECORD_PERIOD] = 1;
    }
    core->era = 0;
    core->second_vortex = 1;
}

/* Op 80 18 (D1/E91A): the room's vortex takes the second one's colours and turn, and the
   front layer is free for the eras. */
static void second_vortex_end(CtLavosCore *core, uint8_t *system)
{
    enum { MOVED = (VORTEX_ROW - ERA_ROW) * ROW_COLOURS, COUNT = VORTEX_ROWS * ROW_COLOURS };

    Colour *base = page_colours(system, BASE_PAGE, ERA_ROW * ROW_COLOURS);

    memcpy(base + MOVED, base, COUNT * sizeof(*base));
    memcpy(base + PAGE_COLOURS + MOVED, base, COUNT * sizeof(*base));
    colours_mark(system, VORTEX_ROW * ROW_COLOURS, COUNT);
    rows_fill(system, ERA_ROW, VORTEX_ROWS, 0);
    for (unsigned row = 0; row < VORTEX_ROWS; ++row) {
        uint8_t *record = system + RECORDS + row * RECORD_BYTES;
        uint8_t *second = record + VORTEX_ROWS * RECORD_BYTES;
        memcpy(record, second, RECORD_BYTES);
        record[RECORD_FIRST] = (uint8_t)(record[RECORD_FIRST] + MOVED);
        second[RECORD_MODE] = 0;
    }
    core->second_vortex = 0;
}

/* What the frame's program asked of the room. */
static void program_commands(CtLavosCore *core, uint8_t *system, CtBattleProgram *program)
{
    unsigned commands = program->room_commands;

    program->room_commands = 0;
    if (commands & CT_PROGRAM_SECOND_VORTEX) {
        second_vortex_begin(core, system);
    }
    if (commands & CT_PROGRAM_VORTEX_JOINS) {
        second_vortex_end(core, system);
    }
    if (commands & CT_PROGRAM_LOAD_ERA) {
        core->era = 0;
        if (program->cd45 < CT_LAVOS_ERAS) {
            era_colours(system, program->cd45);
            core->era = (uint8_t)(program->cd45 + 1);
        }
    }
    if (commands & CT_PROGRAM_WHITEN_ROOM) {
        rows_fill(system, ERA_ROW, 2 * VORTEX_ROWS, WHITE);
        core->white = 1;
    }
}

void lavos_core_tick(CtLavosCore *core, uint8_t *system, CtBattleProgram *program, int effects,
                     unsigned hp, unsigned max_hp)
{
    enum { EVERY = 7, EVERY_DEFEATED = 3 };

    ++core->clock;
    if (!core->second_vortex) {
        ++core->wave_clock;
    }
    vortex_turn(core, system);
    if (!effects && !(core->clock & (core->defeated ? EVERY_DEFEATED : EVERY))) {
        vortex_colour_step(core, system, hp, max_hp);
    }
    program_commands(core, system, program);
}

int lavos_core_settled(const CtLavosCore *core)
{
    return core->defeated && !core->level && !core->blend_left;
}

int lavos_core_wave(const CtLavosCore *core, unsigned line)
{
    /* CE:E08E, whose words are the same across and down. */
    static const int8_t wave[CT_LAVOS_WAVE_LINES] = {0,  0,  1,  1,  2,  2,  2,  2,  2,  2,  2,
                                                     2,  2,  1,  1,  0,  0,  0,  -1, -1, -2, -2,
                                                     -2, -2, -2, -2, -2, -2, -2, -1, -1, 0};

    enum { FRAMES_A_LINE = 4 };

    return core->second_vortex
               ? 0
               : wave[(core->wave_clock / FRAMES_A_LINE + line) % CT_LAVOS_WAVE_LINES];
}
