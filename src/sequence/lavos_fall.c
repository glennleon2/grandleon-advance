/* FF24, original C3/entry4. Native arithmetic and original overlay scripts.
 * Reference: MIT BelthasarProject seq_entry4.c, pinned revision
 * 9dcdf6261fa1b85ad282bfa82222350008633032 (third_party/belthasar/LICENSE).
 * Source instruction handlers: 53BB, 5640/564D, 56A9, 56EB, 579B, 5855.
 * All state belongs to the host's existing frozen field arena.
 */
#include "lavos_fall.h"
#include "byte_access.h"
#include "ending_sequence.h"
#include "sequence_math.h"
#include <string.h>
#pragma GCC optimize("O2")

static uint8_t random_byte(uint8_t *w, uint8_t a, int *c, unsigned x, const CtRaceIo *io)
{
    if (io->seed) {
        return io->seed(io->ctx, w, a, c, x);
    }
    return CtSeqRng02DD8(w, a, c, x);
}

static unsigned div16(unsigned n, unsigned d)
{
    return sequence_div16x8(n, d);
}

static uint8_t starAxis(uint8_t v, uint8_t depth, unsigned centre, int *c)
{
    unsigned n = (unsigned)v << 8; // REP / XBA / AND #FF00
    if (n & 0x8000) {
        n = ((n ^ 0xFFFF) + 1) & 0xFFFF; // BPL / EOR #FFFF / INC A
    }
    uint8_t q =
        (uint8_t)(div16(n, depth) & 0xFF) >> 1; // STA $4204 / $44 -> $4206 / LDA $4214 / LSR A
    if (v & 0x80) {
        q = (uint8_t)((q ^ 0xFF) + 1); // PLP / BPL / EOR #FF / INC A
    }
    unsigned t = q + centre + *c; // ADC #80 / ADC #70
    *c = t > 0xFF;
    return (uint8_t)t;
}

static __attribute__((section(".fast_lavos"), target("arm"), noinline)) void
stars(uint8_t *w, unsigned slot, int c, const CtRaceIo *io)
{
    unsigned y = load16(w + 0x0011); // 579D LDY $11
    for (unsigned guard = 0; guard < 0x4000; guard++) {
        uint8_t a = w[0x0B00];              // 579F LDA $0B00
        unsigned t = a + w[0x0E00 + y] + c; // 57A4 / 57AD ADC $0E00,Y
        int respawn;
        if (!(a & 0x80)) { // 57A2 BMI
            a = (uint8_t)t;
            c = a >= 0x7F;
            respawn = !(((a - 0x7F) & 0x80)); // 57A7 CMP #7F / BMI -> 57C0
        } else {
            a = (uint8_t)t;
            c = t > 0xFF;
            respawn = (a & 0x80) != 0; // 57B0 BPL -> 57C0
        }
        if (respawn) { // 57B2 PHA
            uint8_t r = random_byte(w, a, &c, slot, io);
            w[0x0C00 + y] = r; // 57B3 JSR $3443 / STA $0C00,Y
            r = random_byte(w, r, &c, slot, io);
            w[0x0C01 + y] = r; // 57B9 JSR $3443 / STA $0C01,Y
        } // 57BF PLA
        a &= 0x7F;
        w[0x0E00 + y] = a; // 57C0 AND #7F / STA $0E00,Y
        t = a + 0x80 + c;
        uint8_t depth = (uint8_t)t;
        c = t > 0xFF;      // 57C5 ADC #80
        w[0x0044] = depth; // 57C7 STA $44
        t = w[0x0B02] + w[0x0C00 + y] + c;
        w[0x0C00 + y] = (uint8_t)t;
        c = t > 0xFF; // 57C9 LDA $0B02 / ADC $0C00,Y
        t = w[0x0B04] + w[0x0C01 + y] + c;
        w[0x0C01 + y] = (uint8_t)t;
        c = t > 0xFF; // 57D2 LDA $0B04 / ADC $0C01,Y
        w[0x0702 + y] =
            (uint8_t)(0x60 + ((depth >> 3) & 0x0F)); // 57F0 LDA $44 / LSR x3 / AND #0F / ADC #60
        w[0x0700 + y] = starAxis(w[0x0C00 + y], depth, 0x80, &c); // 57DB .. 580C
        int c2 = c; // 5812 PHP (the carry of 580A's ADC)
        int far = w[0x582E] == 0x30 &&
                  ((w[0x0702 + y] - 0x68) & 0x80); // 5829 CMP #68 / 582E BMI (or BRA)
        w[0x0703 + y] = far ? 0x32 : 0x02;         // 5830 / 5834 / 5836 STA $0703,Y
        w[0x0701 + y] = starAxis(w[0x0C01 + y], depth, 0x70, &c2); // 5839 .. 5845
        c = c2;
        y = (y + 4) & 0xFFFF; // 5848 INY x4
        c = y >= 0x0200;      // 584C CPY #0200 / BEQ -> RTS
        if (y == 0x0200) {
            break;
        }
    }
}

static int call(uint8_t *w, unsigned page, unsigned target, const CtRaceIo *io)
{
    (void)page;
    if (target == 0x5640) {
        store16(w + 0x582E, 0x0080);
        store16(w + 0xA20, 0x5604);
        return 0;
    }
    if (target == 0x564D) {
        store16(w + 0xA20, 0x5635);
        return 0;
    }
    CtSeqFault(io, target, CT_SEQ_FAULT_CALL);
    return -1;
}

/* C3/0D5E: count includes its terminating decrement, 16x16 OBJ pieces.
   The raw original 56FD list supplies tiles, palette, positions and order. */
static void planet(uint8_t *w)
{
    unsigned y = load16(w + 0x11), p = load16(w + 0x13), at = 0x56FE;
    store16(w + 0x15, 0);
    store16(w + 0x17, 0x70);
    for (unsigned n = 1; n < w[0x56FD]; n++, at += 4) {
        if (y >= 512) {
            break;
        }
        w[0x702 + y] = w[at];
        w[0x703 + y] = w[at + 1];
        unsigned x = w[at + 2] + load16(w + 0x15);
        if ((int16_t)(x - 256) >= 0) {
            x = 0x9801;
        }
        store16(w + 0x700 + y, x);
        w[p] = (uint8_t)((w[p] >> 2) | 0x80 | ((x >> 8 & 1) << 6));
        w[0x701 + y] = (uint8_t)(w[at + 3] + w[0x17]);
        y += 4;
        if (!(y & 15)) {
            ++p;
        }
    }
    store16(w + 0x11, y);
    store16(w + 0x13, p);
    w[0x19] = 0;
}

static unsigned task(uint8_t *w, unsigned slot, unsigned address, const CtRaceIo *io)
{
    switch (address) {
    case 0x3749:
        CtSeqScript(w, 0xA00, io, call);
        break;
    case 0x3754:
        CtSeqScript(w, 0xB00, io, call);
        break;
    case 0x347A:
    case 0x3495:
    case 0x34E3:
        return CtSeqTaskFade(w, slot, address, io);
    case 0x579B:
        stars(w, slot, 0, io);
        break;
    case 0x56A9:
        store16(w + 0xA0A, load16(w + 0xA0A) + 0x16);
        CtSeqMatrix56B4(w, io);
        break;
    case 0x5855:
        store16(w + 0xB02, CtSeqSine(io, load16(w + 0xB0A)) >> 5);
        store16(w + 0xB00, CtSeqSine(io, load16(w + 0xB0A) + 0x100) >> 5);
        break;
    case 0x55F9:
        store16(w + 0xB0A, load16(w + 0xB0A) + 2);
        break;
    case 0x56EB:
        planet(w);
        break;
    default:
        CtSeqFault(io, address, CT_SEQ_FAULT_TASK);
        break;
    }
    return address;
}

static unsigned hook(uint8_t *w, unsigned slot, unsigned address, const CtRaceIo *io)
{
    (void)slot;
    if (address == 0x380B) {
        CtSeqOamHigh3870(w);
        CtSeqVisual(io, w, CT_SEQ_VISUAL_HOOK, address, 0);
        store16(w + 0x11, 0);
        store16(w + 0x13, 0x900);
    } else if (address == 0x5654) {
        CtSeqVisual(io, w, CT_SEQ_VISUAL_HOOK, address, 0);
    } else {
        CtSeqFault(io, address, CT_SEQ_FAULT_VISUAL);
    }
    return address;
}

int lavos_fall_open(uint8_t *w, const CtRaceIo *io)
{
    /* FF24 needs two original data spans, not the overlay's executable bytes.
       Native C implements the handlers; the original scripts/list remain data. */
    if (!io->overlay || io->overlay_size != CT_SEQ_OVERLAY_SIZE) {
        return -1;
    }
    memcpy(w + 0x552A, io->overlay + 0x252A, 0x13A);
    memcpy(w + 0x56FD, io->overlay + 0x26FD, 0x71);
    w[0x582E] = io->overlay[0x282E];
    w[0x384] = 0x24;
    memset(w, 0, 256);
    memset(w + 0x900, 0, 0x1500);
    memset(w + 0x700, 0xE0, 512);
    static const uint16_t zero[] = {0x380, 0x381, 0x390, 0x392, 0x394, 0x391, 0x393,
                                    0x395, 0x396, 0x388, 0x38D, 0x38C, 0x366};
    for (unsigned i = 0; i < sizeof(zero) / sizeof(zero[0]); i++) {
        w[zero[i]] = 0;
    }
    store16(w + 0x13, 0x900);
    if (CtSeqVisual(io, w, CT_SEQ_VISUAL_SETUP, 0x53BB, 0) < 0) {
        return -1;
    }
    w[0xF0] = 0x40;
    w[0xF1] = 0;
    w[0xF2] = 0x18;
    store16(w + 0xA20, 0x552A);
    store16(w + 0xB20, 0x5568);
    if (CtSeqScript(w, 0xA00, io, call) < 0) {
        return -1;
    }
    uint8_t a = w[0xA20];
    int c = 0;
    for (unsigned x = 0; x < 512; x += 4) {
        a = random_byte(w, a, &c, x, io);
        w[0xC00 + x] = a;
        a = random_byte(w, a, &c, x, io);
        w[0xC01 + x] = a;
        a = random_byte(w, a, &c, x, io);
        a &= 127;
        w[0xE00 + x] = a;
        store16(w + 0xF2, x);
        c = 0;
    }
    store16(w + 0x38E, 0x0606);
    return CtSeqVisual(io, w, CT_SEQ_VISUAL_CGRAM, 0x388B, 0);
}

int lavos_fall_frame(uint8_t *w, uint16_t joy, const CtRaceIo *io)
{
    int result = CtSeqStageNmiHooks(w, joy, io, hook, task);
    if (result != 2 && CtSeqStageSong(w, io) > 0) {
        w[0x388] = 0;
    }
    return result;
}
