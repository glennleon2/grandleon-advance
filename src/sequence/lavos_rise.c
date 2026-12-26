/* C3 entry 3: Lavos rises in 1999 (FF23, and FF63 in the attract demo).
 * Native handlers for the overlay routines entry 3 reaches; the overlay's
 * own scripts ($7E:6898/68A1 attract, $7E:6902/693A story) stay data.
 * Source routines: $7E:671F (set-up), 6844, 69AF, 6A23, 6A51/6A74/6A97,
 * 6ACD, 73C6 and the VBlank routine 66DD.
 */
#include "lavos_rise.h"
#include "byte_access.h"
#include "ending_sequence.h"
#include <string.h>

enum {
    ATTRACT_BIT = 0x40,
    ENTRY_MASK = 0x1F,
    SCRIPT_PAGE_A = 0x0A00,
    SCRIPT_PAGE_B = 0x0B00,
    OFFSET_TABLE = 0x0043,     /* BG3 column offsets, DMAed by 66DD */
    OFFSET_TABLE_BYTES = 0x40, /* 32 columns, swinging out over the first 16 */
    OFFSET_APPLY_BG1 = 0x2000,
    SCROLL_LINES = 0xF000, /* BG1 horizontal scroll per line (HDMA channel 1) */
    SCROLL_LINE_BYTES = 0x01C0,
    BLANK_MAP = 0x1400, /* $7E:1400-167F: ten rows of $0100 */
    BLANK_MAP_BYTES = 0x0280,
    BLANK_ENTRY = 0x0100,
    CURTAIN_EDGES = 0xF1C4,
    MOSAIC_PERIOD = 0x14,
    COLOUR_RECORDS = 0x0520,
    COLOUR_RECORD_BYTES = 0x0C,
    COLOUR_RECORD_SPAN = 0x90
};

static void ppu(const CtRaceIo *io, unsigned reg, unsigned value)
{
    if (io && io->ppu) {
        io->ppu(io->ctx, (uint8_t)reg, (uint8_t)value);
    }
}

int lavos_rise_has(uint8_t operand)
{
    return (operand & ENTRY_MASK) == LAVOS_RISE_ENTRY && (operand & 0x80) == 0;
}

/* $7E:6ACD: both colour records ($0520 and $052C) restart with mode A. */
static void colour_records_6ACD(uint8_t *w, uint8_t mode)
{
    w[0x0520] = w[0x052C] = mode;
    w[0x0521] = 0x20;
    w[0x052D] = 0x50;
    w[0x0522] = w[0x052E] = 0x20;
    w[0x0524] = w[0x0530] = 0;
    w[0x0526] = w[0x0532] = 0;
    w[0x0527] = w[0x0533] = 0;
    w[0x0528] = w[0x0534] = 0xFF;
}

/* The steps' speeds ($0523/$052F) are each LDA's own operand, which the
   attract set-up rewrites ($6A5F, $6A82, $6AAB). */
static void colour_step(uint8_t *w, uint8_t mode, unsigned speed_operand)
{
    colour_records_6ACD(w, mode);
    w[0x0523] = w[0x052F] = w[speed_operand];
    w[0x0525] = w[0x0531] = 1;
}

/* $7E:6A51, 6A74, 6A97: once the colour records finish, start the next. */
static unsigned colour_chain(uint8_t *w, unsigned task, const CtRaceIo *io)
{
    if (w[COLOUR_RECORDS]) {
        return task; /* LDA $0520 / BEQ / RTS */
    }
    switch (task) {
    case 0x6A51:
        colour_step(w, 0x50, 0x6A5F);
        return 0x6A74; /* LDX #6A74 / JMP $39B1 */
    case 0x6A74:
        colour_step(w, 0x40, 0x6A82);
        return 0x6A97;
    default:
        ppu(io, 0x2C, 0x13); /* 6A9F LDX #0013 / STX $212C */
        ppu(io, 0x2D, 0x00);
        colour_step(w, 0x40, 0x6AAB);
        w[0x0527] = w[0x0533] = 0xFF;
        w[0x0528] = w[0x0534] = 0;
        return 0; /* JMP $39A7 */
    }
}

/* $7E:69AF: the column offsets swing out by $0B00 per column and back, BG3
   scrolls by $0B00, BG2's lower scroll follows $0B04 / 4, and every $14
   frames a mosaic step counts down $C4. */
static void shimmer_69AF(uint8_t *w, const CtRaceIo *io)
{
    unsigned step = load16(w + 0x0B00) & 7;
    unsigned offset = ((step ^ 0xFFFF) + 1) << 3;
    unsigned x;
    store16(w + 0x0B00, step);
    for (x = 0; x < OFFSET_TABLE_BYTES / 2; x += 2) {
        offset = (offset + step) & 0xFFFF;
        store16(w + OFFSET_TABLE + x, (offset & 0x03FF) | OFFSET_APPLY_BG1);
    }
    for (; x < OFFSET_TABLE_BYTES; x += 2) {
        offset = (offset - step) & 0xFFFF;
        store16(w + OFFSET_TABLE + x, (offset & 0x03FF) | OFFSET_APPLY_BG1);
    }
    store16(w + 0x00F0, offset);
    store16(w + 0x003D, load16(w + 0x003D) + step);
    store16(w + 0x003F, load16(w + 0x0B04) >> 2);
    store16(w + 0x0B04, load16(w + 0x0B04) - 1);
    if (--w[0x00C3] == 0 && w[0x00C4]) {
        uint8_t size = --w[0x00C4];
        ppu(io, 0x06, (uint8_t)(size << 4 | 1)); /* ASL x3 / SEC / ROL / STA $2106 */
        w[0x00C3] = MOSAIC_PERIOD;
    }
}

/* $7E:6A23: alternate lines of BG1 shift by $0B00, the pair swapping each
   frame by $08's parity. */
static void line_shift_6A23(uint8_t *w)
{
    unsigned shift = load16(w + 0x0B00);
    unsigned odd = w[0x0008] & 1;
    unsigned x;
    for (x = 0; x < SCROLL_LINE_BYTES; x += 4) {
        store16(w + SCROLL_LINES + x, odd ? shift : 0);
        store16(w + SCROLL_LINES + x + 2, odd ? 0 : shift);
    }
}

/* $7E:73C6: page A's angle ($0A0A) and scale ($0A00 / 4) through the
   multiplier ($211B x $211C, read at $2134), into $1F-$2D. */
static unsigned scaled_73C6(unsigned sine, unsigned scale)
{
    int negative = (sine & 0x8000) != 0;
    unsigned magnitude = negative ? ((sine ^ 0xFFFF) + 1) & 0xFFFF : sine;
    unsigned product = (unsigned)((int16_t)magnitude * (int8_t)scale) & 0xFFFF;
    unsigned result = product >> 3;
    return negative ? ((result ^ 0xFFFF) + 1) & 0xFFFF : result;
}

static void matrix_73C6(uint8_t *w, const CtRaceIo *io)
{
    unsigned angle = load16(w + 0x0A0A);
    unsigned scale = w[0x0A00] >> 2;
    unsigned a = scaled_73C6(CtSeqSine(io, angle + 0x0100), scale); /* JSR $3461 */
    unsigned b = scaled_73C6(CtSeqSine(io, angle), scale);          /* JSR $3465 */
    store16(w + 0x001F, a);
    store16(w + 0x0025, a);
    store16(w + 0x0021, b);
    store16(w + 0x0023, ((b ^ 0xFFFF) + 1) & 0xFFFF);
    store16(w + 0x002B, load16(w + 0x0A02));
    store16(w + 0x0027, load16(w + 0x0A02));
    store16(w + 0x002D, load16(w + 0x0A04));
    store16(w + 0x0029, load16(w + 0x0A04));
}

static int call(uint8_t *w, unsigned page, unsigned target, const CtRaceIo *io)
{
    (void)w;
    (void)page;
    CtSeqFault(io, target, CT_SEQ_FAULT_CALL);
    return -1;
}

static unsigned task(uint8_t *w, unsigned slot, unsigned address, const CtRaceIo *io)
{
    switch (address) {
    case 0x3749:
        CtSeqScript(w, SCRIPT_PAGE_A, io, call);
        return address;
    case 0x3754:
        CtSeqScript(w, SCRIPT_PAGE_B, io, call);
        return address;
    case 0x347A:
    case 0x3495:
    case 0x34E3:
        return CtSeqTaskFade(w, slot, address, io);
    case 0x424D:
        return CtSeqTaskAbort(w, address, io); /* the attract's button */
    case 0x37FA:
        CtSeqPaletteService(w, io, 0);
        return address;
    case 0x6844:
        CtSeqCurtain01E4(w, slot, io); /* JSL C3/01E4; $0351's parity picks the table */
        return address;
    case 0x69AF:
        shimmer_69AF(w, io);
        return address;
    case 0x6A23:
        line_shift_6A23(w);
        return address;
    case 0x6A51:
    case 0x6A74:
    case 0x6A97:
        return colour_chain(w, address, io);
    case 0x73C6:
        matrix_73C6(w, io);
        return address;
    default:
        CtSeqFault(io, address, CT_SEQ_FAULT_TASK);
        return address;
    }
}

static unsigned hook(uint8_t *w, unsigned slot, unsigned address, const CtRaceIo *io)
{
    (void)slot;
    switch (address) {
    case 0x388B:
        CtSeqVisual(io, w, CT_SEQ_VISUAL_CGRAM, address, 0);
        break;
    case 0x380B:
        CtSeqOamHigh3870(w);
        CtSeqVisual(io, w, CT_SEQ_VISUAL_HOOK, address, 0);
        store16(w + 0x0011, 0);
        store16(w + 0x0013, 0x0900);
        break;
    case 0x66DD: /* the offsets, BG3's and BG1's scrolls */
        CtSeqVisual(io, w, CT_SEQ_VISUAL_HOOK, address, 0);
        break;
    default:
        CtSeqFault(io, address, CT_SEQ_FAULT_VISUAL);
        break;
    }
    return address;
}

/* $7E:671F-6795: the blank BG1 rows, the script pages and their first
   pass. The VRAM copies themselves ($674A, $783C) are the display's. */
static int open_scripts(uint8_t *w, uint8_t operand, const CtRaceIo *io)
{
    unsigned x;
    for (x = 0; x < BLANK_MAP_BYTES; x += 2) {
        store16(w + BLANK_MAP + x, BLANK_ENTRY); /* $4370: $2134-5 = $0100 x 1 */
    }
    if (operand & ATTRACT_BIT) {
        store16(w + 0x0A20, 0x6898);
        store16(w + 0x0B20, 0x68A1);
    } else {
        store16(w + 0x0A20, 0x6902);
        store16(w + 0x0B20, 0x693A);
    }
    if (CtSeqScript(w, SCRIPT_PAGE_A, io, call) < 0) { /* JSR $3749 */
        return -1;
    }
    store16(w + 0x7841, 0); /* $783C's copy goes to VRAM $0000 */
    return 0;
}

/* $7E:679F-6843: the uploads, the attract's speeds and brightness, the
   colour records and the curtain's buffer. */
static int open_display(uint8_t *w, uint8_t operand, const CtRaceIo *io)
{
    unsigned y;
    w[0x003B]++;
    if (CtSeqVisual(io, w, CT_SEQ_VISUAL_SETUP, 0x671F, 0) < 0) {
        return -1;
    }
    w[0x003B] = 0; /* $783C: STZ $3B after the copy */
    w[0x7442] = 0x1C;
    if (CtSeqVisual(io, w, LAVOS_RISE_VISUAL_HDMA, 0x685E, 0) < 0) {
        return -1;
    }
    w[0x038C] = 0x0E;
    if (operand & ATTRACT_BIT) {
        w[0x6A5F] = 0x06;
        w[0x6A82] = 0x08;
        w[0x6AAB] = 0x08;
        w[0x038C] = 0x0F;
    }
    for (y = 0; y < COLOUR_RECORD_SPAN; y += COLOUR_RECORD_BYTES) {
        w[COLOUR_RECORDS + y] = 0; /* JSL FD:FFEE -> FD/E275 */
    }
    colour_records_6ACD(w, 0x50);
    w[0x0527] = w[0x0533] = 0;
    w[0x0528] = w[0x0534] = 0;
    w[0x0525] = w[0x0531] = 1;
    w[0x0523] = w[0x052F] = 1;
    CtSeqColourAnimations(w, io); /* JSL FD:FFF7 */
    w[0x0354] = 0x7E;
    store16(w + 0x0352, CURTAIN_EDGES);
    w[0x0351] = 0;
    w[0x4259] = 1;
    return CtSeqFailed(io) ? -1 : 0;
}

int lavos_rise_open(uint8_t *w, uint8_t operand, const CtRaceIo *io)
{
    if (!lavos_rise_has(operand) || CtSeqStageBegin(w, operand, io) < 0) {
        return -1;
    }
    if (open_scripts(w, operand, io) < 0) {
        return -1;
    }
    return open_display(w, operand, io);
}

int lavos_rise_prime(uint8_t *w, uint16_t joy, const CtRaceIo *io)
{
    int result;
    if (CtSeqVisual(io, w, CT_SEQ_VISUAL_CGRAM, 0x388B, 0) < 0) { /* 300D JSR $388B */
        return -1;
    }
    result = CtSeqStageNmiHooks(w, joy, io, hook, task); /* 3013 JSL C3/08D0 */
    if (result < 0 || result == 2) {
        return result;
    }
    store16(w + 0x0000, 0); /* 301E STZ $00 */
    store16(w + 0x0392, 0);
    return CtSeqFailed(io) ? -1 : 0;
}

/* The main loop's pass ($7E:3023 JSR $51D1) serves only the race's scaler
   requests at $1402 and $1410; entry 3 leaves $0100 there, so it is idle. */
int lavos_rise_frame(uint8_t *w, uint16_t joy, const CtRaceIo *io)
{
    int result = CtSeqStageNmiHooks(w, joy, io, hook, task);
    if (result != 2 && CtSeqStageSong(w, io) > 0) {
        w[0x0388] = 0;
    }
    return CtSeqFailed(io) ? -1 : result;
}
