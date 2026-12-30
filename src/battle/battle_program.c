#pragma GCC optimize("O2")
/* The battle effect programs and colour records, native. Laws from
   BelthasarProject 9dcdf626 src/battle/battle.c and src/objslot.c (MIT,
   third_party/belthasar); the op lengths were checked against every program
   the cartridge's effects name (tools/battle_program_census.py), the ones the
   reference lacks read from their CD/16B5 handlers with REA. */
#include "battle_program.h"
#include "battle_layer_motion.h"
#include "palette_effect.h"
#include "battle_script.h"
#include "battle_data.h"
#include "platform.h"
#include <string.h>

/* Op + operands for 80-FF, as each handler leaves $40 plus the post-INY;
   0 = a handler no effect's program reaches (the slot stops). */
const uint8_t ct_battle_program_ops[CT_PROGRAM_OP_COUNT] = {
    2,
    2,
    2,
    2,
    1,
    2,
    1,
    2,
    2 | CT_PROGRAM_OP_WINDOW,
    5 | CT_PROGRAM_OP_WINDOW,
    5 | CT_PROGRAM_OP_WINDOW,
    2 | CT_PROGRAM_OP_WINDOW,
    0,
    0,
    8,
    4,
    2,
    3,
    1,
    4,
    2 | CT_PROGRAM_OP_WINDOW,
    2 | CT_PROGRAM_OP_WINDOW,
    2 | CT_PROGRAM_OP_WINDOW,
    4 | CT_PROGRAM_OP_WINDOW,
    2 | CT_PROGRAM_OP_WINDOW,
    2 | CT_PROGRAM_OP_WINDOW,
    2,
    2,
    3,
    2,
    0,
    0,
    2,
    2 | CT_PROGRAM_OP_WINDOW,
    5 | CT_PROGRAM_OP_WINDOW,
    8 | CT_PROGRAM_OP_WINDOW,
    8 | CT_PROGRAM_OP_WINDOW,
    2 | CT_PROGRAM_OP_WINDOW,
    2 | CT_PROGRAM_OP_WINDOW,
    5 | CT_PROGRAM_OP_WINDOW,
    10 | CT_PROGRAM_OP_WINDOW,
    3,
    2 | CT_PROGRAM_OP_POINTS,
    2 | CT_PROGRAM_OP_WINDOW | CT_PROGRAM_OP_POINTS,
    3 | CT_PROGRAM_OP_WINDOW | CT_PROGRAM_OP_POINTS,
    2,
    2 | CT_PROGRAM_OP_WINDOW,
    2 | CT_PROGRAM_OP_WINDOW,
    2,
    3 | CT_PROGRAM_OP_WINDOW,
    2 | CT_PROGRAM_OP_WINDOW,
    2,
    0,
    0,
    0,
    2,
    2 | CT_PROGRAM_OP_WINDOW,
    2,
    2 | CT_PROGRAM_OP_WINDOW,
    2 | CT_PROGRAM_OP_WINDOW,
    6 | CT_PROGRAM_OP_WINDOW,
    2 | CT_PROGRAM_OP_WINDOW,
    2 | CT_PROGRAM_OP_WINDOW,
    2,
    9,
    2,
    6 | CT_PROGRAM_OP_WINDOW,
    1,
    2,
    2 | CT_PROGRAM_OP_POINTS,
    8 | CT_PROGRAM_OP_WINDOW,
    0,
    2,
    1,
    3,
    3,
    0,
    2,
    2,
    0,
    2,
    2,
    2,
    2,
    2,
    3,
    3,
    2,
    3,
    3 | CT_PROGRAM_OP_WINDOW | CT_PROGRAM_OP_POINTS,
    3 | CT_PROGRAM_OP_WINDOW | CT_PROGRAM_OP_POINTS,
    0,
    2,
    2 | CT_PROGRAM_OP_WINDOW | CT_PROGRAM_OP_POINTS,
    2,
    4,
    2,
    1,
    2,
    2 | CT_PROGRAM_OP_WINDOW | CT_PROGRAM_OP_POINTS,
    2 | CT_PROGRAM_OP_POINTS,
    2,
    2,
    2,
    2 | CT_PROGRAM_OP_WINDOW,
    2 | CT_PROGRAM_OP_WINDOW,
    3,
    2,
    2,
    2,
    2 | CT_PROGRAM_OP_WINDOW | CT_PROGRAM_OP_POINTS,
    1,
    2,
    2,
    2,
    2,
    2 | CT_PROGRAM_OP_WINDOW | CT_PROGRAM_OP_POINTS,
    2,
    2,
    0,
    3,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
};

static unsigned d1w(unsigned at)
{
    return d1(at) | d1(at + 1) << 8;
}

unsigned battle_program_band(const CtBattleProgram *p, unsigned line)
{
    return (line + p->ramp_phase) % CT_PROGRAM_RAMP_BANDS;
}

uint32_t battle_program_band_tint(unsigned band)
{
    enum { RGB_CHANNEL_BITS = 5, BLUE_CHANNEL = 2 };

    unsigned channel = BLUE_CHANNEL - band / CT_PROGRAM_RAMP_BANDS_PER_CHANNEL;
    unsigned step = band % CT_PROGRAM_RAMP_BANDS_PER_CHANNEL;
    unsigned end = CT_PROGRAM_RAMP_BANDS_PER_CHANNEL - 1;
    if (step > end / 2) {
        step = end - step;
    }
    return (uint32_t)(2 * step) << (channel * RGB_CHANNEL_BITS);
}

/* CD/253B fills $0A00 with the sine CE:F48E[a] times the amplitude, the product's high
   byte, negated in the table's second half (a bit 7); a steps by 8 over 32 entries, or
   by 4 over 64. */
enum {
    WAVE_SINE_TABLE = 0xF48E,
    WAVE_SHORT_STEP = 8,
    WAVE_LONG_STEP = 4,
    WAVE_NEGATIVE_HALF = 0x80,
    WAVE_ANGLE_MASK = 255
};

static inline int wave_sample(unsigned angle, unsigned amplitude)
{
    int value = (int)((ct_battle_bank_ce[WAVE_SINE_TABLE + angle] * amplitude) >> 8);
    return angle & WAVE_NEGATIVE_HALF ? -value : value;
}

static unsigned wave_step(const CtBattleProgram *program)
{
    return program->wave_entries == CT_PROGRAM_WAVE_LONG ? WAVE_LONG_STEP : WAVE_SHORT_STEP;
}

/* Entry `entry` of op E7's split: the first half's lines go one way, the rest the other. */
static int split_sample(const CtBattleProgram *program, unsigned entry)
{
    return entry < CT_PROGRAM_WAVE_LONG / 2 ? program->wave_split : -program->wave_split;
}

int battle_program_wave(const CtBattleProgram *program, unsigned entry)
{
    if (program->wave_is_split) {
        return split_sample(program, entry);
    }
    unsigned angle = (program->wave_phase + wave_step(program) * entry) & WAVE_ANGLE_MASK;
    return wave_sample(angle, program->wave_amplitude);
}

void battle_program_fill_wave(const CtBattleProgram *program, int8_t *wave)
{
    const unsigned step = wave_step(program);
    const unsigned amplitude = program->wave_amplitude;
    unsigned angle = program->wave_phase;
    if (program->wave_is_split) {
        for (unsigned i = 0; i < program->wave_entries; ++i) {
            wave[i] = (int8_t)split_sample(program, i);
        }
        return;
    }
    /* Half a cycle on, the angle differs only in the bit that negates. */
    const unsigned half = program->wave_entries / 2;
    for (unsigned i = 0; i < half; ++i) {
        int value = wave_sample(angle, amplitude);
        wave[i] = (int8_t)value;
        wave[i + half] = (int8_t)-value;
        angle = (angle + step) & WAVE_ANGLE_MASK;
    }
}

/* Op 8F (CD/253B): b0 bits 5-7 name the waved layers and bits 0-4 mask the frame
   counter ($7C), the phase stepping only when the masked count is 0; b1 is the
   amplitude; b2 below $80 steps the phase of a 32-entry table, b2 & $7F that of a
   64-entry one. */
static void wave_command(CtBattleProgram *p, unsigned b0, unsigned b1, unsigned b2)
{
    enum { LONG_TABLE = 0x80, STEP_BITS = 0x7F, FRAME_MASK = 0x1F, LAYER_SHIFT = 5 };

    if (!(p->clock & b0 & FRAME_MASK)) {
        p->wave_phase = (uint8_t)(p->wave_phase + (b2 & STEP_BITS));
    }
    p->wave_amplitude = (uint8_t)b1;
    p->wave_layers = (uint8_t)(b0 >> LAYER_SHIFT);
    p->wave_entries = b2 & LONG_TABLE ? CT_PROGRAM_WAVE_LONG : CT_PROGRAM_WAVE_SHORT;
    p->wave_is_split = 0;
}

/* Op E7 (CD/187E): 00-7F widen the split, FF holds it and 80-FE close it. */
static void split_command(CtBattleProgram *p, unsigned step)
{
    enum { CLOSE = 0x80, HOLD = 0xFF };

    if (step < CLOSE) {
        p->wave_split = (int8_t)(p->wave_split + (int)step);
    } else if (step != HOLD) {
        p->wave_split = 0;
    }
    p->wave_is_split = 1;
    p->wave_layers = CT_PROGRAM_WAVE_BG3;
    p->wave_entries = CT_PROGRAM_WAVE_LONG;
}

/* Op 80 (CD/2A4A) runs sub-command b0 through CD/2A51. 00, 0E and 13 (CD/2D4A,
   CD/2D44, CD/2D39) build the 96 bands in $BB06/$BB86/$BC06, one line each: a CGADSUB,
   04 (BG3) or 14 (BG3 and sprites) for 13, and a COLDATA; 01 (CD/2D1F) rotates the table by one
   entry; 10 (CD/2B45) sets every band's intensity to zero. 09-0B are Frog Squash's objects and the
   bobbing it shares with other effects. */
enum {
    RAMP_START = 0x00,
    RAMP_ROTATE = 0x01,
    FROG_OBJECTS = 0x09,
    FROG_WOBBLE_ADD = 0x0A,
    FROG_WOBBLE_SUBTRACT = 0x0B,
    RAMP_RESUME = 0x0E,
    RAMP_CLEAR = 0x10,
    RAMP_WIDE = 0x13
};

enum { BANDS_ON_BG3 = 0x04, BANDS_ON_SPRITES_TOO = 0x14 };

static void frog_effect_command(CtBattleProgram *p, CtProgramSlot *slot, unsigned command)
{
    if (command == RAMP_START || command == RAMP_RESUME || command == RAMP_WIDE) {
        p->ramp_phase = 0;
        p->band_math = command == RAMP_WIDE ? BANDS_ON_SPRITES_TOO : BANDS_ON_BG3;
        return;
    }
    if (command == RAMP_CLEAR) {
        p->ramp_phase = CT_PROGRAM_RAMP_BANDS;
        return;
    }
    if (command == RAMP_ROTATE && p->ramp_phase < CT_PROGRAM_RAMP_BANDS) {
        ++p->ramp_phase;
        if (p->ramp_phase == CT_PROGRAM_RAMP_BANDS) {
            p->ramp_phase = 0;
        }
    } else if (command == FROG_OBJECTS) {
        p->frog_objects = 1;
    } else if (command == FROG_WOBBLE_ADD || command == FROG_WOBBLE_SUBTRACT) {
        /* CD/2BA8 and CD/2BD2 step the two layers through CE:F1D2. */
        int dy = (int8_t)ct_battle_bank_ce[0xF1D2 + slot->wobble++];
        slot->ofs_y += command == FROG_WOBBLE_ADD ? dy : -dy;
    }
}

/* A white fade of red or of blue alone writes one byte of each colour (FD:E64F). */
enum { WRITES_RED_BYTE = 1, WRITES_BLUE_BYTE = 4, WRITES_COLOUR = 7 };

static unsigned page_write_channels(const CtProgramFade *write)
{
    return palette_effect_curves_exact(write->kind) ? WRITES_COLOUR : write->kind & 7u;
}

/* The kind of a write that leaves base colours. */
enum { PAGE_BASE = 0xFF, FLASH_ROW = 0xC0 };

static int page_writes_meet(const CtProgramFade *one, const CtProgramFade *two)
{
    return one->dst < two->dst + two->count && two->dst < one->dst + one->count;
}

/* Whether the page already shows this very write, so doing it again changes nothing. */
static int page_write_stands(const CtBattleProgram *p, const CtProgramFade *write)
{
    for (unsigned at = p->page_writes; at--;) {
        const CtProgramFade *old = p->page + at;
        if (page_writes_meet(old, write)) {
            return old->dst == write->dst && old->count == write->count && old->k == write->k &&
                   old->kind == write->kind;
        }
    }
    return write->kind == PAGE_BASE && write->dst != FLASH_ROW;
}

/* Every write to the live page takes its colours from the base page, so it replaces
   whatever an earlier write left in the bytes it covers. Base colours over no older
   write change nothing, except on the flash row, which op 69 loads. */
static void page_write(CtBattleProgram *p, unsigned first, unsigned count, unsigned factor,
                       unsigned kind)
{
    CtProgramFade write = {(uint8_t)first, (uint8_t)count, (uint8_t)factor, (uint8_t)kind};
    unsigned channels = page_write_channels(&write), kept = 0;
    int covers = first == FLASH_ROW;
    if (page_write_stands(p, &write)) {
        return;
    }
    ++p->page_serial;
    for (unsigned i = 0; i < p->page_writes; i++) {
        const CtProgramFade *old = p->page + i;
        int inside = old->dst >= first && old->dst + old->count <= first + count;
        if (!inside || (page_write_channels(old) & ~channels)) {
            covers |= page_writes_meet(old, &write);
            p->page[kept++] = *old;
        }
    }
    if (kind == PAGE_BASE && !covers) {
        p->page_writes = (uint8_t)kept;
        return;
    }
    if (kept == CT_PROGRAM_PAGE_WRITES) {
        --kept;
        memmove(p->page, p->page + 1, kept * sizeof(p->page[0]));
    }
    p->page[kept++] = write;
    p->page_writes = (uint8_t)kept;
}

/* CGRAM 25-27 and 29-31. */
enum { FIRST_BG3 = 25, BG3_PALETTE = 4, BG3_COLOURS = 3 };

/* CD/1004: palette ids $CA95 / $CA96 -> three words of D1:6002[id*8] each. */
static void palette_reload(CtBattleProgram *p)
{
    unsigned k, w, changed = 0, page = p->page_serial;
    for (k = 0; k < 2; k++) {
        if (p->pal_id[k] == 0xFF) {
            continue;
        }
        for (w = 0; w < 3; w++) {
            uint16_t colour = (uint16_t)d1w(0x6002 + p->pal_id[k] * 8 + w * 2);
            changed |= p->bg3_colours[k * 3 + w] != colour;
            p->bg3_colours[k * 3 + w] = colour;
        }
        page_write(p, FIRST_BG3 + k * BG3_PALETTE, BG3_COLOURS, 0, PAGE_BASE);
    }
    if (changed || page != p->page_serial) {
        ++p->bg3_serial;
    }
}

void battle_program_load(CtBattleProgram *p, unsigned fx)
{
    unsigned k;
    memset(p->slot, 0, sizeof(p->slot));
    memset(p->regs, 0, sizeof(p->regs));
    p->done = 0;
    p->fx = (uint8_t)fx;
    p->timeout = 0;
    p->cd44 = 0;
    p->block = 0xFF;
    p->block_new = 0;
    p->bg3 = 0;
    p->upload_count = 0;
    p->ts = p->cgwsel = p->cgadsub = 0;
    p->layers = 0x13;
    p->quadrant = 0;
    p->display_mask = 0xff;
    p->room_commands = p->slot_signal = p->copied_to = 0;
    p->ramp_phase = CT_PROGRAM_RAMP_BANDS;
    p->band_table = 0;
    p->arena_kind = 0;
    p->object_add = p->object_turn = 0;
    p->band_math = 0;
    p->bg3_low = 0;
    p->raster_mode = 0;
    p->sweep[0] = p->sweep[1] = p->orbit_radius = 0;
    p->wave_split = 0;
    p->wave_is_split = 0;
    p->frog_objects = 0;
    p->fast_steps = 0;
    p->wave_layers = p->wave_amplitude = p->wave_phase = p->wave_entries = 0;
    {
        /* Both window pages open: each line's bytes FF 00 FF 00 (left > right
           for both windows), written a word at a time. */
        enum { WIN_LINE_OPEN = 0x00FF00FFu };

        uint32_t *line = (uint32_t *)(void *)p->win;
        platform_fill32(WIN_LINE_OPEN, line, sizeof(p->win) / sizeof(uint32_t));
    }
    p->w12sel = p->w34sel = p->wobjsel = p->wbglog = p->wobjlog = p->windows = 0;
    p->tmw = p->tsw = 0x17;
    p->fix[0] = p->fix[1] = p->fix[2] = 0;
    p->coldata = 0;
    memset(p->hp_angle, 0, 4);
    p->radial = p->model = 0;
    if (fx == 0xFF) {
        return;
    }
    /* D1:6240's fixed-colour use is classified with the effect assets. */
    p->band_table = (uint8_t)((ct_battle_fx_fixed_bands[p->fx / 8] >> (p->fx & 7)) & 1u);
    /* CD/0F42-1051. Effects 86 and 7B-7F load no graphics (CD/0E9D). */
    for (k = 0; k < 6; k++) {
        p->layout[k] = d1(0xA233 + fx * 6 + k);
    }
    p->pal_id[0] = d1(0x6240 + fx * 4 + 2);
    p->pal_id[1] = d1(0x6240 + fx * 4 + 3);
    p->bg3 = (uint8_t)!(fx == 0x86 || (fx >= 0x7B && fx <= 0x7F));
    if (p->bg3) {
        palette_reload(p);
    }
    /* CD/15DC arms the selected effect's program slots. */
    for (k = 0; k < CT_PROGRAM_SLOTS; k++) {
        unsigned id = d1(0x6240 + fx * 4 + k), ptr;
        CtProgramSlot *s = p->slot + k;
        if (id == 0xFF) {
            continue;
        }
        ptr = d1w(0x646C + id * 2); /* D15DC */
        s->divider = d1(ptr) & 15;
        s->left = 1;
        s->p = (uint16_t)(ptr + 1);
        s->on = 1;
    }
}

/* FD/E5A4 (mode 5) / FD/E82C (mode 4): the factor walks toward the limit.
   The live page keeps the last factor after the record stops, until a
   restore exit copies the base page back: r[9] = shown, r[10] = kind,
   r[11] = the factor the page was last written with. */
enum { RECORD_SHOWN = 9, RECORD_KIND = 10, RECORD_SHOWN_FACTOR = 11, RECORD_BYTES = 12 };

static void fade(CtBattleProgram *p, unsigned record, int white)
{
    uint8_t *r = p->record[record];
    if (palette_effect_step(r, white)) {
        r[RECORD_SHOWN_FACTOR] = r[7];
        page_write(p, r[1], r[2], r[7], r[RECORD_KIND]);
    } else {
        page_write(p, r[1], r[2], 0, PAGE_BASE);
    }
}

/* FD/E532 and FD/E4E8: the first colour moves past the r[2] that follow it, or the last
   one before them, in both pages. The programs turn BG3's three colours this way. */
/* The boss death turns the body's colours 1-12 the same way (D1:87EA). */
enum { BODY_ROW = 0xC0, BODY_TURNING = 12, FADE_BLACK = 0, FADE_WHITE = 1 };

static void rotate_colours(CtBattleProgram *p, const uint8_t *r, int down)
{
    if (r[1] == BODY_ROW + 1 && r[2] == BODY_TURNING - 1) {
        p->object_turn = (uint8_t)((p->object_turn + (down ? BODY_TURNING - 1 : 1)) % BODY_TURNING);
        return;
    }
    unsigned palette = (r[1] - FIRST_BG3) / BG3_PALETTE;
    if (r[2] != BG3_COLOURS - 1 || palette > 1 || r[1] != FIRST_BG3 + palette * BG3_PALETTE) {
        return;
    }
    uint16_t *colour = p->bg3_colours + palette * BG3_COLOURS;
    uint16_t first = colour[0], middle = colour[1], last = colour[2];
    colour[0] = down ? middle : last;
    colour[1] = down ? last : first;
    colour[2] = down ? first : middle;
    ++p->bg3_serial;
}

/* CD/0C69: op 80's staged records replace records 8 and 9. Arming writes no
   colour, so a page the old record faded stays as it was written until the
   new record's first step (Fire Whirl's dark field as its fade-back is armed). */
static void stage_records(CtBattleProgram *p)
{
    unsigned k;
    for (k = 0; k < 2; k++) {
        uint8_t *r = p->record[8 + k];
        const uint8_t *staged = p->staged + k * RECORD_BYTES;
        uint8_t shown = r[RECORD_SHOWN], kind = r[RECORD_KIND], factor = r[RECORD_SHOWN_FACTOR];
        int same_page = shown && r[1] == staged[1] && r[2] == staged[2];
        memcpy(r, staged, RECORD_BYTES);
        if (same_page) {
            r[RECORD_SHOWN] = shown;
            r[RECORD_KIND] = kind;
            r[RECORD_SHOWN_FACTOR] = factor;
        }
    }
    p->staged_mode &= (uint8_t)~CT_PROGRAM_PALETTE_STAGE;
}

static void records_frame(CtBattleProgram *p) /* FD/E39C */
{
    enum { ROTATE_DOWN = 2, ROTATE_UP = 3 };

    unsigned k;
    for (k = 0; k < CT_PROGRAM_RECORDS; k++) {
        uint8_t *r = p->record[k];
        unsigned m;
        if (++r[4] != r[5]) {
            continue;
        }
        r[4] = 0;
        m = r[0];
        if ((m & 0xF0) == 0x10 || (m & 0xF0) == 0x80) {
            if (++r[3] == (m & 15) + 1) {
                r[3] = 0;
            }
        }
        if (m >> 4 == ROTATE_DOWN || m >> 4 == ROTATE_UP) {
            rotate_colours(p, r, m >> 4 == ROTATE_DOWN);
        }
        if (m >> 4 == 4) {
            fade(p, k, 1);
        } else if (m >> 4 == 5) {
            fade(p, k, 0);
        }
    }
}

/* Add a fade's piece [first, end), joined to a neighbour that shows the same. */
static unsigned add_piece(CtProgramFade *out, unsigned count, unsigned max, unsigned first,
                          unsigned end, unsigned factor, unsigned kind)
{
    for (unsigned i = 0; i < count; i++) {
        if (out[i].k != factor || out[i].kind != kind) {
            continue;
        }
        unsigned size = out[i].count + end - first;
        if (size < 256 && (out[i].dst + out[i].count == (int)first || out[i].dst == end)) {
            out[i].dst = (uint8_t)(out[i].dst == end ? first : out[i].dst);
            out[i].count = (uint8_t)size;
            return count;
        }
    }
    if (count < max) {
        out[count++] =
            (CtProgramFade){(uint8_t)first, (uint8_t)(end - first), (uint8_t)factor, (uint8_t)kind};
    }
    return count;
}

/* The channels of write `at` that no newer write covers at `colour`; *end moves back to
   where that answer may change. */
static unsigned page_write_shown(const CtBattleProgram *p, unsigned at, unsigned colour,
                                 unsigned *end)
{
    unsigned shown = page_write_channels(p->page + at);
    for (unsigned i = at + 1; i < p->page_writes; i++) {
        const CtProgramFade *newer = p->page + i;
        unsigned newer_end = newer->dst + newer->count;
        if (newer->dst > colour) {
            *end = newer->dst < *end ? newer->dst : *end;
        } else if (newer_end > colour) {
            *end = newer_end < *end ? newer_end : *end;
            shown &= ~page_write_channels(newer);
        }
    }
    return shown;
}

/* A fade's kind when only some of its channels still show. The darkening kinds name
   their channels (bit 4); a white fade under a newer one-byte write is kept whole. */
static unsigned fade_kind_shown(unsigned kind, unsigned shown)
{
    enum { WHITE_ALL = 1, WHITE_CHANNELS = 0x20, DARK_CHANNELS = 0x10 };

    if (shown == WRITES_COLOUR || kind == WHITE_ALL || (kind & WHITE_CHANNELS)) {
        return kind;
    }
    return DARK_CHANNELS | (shown & (kind & DARK_CHANNELS ? kind & 7u : 7u));
}

unsigned battle_program_fades(const CtBattleProgram *p, CtProgramFade *out, unsigned max)
{
    unsigned count = 0;
    for (unsigned at = p->page_writes; at--;) {
        const CtProgramFade *write = p->page + at;
        unsigned colour = write->dst, last = write->dst + write->count;
        while (write->kind != PAGE_BASE && colour < last) {
            unsigned end = last, shown = page_write_shown(p, at, colour, &end);
            if (shown) {
                count = add_piece(out, count, max, colour, end, write->k,
                                  fade_kind_shown(write->kind, shown));
            }
            colour = end;
        }
    }
    return count;
}

int battle_program_flash_level(const CtBattleProgram *program)
{
    for (unsigned at = program->page_writes; at--;) {
        const CtProgramFade *write = program->page + at;
        if (write->dst == FLASH_ROW) {
            return write->kind == PAGE_BASE ? 256 : write->k;
        }
    }
    return -1;
}

unsigned battle_program_body_fade(const CtBattleProgram *program)
{
    unsigned fade = (unsigned)program->object_turn << CT_BODY_TURN_SHIFT;

    for (unsigned at = program->page_writes; at--;) {
        const CtProgramFade *write = program->page + at;
        if (write->dst == BODY_ROW) {
            return write->kind == PAGE_BASE
                       ? fade
                       : fade | write->k |
                             (write->kind == FADE_WHITE ? CT_BODY_WHITE : CT_BODY_BLACK);
        }
    }
    return fade;
}

void battle_program_body_colours(uint16_t out[16], const uint16_t in[16], unsigned fade)
{
    unsigned turn = fade >> CT_BODY_TURN_SHIFT & 15;
    unsigned kind = fade & CT_BODY_WHITE ? FADE_WHITE : FADE_BLACK;

    for (unsigned colour = 0; colour < 16; ++colour) {
        unsigned from = colour;
        if (colour && colour <= BODY_TURNING) {
            from = (colour - 1 + BODY_TURNING - turn) % BODY_TURNING + 1;
        }
        out[colour] = fade & (CT_BODY_WHITE | CT_BODY_BLACK)
                          ? palette_effect_color(in[from], in[from], fade & 0xFF, kind)
                          : in[from];
    }
}

/* FD/E39C writes each record from the base CGRAM page. In Delta Storm,
   records 9 and 10 overwrite record 8's arena flash. D1/8088 starts a
   new write to the first BG3 palette. D1/8097 and D1/80A7 reload both
   BG3 palettes (CD/1004), ending the old flash on the second palette. */
unsigned battle_program_magus_delta_fades(const CtBattleProgram *program, CtProgramFade out[4])
{
    enum {
        FLASH_RECORD = 8,
        ARENA_RECORD = 9,
        FRONT_RECORD = 10,
        TRIANGLE_RECORD = 11,
        FRONT_START = 16,
        TRIANGLE_START = 25,
        TRIANGLE_END = 28,
        BG3_END = 32,
        INITIAL_BG3_PALETTE = 0x25 /* D1/6240, effect 47 */
    };

    const uint8_t *front = program->record[FRONT_RECORD];
    if (front[1] != FRONT_START || front[2] != TRIANGLE_START - FRONT_START) {
        return battle_program_fades(program, out, 4);
    }

    const uint8_t *flash = program->record[FLASH_RECORD];
    const uint8_t *triangle = program->record[TRIANGLE_RECORD];
    unsigned count = 0;
    if (front[RECORD_SHOWN]) {
        out[count++] =
            (CtProgramFade){FRONT_START, front[2], front[RECORD_SHOWN_FACTOR], front[RECORD_KIND]};
    }
    unsigned flash_start = TRIANGLE_START;
    if (triangle[1] == TRIANGLE_START && triangle[2] == TRIANGLE_END - TRIANGLE_START &&
        (triangle[RECORD_SHOWN] || !triangle[0])) {
        flash_start = TRIANGLE_END;
        if (triangle[RECORD_SHOWN]) {
            out[count++] = (CtProgramFade){TRIANGLE_START, triangle[2],
                                           triangle[RECORD_SHOWN_FACTOR], triangle[RECORD_KIND]};
        }
    }
    if (flash[RECORD_SHOWN] && program->pal_id[1] == INITIAL_BG3_PALETTE) {
        out[count++] = (CtProgramFade){flash_start, BG3_END - flash_start,
                                       flash[RECORD_SHOWN_FACTOR], flash[RECORD_KIND]};
    }
    const uint8_t *arena = program->record[ARENA_RECORD];
    if (arena[RECORD_SHOWN]) {
        out[count++] =
            (CtProgramFade){arena[1], arena[2], arena[RECORD_SHOWN_FACTOR], arena[RECORD_KIND]};
    }
    return count;
}

/* CD/0B51 and D1/F6B4: the shake. */
static void shake_arm(CtBattleProgram *p, const uint8_t *q)
{
    static const uint8_t period[8] = {1, 2, 3, 4, 8, 16, 32, 64},
                         step[8] = {1, 2, 4, 8, 16, 32, 64, 128};
    static const uint8_t xmask[4] = {0, 0x28, 0xA0, 0xA8}, ymask[4] = {0, 0x14, 0x50, 0x54};
    unsigned a;
    for (a = 0; a < 2; a++) {
        uint8_t *x = p->shake[a];
        unsigned b0 = q[1 + a * 2], b1 = q[2 + a * 2];
        x[3] = period[(b0 & 0x1C) >> 2];
        x[2] = 0;
        x[5] = step[(b0 & 0xE0) >> 5];
        x[4] = 0;
        x[7] = (uint8_t)(b1 & 15);
        x[6] = (uint8_t)(b1 >> 4);
        x[0] = (uint8_t)(b0 & 3);
    }
    p->shake_layers = (uint8_t)(ymask[q[3] & 3] | xmask[q[1] & 3]);
}

/* CD:1D98, op C0: both axes redraw their noise every frame. Each operand triple is an
   amplitude, the amplitude it steps to and the frames per step; the last operand picks
   the layers. A first operand with bit 7 set stops the shake. */
static void shake_command(CtBattleProgram *p, unsigned operands)
{
    enum { STOP = 0x80, AXES = 2, AXIS_OPERANDS = 3 };

    if (d1(operands) & STOP) {
        p->shake[0][0] = 0;
        p->shake[1][0] = 0;
        p->shake_layers = 0;
        return;
    }
    for (unsigned axis = 0; axis < AXES; ++axis) {
        uint8_t *shake = p->shake[axis];
        unsigned at = operands + 1 + axis * AXIS_OPERANDS;
        shake[2] = 0;
        shake[3] = 1;
        shake[4] = 0;
        shake[5] = d1(at + 2);
        shake[6] = d1(at);
        shake[7] = d1(at + 1);
        shake[0] = shake[6] | shake[7];
    }
    p->shake_layers = d1(operands + 1 + AXES * AXIS_OPERANDS);
}

static int shake_axis(CtBattleProgram *p, uint8_t *o, int seed)
{
    if (++o[2] >= o[3]) {
        int a = seed < 0 ? o[2] : seed;
        o[2] = 0;
        o[1] = ct_battle_rng[(a + p->clock + 1) & 255];
    }
    if (++o[4] >= o[5]) {
        o[4] = 0;
        if (o[6] > o[7]) {
            if (!--o[6]) {
                o[0] = 0;
            }
        } else if (o[6] < o[7]) {
            ++o[6];
        }
    }
    return (o[1] * o[6]) >> 8;
}

void battle_program_request(CtBattleProgram *p, const uint8_t *q, unsigned n)
{
    unsigned hn, x, y, a54;
    if (!n) {
        return;
    }
    hn = q[0] >> 4;
    a54 = n > 1 ? q[1] : 0;
    if (hn == 4 || hn == 5) { /* D1/F6B4 arm / D1/F692 stop */
        p->shake[0][0] = p->shake[1][0] = 0;
        p->shake_layers = 0;
        if (hn == 4 && n >= 5) {
            shake_arm(p, q);
        }
        return;
    }
    if (hn > 5) {
        return;
    }
    /* D1/F74D: records A and B from CE:F0E6 / CE:F0EE, the step and ticks by $54. */
    x = q[0] & 0xF0;
    for (y = 0; y < 8; y++) {
        p->staged[1 + y] = ct_battle_bank_ce[0xF0E6 + x + y];
        p->staged[13 + y] = ct_battle_bank_ce[0xF0EE + x + y];
    }
    p->staged[0] = p->staged[12] = (uint8_t)((a54 & 0x40 ? 0x10 : 0) | 0x40);
    p->staged[6] = p->staged[18] = (uint8_t)(a54 & 7);
    x = (a54 & 0x38) >> 1;
    p->staged[4] = ct_battle_bank_ce[0xF126 + x];
    p->staged[5] = ct_battle_bank_ce[0xF127 + x];
    p->staged[16] = ct_battle_bank_ce[0xF128 + x];
    p->staged[17] = ct_battle_bank_ce[0xF129 + x];
    x = (a54 & 0x38) >> 2;
    p->staged[3] = ct_battle_bank_ce[0xF146 + x];
    p->staged[15] = ct_battle_bank_ce[0xF147 + x];
    if (a54 & 0x80) {
        static const uint8_t at[4] = {7, 8, 19, 20};
        unsigned i;
        if (a54 & 0x40) {
            for (i = 0; i < 4; i++) {
                if (!p->staged[at[i]]) {
                    p->staged[at[i]] = 0x80;
                }
            }
        } else {
            for (i = 0; i < 4; i++) {
                p->staged[at[i]] = p->staged[at[i]] ? 0x80 : 0;
            }
            p->staged_mode |= CT_PROGRAM_PALETTE_STAGE;
            return;
        }
    }
    if (a54 & 0x40) {
        uint8_t t = p->staged[7];
        p->staged[7] = p->staged[8];
        p->staged[8] = t;
        t = p->staged[19];
        p->staged[19] = p->staged[20];
        p->staged[20] = t;
    }
    p->staged_mode |= CT_PROGRAM_PALETTE_STAGE;
}

typedef struct ProgramPoints {
    uint8_t *values;
    uint8_t mapped[12];
    CtProgramPointMap *map;
    unsigned mapped_count;
} ProgramPoints;

enum { PROGRAM_POINTS = 6 };

/* Map the first `count` points, each once, at the first operation that consumes it; later
   operations retain the same in-place clamps as CD/2433 and CD/2436. */
static uint8_t *program_points(ProgramPoints *points, unsigned count)
{
    if (!points->mapped_count) {
        memcpy(points->mapped, points->values, sizeof(points->mapped));
        points->values = points->mapped;
    }
    if (count > points->mapped_count) {
        points->map(points->mapped + points->mapped_count * 2, count - points->mapped_count);
        points->mapped_count = count;
    }
    return points->values;
}

/* CD:1AEB, op CD: a leap from the slot's current height. The speed starts just under a
   pixel per step and the operand sets how many steps it takes to run out. */
static void leap_begin(CtProgramSlot *slot, unsigned steps)
{
    enum { FULL = 0xffff };

    slot->leap_falling = 0;
    slot->leap_speed = FULL;
    slot->leap_step = (uint16_t)(steps ? FULL / steps : FULL);
    slot->leap_height = FULL;
    slot->leap_base = slot->ofs_y;
}

/* D1:F559, op CE: one step of the leap, eight to a frame. The speed runs down to
   nothing and back up while the 16.16 height follows it. The OBJ slot subtracts the
   height and the BG3 slot, which moves a scroll position, adds it. */
static void leap_step(CtProgramSlot *slot, int is_obj_slot)
{
    enum { HEIGHT_SHIFT = 16, SPEED_LIMIT = 0xffff };

    if (slot->leap_falling) {
        unsigned speed = (unsigned)slot->leap_speed + slot->leap_step;
        if (speed > SPEED_LIMIT) {
            slot->leap_falling = 0;
        } else {
            slot->leap_speed = (uint16_t)speed;
        }
        slot->leap_height -= slot->leap_speed;
    } else {
        if (slot->leap_speed < slot->leap_step) {
            slot->leap_falling = 1;
        } else {
            slot->leap_speed = (uint16_t)(slot->leap_speed - slot->leap_step);
        }
        slot->leap_height += slot->leap_speed;
    }
    int height = (int16_t)(slot->leap_height >> HEIGHT_SHIFT);
    slot->ofs_y = (int16_t)(slot->leap_base + (is_obj_slot ? -height : height));
}

/* CD/2B12, op 80 12: the first bound point's height, kept inside the arena. */
enum { CLAMP_POINT_HEIGHT = 0x12, FIRST_ENEMY_HEIGHT = 0x6F, BGMODE_BG3_FRONT = 0x08 };

static void clamp_point_height(uint8_t *points)
{
    enum { TOP = 0x31, BOTTOM = 0xD4 };

    if (points[1] < TOP) {
        points[1] = TOP;
    } else if (points[1] > BOTTOM) {
        points[1] = BOTTOM;
    }
}

/* The original takes 20 to 26 frames over a picture; effect 84's two slots meet only because
   of them. */
enum { ERA_LOAD_FRAMES = 20 };

/* The room rows an era's picture takes, held black from its load until it is faded in. */
enum { ERA_FIRST = 0x20, ERA_COUNT = 0x30, PAGE_BLACK = 0, PAGE_WHITE = 1, PAGE_FULL = 255 };

/* Ops 80 17 to 80 1C, which effect 84 runs on the last fight's room and party. */
static void room_command(CtBattleProgram *p, unsigned command)
{
    enum { ENEMY_FIRST = 0x90, PARTY_FIRST = 0xD0, SPRITE_ROWS = 0x30 };

    switch (command) {
    case 0x17:
        p->room_commands |= CT_PROGRAM_SECOND_VORTEX;
        page_write(p, ERA_FIRST, ERA_COUNT, 0, PAGE_BASE);
        break;
    case 0x18:
        p->room_commands |= CT_PROGRAM_VORTEX_JOINS;
        break;
    case 0x19: /* CD/2AA1 */
        ++p->slot_signal;
        break;
    case 0x1A:
        p->room_commands |= CT_PROGRAM_WHITEN_ROOM;
        page_write(p, ENEMY_FIRST, SPRITE_ROWS, PAGE_FULL, PAGE_WHITE);
        break;
    case 0x1C: /* D1/E8C1 */
        page_write(p, PARTY_FIRST, SPRITE_ROWS, PAGE_FULL, PAGE_WHITE);
        break;
    default:
        break;
    }
}

/* One slot's frame (CD/1654): ops until a block request, an idle or the end. */
static __attribute__((optimize("O2"))) void slot_run(CtBattleProgram *p, CtProgramSlot *s,
                                                     uint8_t *st, ProgramPoints *points)
{
    unsigned guard;
    uint8_t *bound = points->values;
    for (guard = 0; guard < 256; guard++) {
        unsigned at = s->p, op = d1(at), b0 = d1(at + 1), b1 = d1(at + 2), len;
        if (op < 0x80) {
            if (op == 0x7F) {
                s->p = (uint16_t)(at + 1);
                return;
            }
            p->block = (uint8_t)(op + s->block_ofs);
            p->block_new = 1; /* D1674: a BG3 block request */
            if (p->upload_count < 2) {
                p->upload_block[p->upload_count] = p->block;
                p->upload_quadrant[p->upload_count++] = p->quadrant;
            }
            /* CD/0607 consumes the quadrant along with its block request. */
            p->quadrant = 0;
            s->p = (uint16_t)(at + 1);
            return;
        }
        if (op == 0xFF) {
            s->on = 0;
            return;
        }
        unsigned info = ct_battle_program_ops[op - 0x80];
        len = info & CT_PROGRAM_OP_LENGTH;
        if (!len) {
            s->on = 0;
            return;
        }
        if (points->map && (info & CT_PROGRAM_OP_POINTS)) {
            int beam = op == CT_PROGRAM_OP_CROSS_BEAM || op == CT_PROGRAM_OP_SKY_BEAM;
            bound = program_points(points, beam ? 1 : PROGRAM_POINTS);
        }
        if (info & CT_PROGRAM_OP_WINDOW) {
            if (op == 0x89 && p->fast_steps) {
                (void)battle_window_op(p, op, at, bound, st);
            }
            if (battle_window_op(p, op, at, bound, st)) {
                s->p = (uint16_t)(at + len);
                continue;
            }
        }
        switch (op) {
        case 0x80:
            if (battle_window_op(p, op, at, bound, st)) {
                break;
            }
            if (b0 == CT_PROGRAM_FADE_ARENA_BODY && p->arena_kind) {
                unsigned limit = p->arena_kind >> 8;
                p->arena_kind |= CT_PROGRAM_ARENA_BODY_FADE;
                /* CD/2B27 restricts records 9 and 10 to the body's colours. */
                for (unsigned record = 9; record <= 10; ++record) {
                    p->record[record][1] = (uint8_t)limit;
                    p->record[record][2] = (uint8_t)(CT_PROGRAM_OBJ_COLORS - limit);
                }
                break;
            }
            if (b0 == CLAMP_POINT_HEIGHT) {
                bound = points->map ? program_points(points, PROGRAM_POINTS) : bound;
                clamp_point_height(bound);
                break;
            }
            if (battle_layer_table_command(p, b0)) {
                break;
            }
            room_command(p, b0);
            frog_effect_command(p, s, b0);
            if (b0 == 0x13) {
                st[0x1A] = 1; /* CD/2D39: $5D9A := 1 */
            }
            break;
        case 0x81:
            s->divider = s->left = (uint8_t)b0;
            break;
        case 0x87:
            p->raster_mode = (uint8_t)b0;
            break; /* CD/2687 */
        case 0x8F:
            wave_command(p, b0, b1, d1(at + 3));
            break;
        case 0x82: { /* CD/2DD6: step the point */
            int n = (b0 & 0x1F) + 1;
            switch ((b0 & 0xE0) >> 5) {
            case 0:
                s->ofs_x += n;
                s->ofs_y -= n;
                break;
            case 1:
                s->ofs_y -= n;
                break;
            case 2:
                s->ofs_y -= n;
                s->ofs_x -= n;
                break;
            case 3:
                s->ofs_x += n;
                break;
            case 4:
                s->ofs_x -= n;
                break;
            case 5:
                s->ofs_y += n;
                s->ofs_x += n;
                break;
            case 6:
                s->ofs_y += n;
                break;
            default:
                s->ofs_y += n;
                s->ofs_x -= n;
                break;
            }
            break;
        }
        case 0x83:
        case 0x85: /* loop heads */
            s->loop = (uint8_t)(b0 + 1);
            s->loop_at = (uint16_t)(at + 1);
            if (op == 0x85) {
                s->block_ofs = 0;
            }
            if (op == 0x83 && p->fast_steps) {
                s->loop = (uint8_t)((b0 + 2) / 2); /* half the passes, rounded up */
            }
            break;
        case 0x84:
        case 0x86: /* loop ends */
            if (--s->loop) {
                s->p = (uint16_t)(s->loop_at + 1);
                if (op == 0x86) {
                    ++s->block_ofs;
                }
                continue;
            }
            if (op == 0x86) {
                s->block_ofs = 0;
            }
            break;
        case 0x8E: { /* CD/29E3: a colour record */
            unsigned k = 4 + ct_battle_bank_cd[0x2A42 + (d1(at + 6) & 7)] / 12;
            uint8_t *r = p->record[k % CT_PROGRAM_RECORDS];
            r[0] = (uint8_t)(b0 & 0xF0);
            r[6] = (uint8_t)(b0 & 15);
            r[1] = (uint8_t)b1;
            r[2] = d1(at + 3);
            r[7] = d1(at + 4);
            r[8] = d1(at + 5);
            r[3] = (uint8_t)(d1(at + 6) & 0xF8);
            r[5] = (uint8_t)(d1(at + 7) & 15);
            r[4] = (uint8_t)(d1(at + 7) >> 4);
            break;
        }
        case 0x90: { /* CD/2EF7: mosaic */
            int hi = (p->mosaic >> 4) & 15;
            if (!(b0 & 0x80)) {
                hi += b0 & 15;
                if (hi & 0xF0) {
                    hi = 15;
                }
            } else {
                hi -= b0 & 15;
                if (hi < 0) {
                    hi = 0;
                }
            }
            p->mosaic = (uint8_t)(hi << 4 | ((b0 >> 4) & 15));
            break;
        }
        case 0x91:
            s->ret = (uint16_t)(at + 3);
            s->p = (uint16_t)d1w(at + 1);
            continue;
        case 0x92:
            s->p = s->ret;
            continue;
        case 0x9C: { /* CD/303B: COLDATA, then the register's channels */
            int c = p->coldata, v;
            if (!b1) {
                c = (int)b0;
            } else {
                v = ((c & 0x1F) + (int)b1) & 255;
                if (v & 0xE0) {
                    v = b1 & 0x80 ? 0 : 0x1F;
                }
                c = (c & 0xE0) | v;
            }
            p->coldata = (uint8_t)c;
            if (c & 0x20) {
                p->fix[0] = (uint8_t)(c & 31);
            }
            if (c & 0x40) {
                p->fix[1] = (uint8_t)(c & 31);
            }
            if (c & 0x80) {
                p->fix[2] = (uint8_t)(c & 31);
            }
            break;
        }
        case 0x93:
            p->ts = (uint8_t)b0;
            p->cgwsel = (uint8_t)b1;
            p->cgadsub = d1(at + 3) & p->display_mask;
            break;
        case 0x9A:
            p->cgwsel = (uint8_t)b0;
            break;
        case 0x9B:
            p->cgadsub = (uint8_t)(b0 & p->display_mask);
            break;
        case 0x9D:
            p->layers = (uint8_t)(b0 & p->display_mask);
            break;
        case 0xA0:
            p->ts = (uint8_t)(b0 & p->display_mask);
            break;
        case 0xB9:
            p->pal_id[0] = p->pal_id[1] = (uint8_t)b0;
            palette_reload(p);
            break;
        case 0xD2:
            p->pal_id[0] = p->pal_id[1] = st[0x0A];
            palette_reload(p);
            break;
        case 0xA9:
            if (!st[b0 & 63]) {
                s->p = (uint16_t)(at + 1 - b1);
                s->p++;
                continue;
            }
            break;
        case 0xAA: { /* CD/1C32: the anchor = -point b0 */
            unsigned y = (b0 * 2) & 255;
            s->anchor_x = (int16_t)-(int)bound[y % 12];
            s->anchor_y = (int16_t)-(int)bound[(y + 1) % 12];
            break;
        }
        case 0xB0:
            p->bg3_low = !(b0 & BGMODE_BG3_FRONT);
            break;
        case 0xB7:
            p->quadrant = (uint8_t)(b0 & 3);
            break;
        case 0xBF: /* wait while records 8-11 run */
            if (p->record[8][0] | p->record[9][0] | p->record[10][0] | p->record[11][0]) {
                s->p = (uint16_t)(at + 1 - b0 + 1);
                continue;
            }
            break;
        case 0xC0:
            shake_command(p, at + 1);
            break;
        case 0xC3:
            st[0x0F]++;
            break;
        case 0xC8: /* CD/1B9F: down with the first enemy */
            s->ofs_y = (int16_t)(s->ofs_y + ((FIRST_ENEMY_HEIGHT - p->first_enemy_y) & 255));
            break;
        case 0xC9:
            p->staged_mode ^= CT_PROGRAM_MATH_SWAP;
            break; /* CD/1B78 */
        case 0xCA:
            s->p = (uint16_t)d1w(at + 1);
            continue;
        case 0xCB: /* CD/1B5E */
            if ((p->arena_kind & CT_PROGRAM_ARENA_KIND_MASK) == CT_PROGRAM_ARENA_BODY) {
                s->p = (uint16_t)d1w(at + 1);
                continue;
            }
            break;
        case 0xCD:
            leap_begin(s, b0);
            break;
        case 0xCE:
            leap_step(s, s == p->slot + CT_PROGRAM_FROG_OBJ_SLOT);
            break;
        case 0xD0:
        case 0xD1: {
            unsigned v = st[b0 & 63], y = (op == 0xD0 ? (v & 15) << 1 : (v & 0xF0) >> 3) + 1;
            s->p = (uint16_t)d1w(at + 1 + y);
            continue;
        }
        case 0xD3: {
            unsigned v = (p->regs[b0 & 7] + st[0x0C]) & 255;
            p->regs[b0 & 7] = (uint8_t)(v < st[0x0E] ? v : st[0x0E]);
            break;
        }
        case 0xD4: {
            int v = p->regs[b0 & 7] - st[0x09];
            p->regs[b0 & 7] = (uint8_t)(v < 0 ? 0 : v);
            break;
        }
        case 0xD5:
            if (p->regs[b0 & 7]) {
                s->p = (uint16_t)(at + 1 - b1 + 1);
                continue;
            }
            break;
        case 0xD6:
            if (p->regs[b0 & 7] != st[0x0E]) {
                s->p = (uint16_t)(at + 1 - b1 + 1);
                continue;
            }
            break;
        case 0xD8:
            if (b0 & 0x80) {
                st[b0 & 0x3F] = 0;
            } else {
                st[b0 & 63] = (uint8_t)(st[b0 & 63] + b1);
            }
            break;
        case 0xDC:
            p->sound_id = (uint8_t)b0;
            p->sound_pan = 0x80;
            p->sound = 1;
            break;
        case 0xDE:
            p->pose_gate = (uint8_t)b0;
            break; /* CD:1918 */
        case 0xE1:
            p->staged_mode ^= CT_PROGRAM_PALETTE_SWAP;
            break; /* CD/1B9A → D1/E70A */
        case 0xE4:
            p->sound_id = (uint8_t)b0;
            p->sound_pan = bound[0];
            p->sound = 1;
            break;
        case 0xE5:
            st[b0 & 63]++;
            break;
        case 0xE6:
            p->object_add = (uint8_t)b0;
            break;
        case 0xE7:
            split_command(p, b0);
            break;
        case 0xEA:
            p->backdrop = (uint16_t)(b0 | b1 << 8);
            p->backdrop_on = 1;
            break;
        case 0xEF: /* CD/1834: a 256-frame timeout */
            if (!++p->timeout) {
                p->record[8][0] = p->record[9][0] = p->record[10][0] = p->record[11][0] = 0;
            }
            break;
        case 0xF0:
            p->regs[b0 & 7] = st[0x0F];
            break;
        case 0xF1:
            if (p->cd44) {
                s->p = (uint16_t)(at + 1 - b0 + 1);
                continue;
            }
            break;
        case 0xF2:
            p->cd45 = (uint8_t)b0;
            p->cd44 = ERA_LOAD_FRAMES;
            p->room_commands |= CT_PROGRAM_LOAD_ERA;
            page_write(p, ERA_FIRST, ERA_COUNT, 0, PAGE_BLACK);
            break;
        case 0xF6: /* CD/17E5: wait for the other slot's 80 19 */
            if (!p->slot_signal) {
                s->p = (uint16_t)(at + 1 - b0 + 1);
                continue;
            }
            p->slot_signal = 0;
            break;
        case 0xF8:
            p->copied_from = (uint8_t)b0;
            p->copied_to = (uint8_t)b1;
            break;
        case 0xF5:
            p->display_mask = (uint8_t)b0;
            break; /* CD:17FF publishes $CD46. */
        default:
            (void)battle_layer_op(p, s, op, at, bound);
            break;
        }
        s->p = (uint16_t)(at + len);
    }
    s->on = 0;
}

/* CD/0B1E protects the arena body's background colours while normal
   effects fade the rest of the arena. OBJ records retain their own range. */
static void clamp_arena_fades(CtBattleProgram *program)
{
    if (!program->arena_kind || (program->arena_kind & CT_PROGRAM_ARENA_BODY_FADE)) {
        return;
    }
    unsigned limit = program->arena_kind >> 8;
    for (unsigned record = 8; record < CT_PROGRAM_RECORDS; ++record) {
        uint8_t *fade = program->record[record];
        unsigned start = fade[1];
        if (fade[0] && start < CT_PROGRAM_OBJ_COLORS && ((start + fade[2]) & 255u) > limit) {
            fade[2] = (uint8_t)(limit - start);
        }
    }
}

static void program_frame(CtBattleProgram *p, uint8_t st[64], uint8_t pts[12],
                          CtProgramPointMap *map)
{
    unsigned k, idle = 0;
    ProgramPoints points;
    points.values = pts;
    points.map = map;
    points.mapped_count = 0;
    ++p->clock;
    p->frog_objects = 0;
    battle_layer_carry_lines(p);
    /* CD/04C7: the main loop's CD/0009 takes op F2's request and unpacks the picture
       (D1/ECF3) before it clears $CD44, for which the program waits. */
    if (p->cd44) {
        --p->cd44;
    }
    if (p->staged_mode & CT_PROGRAM_PALETTE_STAGE) {
        stage_records(p);
    }
    if (!p->done && st[0x1B]) { /* CD/1609 */
        p->wave_entries = 0;    /* $CA92 back to 1: no wave until an 8F */
        for (k = 0; k < CT_PROGRAM_SLOTS; k++) {
            CtProgramSlot *s = p->slot + k;
            if (!s->on) {
                ++idle;
                continue;
            }
            if (--s->left) {
                continue;
            }
            s->left = s->divider ? s->divider : 1;
            slot_run(p, s, st, &points);
        }
        if (idle == CT_PROGRAM_SLOTS) {
            st[0x1B] = 0;
            ++p->done;
        }
        /* The bands' HDMA writes $2130-$2132 on every line from $BB05 on, over what 93,
           9A or 9B staged. $BB05, their CGWSEL, stays 0: only COLDATA is added. */
        if (p->raster_mode == CT_PROGRAM_RASTER_BANDS && p->band_table && p->band_math) {
            p->cgadsub = p->band_math & p->display_mask;
            p->cgwsel = 0;
        }
    }
    clamp_arena_fades(p);
    records_frame(p);
    {
        int x = 0, y = 0;
        if (p->shake[0][0]) {
            x = shake_axis(p, p->shake[0], -1);
        }
        if (p->shake[1][0]) {
            y = shake_axis(p, p->shake[1], 0x40);
        }
        p->shake_x = (int8_t)x;
        p->shake_y = (int8_t)y;
    }
}

void battle_program_frame(CtBattleProgram *program, uint8_t store[64], uint8_t points[12])
{
    program_frame(program, store, points, 0);
}

void battle_program_frame_mapped(CtBattleProgram *program, uint8_t store[64], uint8_t points[12],
                                 CtProgramPointMap *map)
{
    program_frame(program, store, points, map);
}

/* CD/107D for one block: its layout D1:A575[$C9FE + n], a stride byte, the
   $CA01 * 2 presence masks and a tile stream; a present entry takes
   lo = ((t & 38) << 2) + ((t & 7) << 1), hi = (t & C0) | 38 | (CF:E200
   [base + lo >> 4] & CE:F03E[lo >> 1 & 7] ? 04 : 00) at row*16 + CE:F046[col]. */
int battle_program_block_begin(const CtBattleProgram *p, unsigned n, CtBlockCursor *c,
                               uint16_t out[256])
{
    unsigned count = p->layout[0] & 0x3F, li, lp;
    for (li = 0; li < 256; li++) {
        out[li] = 0x00EE;
    }
    c->rows = 0;
    if (!p->bg3 || (count && n >= count)) {
        return 0;
    }
    li = (p->layout[2] | p->layout[3] << 8) + n;
    lp = d1w(0xA575 + li * 2);
    c->stride = d1(lp);
    for (li = 0; li < 32; li++) {
        c->masks[li] = d1(lp + 1 + li);
    }
    c->rows = p->layout[5];
    c->lp = (uint16_t)((lp + c->rows * 2 + 1) & 0xFFFF);
    c->x73 = p->layout[1];
    c->col = c->row = c->mi = c->mask = c->cycle = 0;
    c->left = 1;
    return 1;
}

static BATTLE_HOT int block_rows(CtBlockCursor *cursor, uint16_t out[256], unsigned rows)
{
    enum { BLOCK_COLUMNS = 16, BLOCK_ENTRIES = 256, MASK_BYTES = 32 };

    unsigned stream = cursor->lp;
    unsigned column = cursor->col;
    unsigned row = cursor->row;
    unsigned mask_index = cursor->mi;
    unsigned left = cursor->left;
    unsigned mask = cursor->mask;
    unsigned cycle = cursor->cycle;
    unsigned base = cursor->x73;
    unsigned stride = cursor->stride;

    for (;;) {
        if (!--left) {
            left = 8;
            mask = cursor->masks[mask_index++ & (MASK_BYTES - 1)];
        }
        if (mask & 0x80) {
            unsigned at = row * BLOCK_COLUMNS + (ct_battle_bank_ce[0xF046 + column] >> 1);
            unsigned tile = d1(stream);
            unsigned low = (((tile & 0x38) << 2) + ((tile & 7) << 1)) & 255;
            unsigned half = low >> 1;
            unsigned flags;

            if (stride & 0x80) {
                ++cycle;
                stream = (stream + 1) & 0xffff;
                if (!(cycle & 0x1f)) {
                    stream = (stream - 0x20) & 0xffff;
                }
            } else {
                stream = (stream + stride) & 0xffff;
            }
            flags = ct_battle_bank_cf[0xE200 + (((half >> 3) + base) & 255)] &
                            ct_battle_bank_ce[0xF03E + (half & 7)]
                        ? 4
                        : 0;
            if (at < BLOCK_ENTRIES) {
                out[at] = (uint16_t)(low | (((tile & 0xc0) | 0x38 | flags) << 8));
            }
        }
        mask = (mask << 1) & 255;
        if (++column == BLOCK_COLUMNS) {
            column = 0;
            ++row;
            if (!--cursor->rows || !--rows) {
                break;
            }
        }
    }
    cursor->lp = (uint16_t)stream;
    cursor->col = (uint8_t)column;
    cursor->row = (uint8_t)row;
    cursor->mi = (uint8_t)mask_index;
    cursor->left = (uint8_t)left;
    cursor->mask = (uint8_t)mask;
    cursor->cycle = (uint8_t)cycle;
    return !cursor->rows;
}

int battle_program_block_rows(CtBlockCursor *c, uint16_t out[256], unsigned rows)
{
    if (!c->rows) {
        return 1;
    }
    platform_work_bank(PLATFORM_WORK_BATTLE);
    return block_rows(c, out, rows);
}

int battle_program_block(const CtBattleProgram *p, unsigned n, uint16_t out[256])
{
    CtBlockCursor c;
    if (!battle_program_block_begin(p, n, &c, out)) {
        return 0;
    }
    battle_program_block_rows(&c, out, 256);
    return 1;
}
