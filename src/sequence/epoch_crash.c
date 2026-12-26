/* Original C3 entry6 handlers. BelthasarProject MIT reference, pinned
 * 9dcdf6261fa1b85ad282bfa82222350008633032; ROM instructions are authoritative.
 * Native tasks borrow the existing low64KiB arena, with no CPU/PPU emulator.
 */
#include "epoch_crash.h"
#include "byte_access.h"
/* -O2 here was measured: these run every NMI of the sequence. */
#pragma GCC optimize("O2")
#include "ending_sequence.h"
#include "sequence_math.h"
#include <string.h>

static int CtEntry6StageHas(uint8_t operand)
{
    return (operand & 0x1F) == 6 && !(operand & 0x40);
}

// $7E:32E2 -- the divide (M = 16, D = 0): $F0 = A, $F8 = $F2 - 1, $F4 = 0; eight steps that shift
// $F0's top into A (`ROL $F0 / ROL A`) and eight that shift zeros (`ASL A`), each `SBC $F8 / BCS /
// ADC $F2 / CLC` and the carry into the quotient `ROL $F4`. Returns A (what is left); $F4 holds the
// quotient.
static unsigned entry6Div(uint8_t *w, unsigned a)
{
    bank_store16(w, 0x00F0, a);                          // 32E2 STA $F0
    bank_store16(w, 0x00F8, bank_load16(w, 0x00F2) - 1); // 32E4 LDA $F2 / DEC A / STA $F8
    a = 0;
    bank_store16(w, 0x00F4, 0); // 32E9 LDA #0000 / STA $F4
    int c = 0;                  // (the entry carry goes into $F0's bit 0 only)
    for (int k = 0; k < 16; k++) {
        if (k < 8) {
            unsigned f0 = bank_load16(w, 0x00F0), nc = f0 >> 15; // ROL $F0
            bank_store16(w, 0x00F0, ((f0 << 1) | (unsigned)c) & 0xFFFF);
            c = (int)nc;
            nc = a >> 15;
            a = ((a << 1) | (unsigned)c) & 0xFFFF;
            c = (int)nc; // ROL A
        } else {
            c = (int)(a >> 15);
            a = (a << 1) & 0xFFFF;
        } // ASL A
        unsigned d = bank_load16(w, 0x00F8), t = a - d - (unsigned)(1 - c); // SBC $F8
        c = (a + 0x10000u - d - (unsigned)(1 - c)) > 0xFFFF;
        a = t & 0xFFFF;
        if (!c) {
            a = (a + bank_load16(w, 0x00F2)) & 0xFFFF;
            c = 0;
        } // BCS / ADC $F2 (C clear: no carry in) / CLC
        bank_store16(w, 0x00F4,
                     ((bank_load16(w, 0x00F4) << 1) | (unsigned)c) &
                         0xFFFF); // ROL $F4 (the carry out of $F4 is dropped)
    }
    return a;
}

// $7E:8205 (M = 16, D = 0): `$F2 = $0027 = page B's r0`, $32E2 of 0400 by it; `$17 = $0B04 - $F4`
// (SEC / SBC), `$0B38 = $F4 + 3 + the SBC's carry`, `$15 = $0B02 + 4 + that ADC's carry`; the
// Epoch's sprite (`$82B0` = 09, or 05 from $0027 >= 80, then C3/0D5E: the picture's).
static void entry6Epoch8205(uint8_t *w, const CtRaceIo *io)
{
    (void)io;
    bank_store16(w, 0x00F2, bank_load16(w, 0x0B00));
    bank_store16(w, 0x0027, bank_load16(w, 0x0B00)); // 8205-820A
    entry6Div(w, 0x0400);                            // 820D LDA #0400 / JSR $32E2
    unsigned b4 = bank_load16(w, 0x0B04), f4 = bank_load16(w, 0x00F4);
    int c = b4 >= f4; // 8213 LDA $0B04 / SEC / SBC $F4
    bank_store16(w, 0x0017, b4 - f4);
    unsigned t = f4 + 3 + (unsigned)c; // 821B LDA $F4 / ADC #0003 / STA $0B38
    bank_store16(w, 0x0B38, t);
    c = t > 0xFFFF;
    bank_store16(w, 0x0015,
                 bank_load16(w, 0x0B02) + 4 + (unsigned)c); // 8223 LDA $0B02 / ADC #0004 / STA $15
    w[0x82B0] = (w[0x0027] >= 0x80) ? 0x05 : 0x09;          // 822D-823C (8-bit)
    epoch_crash_oam_list(w, 0x82B0); // 8242 LDA #82B0 / JSL C3/0D5E: the Epoch (the picture's)
}

// $7E:7F12 / $7F35 (D = $0A00, M = 16, the carry clear: the dispatcher's `CPX #0020`): page A's r1
// (r2) += r8, kept in 0..3FF -- `CMP #0400 / BMI`: else `SBC #0400` (the CMP's carry set); `CMP
// #0000 / BPL`: else `ADC #0400` with the CMP's carry set, i.e. + 0401 -- then r3 = r1 + 80 (`CLC /
// ADC`), r4 = r2 - 81 (`CLC / SBC #0080`).
static unsigned entry6Wrap(unsigned a)
{
    if (!((a - 0x0400) & 0x8000)) {
        return (a - 0x0400) & 0xFFFF; // 7F1A CMP #0400 / BMI / SBC #0400
    }
    if (!(a & 0x8000)) {
        return a; // 7F24 CMP #0000 / BPL
    }
    return (a + 0x0401) & 0xFFFF; // 7F29 ADC #0400 (C = 1)
}

static void entry6DiveA(uint8_t *w, int r2)
{
    if (!r2) {
        unsigned a = entry6Wrap((bank_load16(w, 0x0A02) + bank_load16(w, 0x0A10)) &
                                0xFFFF); // 7F16 LDA $02 / ADC $10
        bank_store16(w, 0x0A02, a);
        bank_store16(w, 0x0A06, a + 0x0080); // 7F2C STA $02 / CLC / ADC #0080 / STA $06
    } else {
        unsigned a = entry6Wrap((bank_load16(w, 0x0A04) + bank_load16(w, 0x0A10)) &
                                0xFFFF); // 7F39 LDA $04 / ADC $10
        bank_store16(w, 0x0A04, a);
        bank_store16(w, 0x0A08, a - 0x0081); // 7F4F STA $04 / CLC / SBC #0080 / STA $08
    }
}

// $7E:82D1 (D = $0A00): page A's r0 / r5 / r7 against their last copies $0A30 / $0A32 / $0A34; from
// the first that changed, the copies are taken and $357B runs: the mode-7 matrix (the picture's),
// and at 35FC `JSR ($35FD)` -- an operand the hooks rewrite: $8042 while the Epoch dives ($7A35),
// $801F after the turn ($79F8). $8042's logic (still D = $0A00): `$0044` + 1 (16-bit) and, when it
// is odd, `INC $0E` -- page A's r7, which the next frame's compare sees changed: the matrix is
// redrawn every frame of the dive. (Its tables, $3634 / $3637, and $801F's are the picture's.)
static void entry6Copies(uint8_t *w, const CtRaceIo *io)
{
    if (bank_load16(w, 0x0A00) !=
        bank_load16(w, 0x0A30)) { // 82D5 LDA $00 / CMP $30 / BNE -> 82E8 STA $30
        bank_store16(w, 0x0A30, bank_load16(w, 0x0A00));
        bank_store16(w, 0x0A32, bank_load16(w, 0x0A0A));
        bank_store16(w, 0x0A34, bank_load16(w, 0x0A0E));
    } else if (bank_load16(w, 0x0A0A) !=
               bank_load16(w, 0x0A32)) { // 82DB LDA $0A / CMP $32 / BNE -> 82EC
        bank_store16(w, 0x0A32, bank_load16(w, 0x0A0A));
        bank_store16(w, 0x0A34, bank_load16(w, 0x0A0E));
    } else if (bank_load16(w, 0x0A0E) !=
               bank_load16(w, 0x0A34)) { // 82E1 LDA $0E / CMP $34 / BNE -> 82F0
        bank_store16(w, 0x0A34, bank_load16(w, 0x0A0E));
    } else {
        return; // 82E7 RTS
    }
    epoch_crash_matrix(w, io);
    CtSeqVisual(io, w, CT_EPOCH_MATRIX, 0x82F0, 0); // the HDMA matrix tables are new
}

// $7E:7EE8 / $7ED1 -- the task list replaced: `MVN $7E,$D2` 32 bytes from $D2:0000 into $0920, then
// 12 ($7EDC) or 10
// ($7EC7) bytes of the overlay's own table over it.
static void entry6Tasks(uint8_t *w, unsigned tbl, unsigned n, const CtRaceIo *io)
{
    {
        const uint8_t *z = CtSeqRomPtr(io, 0x120000, 0x20); // 7EF8-7F01 ($D2:0000: a table)
        if (z) {
            memcpy(w + 0x0920, z, 0x20);
        }
    }
    memmove(w + 0x0920, w + tbl, n); // 7EEB-7EF4 / 7ED4-7EDA
}

// The scripts' `F0` calls.
static int entry6Call(uint8_t *w, unsigned page, unsigned tgt, const CtRaceIo *io)
{
    (void)page;
    switch (tgt) {
    case 0x7EE8:
        entry6Tasks(w, 0x7EDC, 0x0C, io);
        return 0;
    case 0x7ED1:
        entry6Tasks(w, 0x7EC7, 0x0A, io);
        return 0;
    case 0x82F5: // palette record 0, then one pass of the service
        w[0x0520] = 0x40;
        bank_store16(w, 0x0521, 0x2020);
        bank_store16(w, 0x0523, 0x0001);
        bank_store16(w, 0x0525, 0x0001);
        bank_store16(w, 0x0527, 0x00FF);
        CtSeqPaletteService(w, io, page);
        return 0; // 82FB-8315, 8319 JSR $37FA
    case 0x831F:  // records 0 and 1, then the service
        w[0x0520] = 0x40;
        w[0x052C] = 0x40;
        bank_store16(w, 0x0521, 0x4080);
        bank_store16(w, 0x052D, 0x3050);
        bank_store16(w, 0x0523, 0x0008);
        bank_store16(w, 0x052F, 0x0008);
        bank_store16(w, 0x0525, 0x0001);
        bank_store16(w, 0x0531, 0x0001);
        bank_store16(w, 0x0527, 0xFF00);
        bank_store16(w, 0x0533, 0xFF00); // 8325-8351
        CtSeqPaletteService(w, io, page);
        return 0; // 8355 JSR $37FA
    }
    return -1;
}

// The vblank hooks that reset page A ($7A35 when the dive starts, $79F8 when it turns), each
// leaving the list ($39DE); the others are the picture's.
static unsigned entry6Hook(uint8_t *w, unsigned slot, unsigned h, const CtRaceIo *io)
{
    (void)slot;
    if (h == 0x380B) {
        CtSeqOamHigh3870(w);
        CtSeqVisual(io, w, CT_EPOCH_HOOK, h, slot);
        bank_store16(w, 0x11, 0);
        bank_store16(w, 0x13, 0x900);
        return h;
    }
    if (h == 0x3843) {
        CtSeqVisual(io, w, CT_EPOCH_HOOK, h, slot);
        memset(w + 0x700, 0xE0, 512);
        return h;
    }
    if (h == 0x388B) {
        CtSeqVisual(io, w, CT_SEQ_VISUAL_CGRAM, h, slot);
        return h;
    }
    CtSeqVisual(io, w, CT_EPOCH_HOOK, h, slot);
    switch (h) {
    case 0x7F58: {
        w[0x7C5A] = (uint8_t)(255 - w[0x46]);
        unsigned value = w[0x46], borrow = value < 0xA7;
        w[0x7C44] = w[0x7C52] = w[0x7C36] = (uint8_t)(value - 0xA7);
        bank_store16(w, 0x7C58, 0x100 - bank_load16(w, 0xB02) - borrow);
        return h;
    }
    case 0x7A35:
        bank_store16(w, 0x35FD, 0x8042);
        bank_store16(w, 0x0A00, 0x0080); // 7A37-7A41 (then the PPU and $36CC: the picture's)
        w[0x038C] = 0x3F;                // 7A60
        return 0;                        // 7A65 JMP $39DE
    case 0x79F8:
        bank_store16(w, 0x0A00, 0x00FF);
        bank_store16(w, 0x0A04, 0x0000);
        bank_store16(w, 0x0A08, 0x0070); // 79FA-7A09
        bank_store16(w, 0x3634, bank_load16(w, 0x368D));
        bank_store16(w, 0x35FD, 0x801F); // 7A0C-7A17
        w[0x038C] = 0x1F;                // 7A2D
        return 0;                        // 7A32 JMP $39DE
    }
    return h;
}

static unsigned entry6Task(uint8_t *w, unsigned slot, unsigned t, const CtRaceIo *io)
{
    switch (t) {
    case 0x3749:
        CtSeqScript(w, 0x0A00, io, entry6Call);
        return t;
    case 0x3754:
        CtSeqScript(w, 0x0B00, io, entry6Call);
        return t;
    case 0x347A:
    case 0x3495:
    case 0x34E3:
        return CtSeqTaskFade(w, slot, t, io);
    case 0x37FA:
        CtSeqPaletteService(w, io, 0);
        return t;
    case 0x7F12:
        entry6DiveA(w, 0);
        return t;
    case 0x7F35:
        entry6DiveA(w, 1);
        return t;
    case 0x8205:
        entry6Epoch8205(w, io);
        return t;
    case 0x7FC4:
        bank_store16(w, 0x0B0C, bank_load16(w, 0x0B38));
        return t; // 7FC4 LDA $0B38 / STA $0B0C
    case 0x81F1:
        bank_store16(w, 0x0A04, bank_load16(w, 0x0A04) + 3);
        return t; // 81F1 LDA $0A04 / ADC #0003 (C clear)
    case 0x81FB:
        bank_store16(w, 0x0A08, bank_load16(w, 0x0A08) + 0xFFFD);
        return t; // 81FB LDA $0A08 / ADC #FFFD
    case 0x82D1:
        entry6Copies(w, io);
        return t;
    default: // 7F7D 7FCB 8079 835B 7BF2: the picture's
        if (!epoch_crash_picture_task(w, slot, t, io)) {
            CtSeqFault(io, t, CT_SEQ_FAULT_TASK);
        }
        return t;
    }
}

// $7E:7A68 (7976 JSR) -- the setup's WRAM before its VRAM packets: the scaler's previous end,
// C3/0077's table address, the lightning's countdown and list, and three tables the tasks and HDMA
// read. Its VRAM part (from 7AD8) is the picture's.
static void entry6Tables(uint8_t *w, const CtRaceIo *io)
{
    enum { RAMP_LINES = 0x20, SLOPE_LINES = 0xE0 };

    bank_store16(w, 0x0037, 0x0A00); // 7A68 LDX #0A00 / STX $37
    bank_store16(w, 0x0356, 0xE060);
    w[0x0358] = 0x7E; // 7A6D C3/0077 writes its circle at $7E:E060
    bank_store16(w, 0x004C, 0x0001);
    bank_store16(w, 0x004E, 0x84F6); // 7A7C (D = 0) STX $4C / STX $4E
    for (unsigned i = 0; i < SLOPE_LINES;
         i++) { // 7A8E $2180 at $7E:E260: $FF - (C0:F900,X >> 1), X += 3
        w[0xE260 + i] = (uint8_t)(0xFF - (CtSeqRomByte(io, 0xF900 + i * 3) >> 1));
    }
    for (unsigned i = 0; i < RAMP_LINES;
         i++) { // 7AB0 (D = $2100) $E000: E0 up; 7AC6 $E030: 00 down
        w[0xE000 + i] = (uint8_t)(0xE0 + i);
        w[0xE030 + i] = (uint8_t)(0x100 - i);
    }
}

int epoch_crash_open(uint8_t *w, const CtRaceIo *io)
{
    const uint8_t operand = 0x26;
    if (!CtEntry6StageHas(operand)) {
        return -1;
    }
    if (CtSeqStageBegin(w, operand, io) < 0) {
        return -1;
    }

    // $7E:78DD -- the setup. Its VRAM packets, the CGRAM and mode-7 tables, C3/09E9's buffers and
    // the PPU are the picture's; what the logic reads, in order:
    if (CtSeqVisual(io, w, CT_EPOCH_SETUP_A, 0x78DD, 0) < 0) {
        return -1; // 78DD-79A1 (around FD/FFEE: no overlap)
    }
    for (unsigned y = 0; y < 0x90; y += 0x0C) {
        w[0x0520 + y] = 0; // 7972 JSL $FD:FFEE -> FD/E275
    }
    entry6Tables(w, io); // 7976 JSR $7A68
    if (CtSeqFailed(io)) {
        return -1;
    }
    bank_store16(w, 0x0A20, 0x7C73); // 79A3
    if (CtSeqScript(w, 0x0A00, io, entry6Call) < 0) {
        return -1; // 79AA JSR $3749 -- page A runs once in the setup
    }
    bank_store16(w, 0x0B20, 0x7CF3); // 79AE
    bank_store16(w, 0x3024, 0x8278); // 79B4 the main thread's call (the picture's tables)
    bank_store16(w, 0x0046, 0x00A8);
    bank_store16(w, 0x0B0A, 0x00A8);                     // 79BB-79C1
    bank_store16(w, 0x0021, bank_load16(w, 0x0021) + 1); // 79C4 TCD (D = 0) / 79C8 INC $21
    entry6Epoch8205(w, io);                              // 79CA JSR $8205
    // (79CD JSR $8278: `LDA $21 / BNE -> RTS`; then the PPU)
    if (CtSeqVisual(io, w, CT_EPOCH_SETUP_B, 0x79D0, 0) < 0) {
        return -1;
    }
    CtSeqVisual(io, w, CT_SEQ_VISUAL_CGRAM, 0x388B, 0); // 79D0-79F7, then 300D JSR $388B
    // $7E:300D .. 301E: $388B, $31B0, then JSL C3/08D0 waits for the first NMI. $08 is still 0 when
    // the setup's video frame ends, so that NMI, STZ $00 / STZ $0392 (both already 0) and the main
    // loop's first pass at 3023 are the first epoch_crash_frame.
    return 0;
}

int epoch_crash_frame(uint8_t *w, uint16_t joy, const CtRaceIo *io)
{
    int st = CtSeqStageNmiHooks(w, joy, io, entry6Hook, entry6Task);
    if (st != 2) {
        (void)CtSeqStageSong(w, io);
    }
    if (st != 2) {
        CtSeqVisual(io, w, CT_EPOCH_THREAD, 0x8278, 0); // the main loop's pass after the NMI
    }
    return st;
}
