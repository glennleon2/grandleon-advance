/* The effect programs' ops that place BG3: the anchors and random steps of a slot, and
   the per-line scroll table of HDMA mode 0A, whose rows follow the ROM's handlers at the
   addresses given. The table shares its memory with the windows, as $C161 does. */
#include "battle_layer_motion.h"
#include "battle_data.h"
#include "battle_script.h"
#include "platform.h"
#include <string.h>

enum { BYTE = 255, SIGN = 0x80, QUARTER_TURN = 0x40, SINE_TABLE = 0xF48E };

/* The rows of the scroll table the ROM fills: one before the first line, then 211. */
enum { SCROLL_LINES = 212, LINES_PER_STEP = 2 };

typedef int16_t ScrollRow[2] __attribute__((may_alias));

static uint8_t operand(unsigned at)
{
    return ct_battle_bank_d1[at & 0xFFFF];
}

static uint8_t noise(const CtBattleProgram *program, unsigned seed)
{
    return ct_battle_rng[(seed + program->clock) & BYTE];
}

/* CD/3C00: the sine times an unsigned amplitude, its high byte with the sine's sign. */
static int sine(unsigned angle, unsigned amplitude)
{
    int value = (int)(ct_battle_bank_ce[SINE_TABLE + (angle & BYTE)] * (amplitude & BYTE) >> 8);
    return angle & SIGN ? -value : value;
}

static ScrollRow *scroll_rows(CtBattleProgram *program, unsigned page)
{
    return (ScrollRow *)(void *)program->win[page & 1];
}

void battle_layer_carry_lines(CtBattleProgram *program)
{
    if (program->raster_mode == CT_PROGRAM_LINE_SCROLL) {
        memcpy(program->win[program->clock & 1], program->win[(program->clock + 1) & 1],
               sizeof(program->win[0]));
    }
}

const int16_t (*battle_layer_lines(const CtBattleProgram *program))[2]
{
    return (const int16_t (*)[2])(const void *)program->win[program->clock & 1];
}

/* CD/1CD5: an orbit about (x, y): three angles turn at their own rates, and two of them
   add up along x. */
static void orbit(CtProgramSlot *slot, unsigned x, unsigned y, const uint8_t radius[4])
{
    enum { ANGLE = CT_PROGRAM_WORK_ORBIT };

    uint8_t *angle = slot->work + ANGLE;
    angle[2] = (uint8_t)(angle[2] + 6);
    angle[1] = (uint8_t)(angle[1] + 5);
    angle[0] = (uint8_t)(angle[0] + 2);
    int across =
        sine(angle[0] + QUARTER_TURN, radius[0]) + sine(angle[2] + QUARTER_TURN, radius[2]);
    int down = sine(angle[0], radius[1]) + sine(angle[1], radius[3]);
    slot->anchor_x = (int16_t)-(int)((x + (unsigned)across) & BYTE);
    slot->anchor_y = (int16_t)-(int)((y + (unsigned)down) & BYTE);
}

/* CD/1C5B: the two fixed orbits, $20 pixels across or $08. */
static const uint8_t orbit_radius[2][4] = {{0x20, 0x20, 0x4B, 0x20}, {0x08, 0x08, 0x10, 0x08}};

/* CD/1C7B: the arena's middle, circled at a radius that grows every fourth frame, or at
   the first fixed one. Every other frame the layer mirrors to the opposite side. */
static void orbit_arena(CtBattleProgram *program, CtProgramSlot *slot, unsigned growing)
{
    enum { MIDDLE_X = 0x80, MIDDLE_Y = 0x87, GROWTH_FRAMES = 3 };

    if (!(program->clock & GROWTH_FRAMES)) {
        ++program->orbit_radius;
    }
    uint8_t reach = program->orbit_radius;
    const uint8_t radius[4] = {reach, reach, (uint8_t)(reach * 2), reach};
    orbit(slot, MIDDLE_X, MIDDLE_Y, growing ? radius : orbit_radius[0]);
    if (program->clock & 1) {
        slot->anchor_x = (int16_t)-slot->anchor_x;
        slot->anchor_y = (int16_t)-slot->anchor_y;
    }
}

/* CD/19E5: bit 7 draws three steps for each axis; otherwise the layer moves by a drawn
   step, or back by it. */
static void jitter(CtBattleProgram *program, CtProgramSlot *slot, unsigned command)
{
    enum { DRAW = 0x80, BACK = 0x40, STEP = 3, STEPS = 6, X_STEPS = 3, STEP_MASK = 0x1F };

    if (command & DRAW) {
        unsigned seed = command;
        for (unsigned i = 0; i < STEPS; ++i) {
            seed = noise(program, seed) & STEP_MASK;
            slot->work[i] = (uint8_t)seed;
        }
        return;
    }
    int y = slot->work[command & STEP];
    int x = slot->work[(command & STEP) + X_STEPS];
    slot->ofs_y = (int16_t)(command & BACK ? slot->ofs_y + y : slot->ofs_y - y);
    slot->ofs_x = (int16_t)(command & BACK ? slot->ofs_x + x : slot->ofs_x - x);
}

/* D1/F47C: a random place at or right of and below the operands' point. */
static void scatter(const CtBattleProgram *program, CtProgramSlot *slot, unsigned at)
{
    unsigned range = operand(at + 2);
    unsigned x = (noise(program, range) & range) + operand(at);
    unsigned y = (noise(program, x + (x >> 8)) & range) + operand(at + 1);
    slot->anchor_x = (int16_t)-(int)(x & BYTE);
    slot->anchor_y = (int16_t)-(int)(y & BYTE);
}

/* One pair of the table's rows: the ROM writes each step to two lines, the first to the
   line before the picture and line 0. */
static void scroll_row_pair(ScrollRow *rows, unsigned step, int x, int y)
{
    unsigned line = step * LINES_PER_STEP;
    if (line) {
        rows[line - 1][0] = (int16_t)x;
        rows[line - 1][1] = (int16_t)y;
    }
    rows[line][0] = (int16_t)x;
    rows[line][1] = (int16_t)y;
}

/* CD/1FC8: a tail lashing down the screen, wide across and slow up and down. */
static void scroll_tail(CtBattleProgram *program)
{
    enum { ACROSS = 0x32, DOWN = 0x0F, LOWERED = 0x20, TURN = 4 };

    ScrollRow *rows = scroll_rows(program, program->clock);
    int top = program->slot[0].anchor_y + program->slot[0].ofs_y;
    for (unsigned step = 0; step < SCROLL_LINES / LINES_PER_STEP; ++step) {
        int x = (int8_t)sine(program->clock * TURN + step, ACROSS);
        int y = (int8_t)(sine(program->clock + step, DOWN) + LOWERED);
        scroll_row_pair(rows, step, x, top + y);
    }
}

/* The ripple of D1/EEC4, D1/EFD0 and D1/EFE3: each row pair follows a sine across and one
   down, their reach shrinking as $CD3A grows. */
typedef struct Ripple {
    uint8_t across_angle, down_angle, across, down;
    uint8_t broken; /* rows move by their break instead of the slot's place */
} Ripple;

/* D1/EF6A adds $E500's step for the row: 16 pixels left for each frame since it broke. */
static int broken_row_offset(const CtBattleProgram *program, unsigned line)
{
    enum { BREAK_STEP = 16 };

    unsigned frames = program->line_break[line];
    return frames ? -(int)(frames - 1) * BREAK_STEP : 0;
}

static void scroll_ripple(CtBattleProgram *program, const Ripple *ripple)
{
    const CtProgramSlot *slot = program->slot;
    ScrollRow *rows = scroll_rows(program, program->clock);
    int left = slot->anchor_x + slot->ofs_x;
    int top = slot->anchor_y + slot->ofs_y;
    for (unsigned step = 0; step < SCROLL_LINES / LINES_PER_STEP; ++step) {
        int x = (int8_t)sine(ripple->across_angle + step, ripple->across);
        int y = (int8_t)sine(ripple->down_angle + step, ripple->down);
        x += ripple->broken ? broken_row_offset(program, step * LINES_PER_STEP) : left;
        scroll_row_pair(rows, step, x, top + y);
    }
}

static void ripple_command(CtBattleProgram *program, unsigned op, unsigned change)
{
    enum { REACH = 0x60, SETTLE_START = 0xA8 };

    program->sweep[0] = (uint8_t)(program->sweep[0] + change);
    uint8_t reach = (uint8_t)(REACH - program->sweep[0]);
    Ripple ripple = {.across = reach, .down = reach};
    if (op == CT_PROGRAM_OP_RIPPLE_SETTLE) {
        ripple.across_angle = (uint8_t)((program->sweep[1]++ + SETTLE_START) * 2);
    } else {
        ripple.across_angle = (uint8_t)(program->clock * 2);
    }
    ripple.down_angle = (uint8_t)(ripple.across_angle * 2);
    if (op == CT_PROGRAM_OP_RIPPLE_BROKEN) {
        ripple.down = reach / 2;
        ripple.broken = 1;
    }
    scroll_ripple(program, &ripple);
}

/* D1/EEA5: the rows above a falling edge all show the picture's row at that edge. */
static void scroll_stretch(CtBattleProgram *program)
{
    enum { EDGE = 0xC0 };

    ScrollRow *rows = scroll_rows(program, program->clock);
    unsigned edge = (uint8_t)(EDGE - program->sweep[0]++);
    for (unsigned line = 0; line < edge && line < SCROLL_LINES; ++line) {
        rows[line][1] = (int16_t)(edge - 1 - line);
    }
}

/* CD/2AC6: three more random rows break off, and every broken row slides on. */
static void break_rows(CtBattleProgram *program)
{
    /* The layer repeats every 512 pixels, 32 steps, so the count may wrap by that. */
    enum { NEW_BREAKS = 3, WRAP = 32 };

    for (unsigned i = 0; i < NEW_BREAKS; ++i) {
        unsigned line = ct_battle_rng[program->sweep[1]++];
        if (line < SCROLL_LINES && !program->line_break[line]) {
            program->line_break[line] = 1;
        }
    }
    for (unsigned line = 0; line < SCROLL_LINES; ++line) {
        if (program->line_break[line]) {
            program->line_break[line] = (uint8_t)(program->line_break[line] % WRAP + 1);
        }
    }
}

int battle_layer_table_command(CtBattleProgram *program, unsigned command)
{
    enum {
        FLATTEN = 0x04,
        REWIND = 0x14,
        MEND = 0x15,
        BREAK = 0x16,
        REWIND_SWEEP = 0x60,
        REWIND_CLOCK = 0x40
    };

    switch (command) {
    case FLATTEN: /* CD/2CDC */
        memset(program->win[program->clock & 1], 0, sizeof(program->win[0]));
        program->wave_phase = 0;
        return 1;
    case REWIND: /* CD/2B05 */
        program->sweep[0] = REWIND_SWEEP;
        program->sweep[1] = 0;
        program->clock = (uint8_t)(REWIND_CLOCK | (program->clock & 1));
        return 1;
    case MEND: /* CD/2AEF */
        memset(program->line_break, 0, sizeof(program->line_break));
        return 1;
    case BREAK:
        break_rows(program);
        return 1;
    default:
        return 0;
    }
}

int battle_layer_op(CtBattleProgram *program, CtProgramSlot *slot, unsigned op, unsigned at,
                    const uint8_t *points)
{
    enum { ORBIT_KINDS = 2 };

    unsigned first = operand(at + 1);
    switch (op) {
    case CT_PROGRAM_OP_TAIL:
        scroll_tail(program);
        return 1;
    case CT_PROGRAM_OP_ORBIT_ARENA:
        orbit_arena(program, slot, first);
        return 1;
    case CT_PROGRAM_OP_ORBIT_POINT: /* CD/1C63 */
        orbit(slot, points[0], points[1], orbit_radius[first % ORBIT_KINDS]);
        return 1;
    case CT_PROGRAM_OP_JITTER:
        jitter(program, slot, first);
        return 1;
    case CT_PROGRAM_OP_SCATTER:
        scatter(program, slot, at + 1);
        return 1;
    case CT_PROGRAM_OP_RIPPLE:
    case CT_PROGRAM_OP_RIPPLE_BROKEN:
    case CT_PROGRAM_OP_RIPPLE_SETTLE:
        ripple_command(program, op, first);
        return 1;
    case CT_PROGRAM_OP_STRETCH:
        scroll_stretch(program);
        return 1;
    default:
        return 0;
    }
}
