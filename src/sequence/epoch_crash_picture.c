/* C3 entry6 picture arithmetic; MIT BelthasarProject reference at
 * 9dcdf6261fa1b85ad282bfa82222350008633032, checked against original ROM.
 * Native game functions only; GPU presentation is supplied by the GBA host.
 */
#include "epoch_crash.h"
#include "byte_access.h"
/* -O2 here was measured: these run every NMI of the sequence. */
#pragma GCC optimize("O2")
#include "ending_sequence.h"
#include "sequence_math.h"
#include <stddef.h>

static unsigned lo(unsigned a)
{
    return a & 0x1FFF;
}

typedef struct {
    const CtRaceIo *io;
    uint8_t *w;
    unsigned a;
    int c;
    unsigned x;
    int dbr7e;
} Cpu6; // A (16 bits), the carry, X,

//   the data bank $7E (else $00)
static inline __attribute__((always_inline)) unsigned adc16(Cpu6 *k, unsigned a, unsigned v)
{
    unsigned s = (a & 0xFFFF) + (v & 0xFFFF) + (unsigned)k->c;
    k->c = s > 0xFFFF;
    return s & 0xFFFF;
}

static inline __attribute__((always_inline)) unsigned sbc16(Cpu6 *k, unsigned a, unsigned v)
{
    int s = (int)(a & 0xFFFF) - (int)(v & 0xFFFF) - (1 - k->c);
    k->c = s >= 0;
    return (unsigned)s & 0xFFFF;
}

// $7E:3443 -> C3/02DD WITH A 16 BITS WIDE: every operand a word. `CMP $2137` reads the latch (the
// CPU's open bus: the operand's last byte, $21) and $2138 (OAM data at the OAM address -- the
// compositor's, which the read advances); `ADC $213C` the rule's virtual beam ($0351, then $213D's
// 0); `SBC $213D` its 0 and $213E (STAT77: 1, the PPU1 open bus' bit 4, last frame's range / time
// over). The carry threaded as the 8-bit routine's (seq_entry4.c rng02DD). ⚠ ITS OPERANDS ARE
// ABSOLUTE, IN THE CALLER's DATA BANK: under $7E (a task that did `PHK / PLB`, as $8079) `$2137`,
// `$213C`,
// `$213D` are WRAM's bytes $7E:2137.., not the PPU's -- the beam, the latch and OAM untouched.
static unsigned rngW(Cpu6 *k, unsigned adr, int word)
{
    return word ? bank_load16(k->w, adr) : k->w[adr & 0xFFFF];
}

static void rng16(Cpu6 *k)
{
    uint8_t *w = k->w;
    unsigned a = k->a;
    if (!k->dbr7e) {
        if (!k->io || !k->io->seed16) {
            CtSeqFault(k->io, 0x3443, CT_SEQ_FAULT_RESOURCE);
            return;
        }
        k->a = k->io->seed16(k->io->ctx, w, a, &k->c, k->x);
        bank_store16(w, 0x386, k->a);
        return;
    }
    int nc = (int)((a >> 15) & 1);
    a = ((a << 1) | (unsigned)k->c) & 0xFFFF;
    k->c = nc; // 02DD ROL A
    a = adc16(k, a, bank_load16(w, 0x0386));
    bank_store16(w, 0x0386, a); // ADC $0386 / STA $0386
    a = k->x & 0xFFFF;          // TXA
    a = adc16(k, a, bank_load16(w, 0x0386));
    a = adc16(k, a, bank_load16(w, 0x0008));
    {
        unsigned v = rngW(k, 0x2137, 1);
        k->c = a >= v;
    } // CMP $2137
    a = adc16(k, a, rngW(k, 0x213C, 1)); // ADC $213C
    a = sbc16(k, a, rngW(k, 0x213D, 1)); // SBC $213D
    a = adc16(k, a, bank_load16(w, 0x0386));
    a = adc16(k, a, bank_load16(w, 0x00F0));
    a ^= bank_load16(w, 0x00F2);
    a = adc16(k, a, bank_load16(w, 0x00F4));
    a = sbc16(k, a, rngW(k, 0x213D, 1)); // SBC $213D
    bank_store16(w, 0x0386, a);
    k->a = a;
}

// The same with an 8-bit A (`$7E:3443` from 8-bit code), in the data bank $7E: the three reads are
// WRAM's bytes.
static uint8_t rng8w(Cpu6 *k, uint8_t a)
{
    uint8_t *w = k->w;
    unsigned t;
    int nc = a >> 7;
    a = (uint8_t)((a << 1) | k->c);
    k->c = nc; // ROL A
    t = a + w[0x0386] + (unsigned)k->c;
    a = (uint8_t)t;
    k->c = t > 0xFF;
    w[0x0386] = a;
    a = (uint8_t)k->x; // TXA
    t = a + w[0x0386] + (unsigned)k->c;
    a = (uint8_t)t;
    k->c = t > 0xFF;
    t = a + w[0x0008] + (unsigned)k->c;
    a = (uint8_t)t;
    k->c = t > 0xFF;
    k->c = a >= w[0x2137]; // CMP $2137 (WRAM)
    t = a + w[0x213C] + (unsigned)k->c;
    a = (uint8_t)t;
    k->c = t > 0xFF;
    {
        int s = (int)a - w[0x213D] - (1 - k->c);
        k->c = s >= 0;
        a = (uint8_t)s;
    }
    t = a + w[0x0386] + (unsigned)k->c;
    a = (uint8_t)t;
    k->c = t > 0xFF;
    t = a + w[0x00F0] + (unsigned)k->c;
    a = (uint8_t)t;
    k->c = t > 0xFF;
    a ^= w[0x00F2];
    t = a + w[0x00F4] + (unsigned)k->c;
    a = (uint8_t)t;
    k->c = t > 0xFF;
    {
        int s = (int)a - w[0x213D] - (1 - k->c);
        k->c = s >= 0;
        a = (uint8_t)s;
    }
    w[0x0386] = a;
    return a;
}

// $7E:3A97 -- A LIST OF SPRITES through WMDATA from $7E:A: a count n + 1, then n x (tile, attr --
// its bit 4 the size, cleared in OAM --, x, y), x and y signed bytes added to the words `$15` /
// `$17`. x < 0: its low byte and bit 8 set in the high table; x from $100: the y byte skipped and y
// = $E0 (x's byte not written); y negative or from $E0: $E0. A and the carry it leaves are the next
// caller's (A = the last word's high byte : the OAM index's low nibble).
/* In FF26's IWRAM work bank (PLATFORM_WORK_EPOCH): three lists a frame. */
__attribute__((section(".work_epoch.text"), target("arm"), noinline)) static void
draw3A97(Cpu6 *k, unsigned list)
{
    uint8_t *w = k->w;
    unsigned wm = list, y = bank_load16(w, 0x11);
    uint8_t n = w[wm++ & 0xFFFF];
    w[0x19] = n;
    unsigned hi = 0x00, lo = n; // 3A9C LDA #007E (B = 0), LDA $2180
    for (;;) {
        if (--w[0x19] == 0) {
            break; // 3AA9 DEC $19 / BEQ
        }
        w[(0x0702 + y) & 0x1FFF] = w[wm++ & 0xFFFF];
        uint8_t attr = w[wm++ & 0xFFFF];
        w[0x0A] = attr;
        w[(0x0703 + y) & 0x1FFF] = attr & 0xEF;
        uint8_t xb = w[wm++ & 0xFFFF];
        unsigned v = (xb & 0x80) ? (0xFF00u | xb) : xb; // ORA #FF00 / BIT #0080 / AND #00FF
        k->c = 0;
        v = adc16(k, v, bank_load16(w, 0x15)); // CLC / ADC $15
        unsigned p = bank_load16(w, 0x13) & 0x1FFF;
        uint8_t h = w[p];
        if (v & 0x8000) { // 3AD0 BMI: off the left edge, bit 8 set
            w[(0x0700 + y) & 0x1FFF] = (uint8_t)v;
            if (attr & 0x10) {
                h = (uint8_t)((h >> 1) | 0x80);
                h = (uint8_t)((h >> 1) | 0x80);
                k->c = 1;
            } // SEC / ROR / SEC / ROR
            else {
                h = (uint8_t)((h >> 1) | 0x80);
                k->c = h & 1;
                h >>= 1;
            } // SEC / ROR / LSR
        } else {
            k->c = v >= 0x0100;             // 3AD2 CMP #0100 / BPL
            if (!((v - 0x0100) & 0x8000)) { // 3B39: off the right edge
                k->c = (h >> 1) & 1;
                w[p] = (uint8_t)(h >> 2); // LSR / LSR
                wm++;                     // 3B41 LDA $2180 (the y byte)
                w[(0x0701 + y) & 0x1FFF] = 0xE0;
                hi = (v >> 8) & 0xFF; // 3B44 LDA #E0 -> 3B28
                y = (y + 4) & 0xFFFF;
                lo = y & 0x0F;
                if (!(y & 0x0F)) {
                    w[0x13]++;
                }
                continue;
            }
            w[(0x0700 + y) & 0x1FFF] = (uint8_t)v;
            if (attr & 0x10) {
                h >>= 1;
                k->c = h & 1;
                h = (uint8_t)((h >> 1) | 0x80);
            } // LSR / SEC / ROR
            else {
                k->c = (h >> 1) & 1;
                h >>= 2;
            } // LSR / LSR
        }
        w[p] = h; // 3B07 STA ($13)
        uint8_t yb = w[wm++ & 0xFFFF];
        unsigned u = (yb & 0x80) ? (0xFF00u | yb) : yb;
        k->c = 0;
        u = adc16(k, u, bank_load16(w, 0x17)); // 3B19 CLC / ADC $17
        if (u & 0x8000) {
            u = 0x00E0; // 3B1C BMI -> LDA #00E0
        } else {
            k->c = u >= 0x00E0;
            if (!((u - 0x00E0) & 0x8000)) {
                u = 0x00E0;
            }
        } // 3B1E CMP #00E0 / BMI
        w[(0x0701 + y) & 0x1FFF] = (uint8_t)u;
        hi = (u >> 8) & 0xFF;
        y = (y + 4) & 0xFFFF;
        lo = y & 0x0F;
        if (!(y & 0x0F)) {
            w[0x13]++; // 3B2B INY x 4 / TYA / AND #0F / INC $13
        }
    }
    bank_store16(w, 0x11, y); // 3A92 REP #20 / STY $11
    k->a = (hi << 8) | lo;
}

// $7E:7F7D -- the Epoch and its glow: x = page B's r1 + $80 (the carry the task enters with), y =
// $46 = the draw & `$4A` + $A8 (also page B's r5), the lists $8109 at y - $28, $819B at $46 + ($12
// + the next draw & 1), $8122 at y - $28.
static void task7F7D(Cpu6 *k)
{
    uint8_t *w = k->w;
    unsigned a = adc16(k, bank_load16(w, 0x0B02), 0x0080);
    bank_store16(w, 0x15, a);
    k->a = a;
    rng16(k);
    a = k->a & bank_load16(w, 0x4A);
    k->c = 0;
    a = adc16(k, a, 0x00A8);
    bank_store16(w, 0x46, a);
    bank_store16(w, 0x0B0A, a);
    k->c = 1;
    a = sbc16(k, a, 0x0028);
    bank_store16(w, 0x17, a);
    draw3A97(k, 0x8109);
    rng16(k);
    a = k->a & 0x0001;
    a = adc16(k, a, bank_load16(w, 0x46));
    a = adc16(k, a, 0x0012);
    bank_store16(w, 0x17, a);
    draw3A97(k, 0x819B);
    k->c = 1;
    a = sbc16(k, bank_load16(w, 0x46), 0x0028);
    bank_store16(w, 0x17, a);
    draw3A97(k, 0x8122);
}

// C3/0077 -- A CIRCLE INTO A WINDOW TABLE (D = $0300; A's low byte the mode, from the caller): the
// centre (`$50`, `$52`), the radius `$54` (their high bytes cleared), the table at `$56` in bank
// $7E / $7F by `$58` bit 0, two bytes a line (left, right). Radius 0: every line `01 00` (C3/01C6).
// Else the midpoint walk from (x = r, y = 0), d = 3 - 2r less the ASL's borrow, writes the lines cy
// - x and cy - y (left cx - y / cx - x clamped at 0, right cx + y / cx + x at $FF) while x >= y;
// then the lower half mirrored from the upper (mode 0: every line, r + 1 of them; mode 1: every
// second, (r + 1) / 2); unless the mode's bit 7, the lines below and above filled `01 00`. Every
// ADC / SBC on the carry as it stands.
static void circle0077(Cpu6 *k, uint8_t mode)
{
    uint8_t *w = k->w;
    const unsigned D = 0x0300;
    w[D + 0x51] = 0;
    w[D + 0x53] = 0;
    w[D + 0x55] = 0; // 3008B STZ $51 / $53 / $55
    unsigned bank = (w[D + 0x58] & 1) ? 0x10000 : 0;
    if (bank) {
        CtSeqFault(k->io, 0x358, CT_SEQ_FAULT_MEMORY);
        return;
    } // 3008F LDA $58 / LSR / BCS
#define TB(a) w[bank | ((a) & 0xFFFF)]
    unsigned flags = mode, a, x, y;
    unsigned cx = bank_load16(w, D + 0x50), cy = bank_load16(w, D + 0x52),
             r = bank_load16(w, D + 0x54), tbl = bank_load16(w, D + 0x56);
    if (!r) { // 300A0 BEQ: no circle -- every line empty
        bank_store16(w, D + 0xF0, 0x01C0);
        x = tbl;
        TB(x) = 0x01;
        TB(x + 1) = 0x00; // 301CD LDA #0001 / STA $0000,X
        for (unsigned i = 0; i <= 0x01C0; i++) {
            TB(x + 2 + i) = TB(x + i); // MVN: $1C1 bytes forward
        }
        return;
    }
    x = r;
    a = (r << 1) & 0xFFFF;
    k->c = (int)((r >> 15) & 1); // 300AD ASL A
    bank_store16(w, D + 0xF2, a);
    a = sbc16(k, 0x0003, a);
    bank_store16(w, D + 0xF2, a); // 300B0 LDA #0003 / SBC $F2
    y = 0;
    a = (cy << 1) & 0xFFFF;
    k->c = 0;
    a = adc16(k, a, tbl);
    bank_store16(w, D + 0xF4, a); // 300BA LDA $52 / ASL / CLC / ADC $56
    unsigned top = a;             // 300C2 PHA
    k->c = (int)(a & 1);
    bank_store16(w, D + 0xF6, a >> 1); // LSR A / STA $F6
    for (unsigned guard = 0; guard < 0x1000; guard++) {
        bank_store16(w, D + 0xF0, x);              // 300C6 STX $F0
        a = sbc16(k, bank_load16(w, D + 0xF6), x); // LDA $F6 / SBC $F0
        k->c = (int)((a >> 15) & 1);
        a = (a << 1) & 0xFFFF;                         // ASL A
        unsigned xa = a;                               // TAX
        a = adc16(k, ((y ^ 0xFFFF) + 1) & 0xFFFF, cx); // TYA / EOR / INC / ADC $50
        if (a & 0x8000) {
            a = 0; // BPL
        }
        TB(xa) = (uint8_t)a;
        TB(xa + 1) = (uint8_t)(a >> 8); // STA $0000,X
        a = adc16(k, y, cx);            // TYA / ADC $50
        k->c = a >= 0x00FF;
        if (!((a - 0x00FF) & 0x8000)) {
            a = 0x00FF; // CMP #00FF / BMI
        }
        TB(xa + 1) = (uint8_t)a;       // STA $0001,X
        xa = bank_load16(w, D + 0xF0); // LDX $F0 (x)
        bank_store16(w, D + 0xF0, y);  // STY $F0
        unsigned ya = (bank_load16(w, D + 0xF4) - 2) & 0xFFFF;
        bank_store16(w, D + 0xF4, ya);                  // LDY $F4 / DEY / DEY / STY $F4
        a = adc16(k, ((xa ^ 0xFFFF) + 1) & 0xFFFF, cx); // TXA / EOR / INC / ADC $50
        if (a & 0x8000) {
            a = 0;
        }
        TB(ya) = (uint8_t)a;
        TB(ya + 1) = (uint8_t)(a >> 8);
        k->c = 0;
        a = adc16(k, xa, cx); // TXA / CLC / ADC $50
        k->c = a >= 0x00FF;
        if (!((a - 0x00FF) & 0x8000)) {
            a = 0x00FF;
        }
        TB(ya + 1) = (uint8_t)a;
        y = bank_load16(w, D + 0xF0);
        x = xa;                                     // LDY $F0
        if (!(bank_load16(w, D + 0xF2) & 0x8000)) { // 3011D LDA $F2 / BPL -> 30129
            bank_store16(w, D + 0xF0, x);
            x = (x - 1) & 0xFFFF;                      // TYA / STX $F0 / DEX
            a = sbc16(k, y, bank_load16(w, D + 0xF0)); // SBC $F0
            k->c = (int)((a >> 15) & 1);
            a = (a << 1) & 0xFFFF;
            k->c = (int)((a >> 15) & 1);
            a = (a << 1) & 0xFFFF; // ASL / ASL
            a = adc16(k, a, 0x000A);
        } else {
            a = y;
            k->c = (int)((a >> 15) & 1);
            a = (a << 1) & 0xFFFF;
            k->c = (int)((a >> 15) & 1);
            a = (a << 1) & 0xFFFF; // TYA / ASL / ASL
            a = adc16(k, a, 0x0006);
        }
        a = adc16(k, a, bank_load16(w, D + 0xF2));
        bank_store16(w, D + 0xF2, a); // 30134 ADC $F2 / STA $F2
        bank_store16(w, D + 0xF0, y);
        y = (y + 1) & 0xFFFF;                 // STY $F0 / INY
        k->c = x >= bank_load16(w, D + 0xF0); // 3013B CPX $F0 / BPL
        if ((x - bank_load16(w, D + 0xF0)) & 0x8000) {
            break;
        }
    }
    y = top;
    x = y;                                       // 3013F PLY / TYX
    bank_store16(w, D + 0xF0, (r + 1) & 0xFFFF); // LDA $54 / INC A / STA $F0
    bank_store16(w, D + 0xF2, flags);            // PLA / STA $F2
    unsigned m = flags & 0x7F;
    if (m == 1) { // 30153: every second line
        unsigned n = bank_load16(w, D + 0xF0);
        k->c = (int)(n & 1);
        n >>= 1;
        bank_store16(w, D + 0xF0, n);
        if (!n || (n & 0x8000)) {
            return;
        }
        do {
            x = (x - 4) & 0xFFFF;
            TB(y) = TB(x);
            TB(y + 1) = TB(x + 1);
            y = (y + 2) & 0xFFFF;
            bank_store16(w, D + 0xF0, (bank_load16(w, D + 0xF0) - 1) & 0xFFFF);
        } while (bank_load16(w, D + 0xF0));
        if (bank_load16(w, D + 0xF2) & 0x80) {
            return;
        }
        a = r >> 1;
        k->c = (int)(r & 1); // 30172 LDA $54 / LSR
    } else if (m == 0) {     // 30177: every line
        do {
            x = (x - 2) & 0xFFFF;
            TB(y) = TB(x);
            TB(y + 1) = TB(x + 1);
            y = (y + 2) & 0xFFFF;
            bank_store16(w, D + 0xF0, (bank_load16(w, D + 0xF0) - 1) & 0xFFFF);
        } while (bank_load16(w, D + 0xF0));
        if (bank_load16(w, D + 0xF2) & 0x80) {
            return;
        }
        a = r;
    } else {
        return;
    }
    k->c = 0;
    a = adc16(k, a, cy); // 3018E CLC / ADC $52
    k->c = a >= 0x00DF;
    if ((a - 0x00DF) & 0x8000) { // CMP #00DF / BPL: the lines below, empty
        bank_store16(w, D + 0xF0, a);
        a = (a << 1) & 0xFFFF;
        k->c = 0;
        a = adc16(k, a, tbl);
        x = a;
        k->c = 1;
        a = sbc16(k, 0x00E0, bank_load16(w, D + 0xF0));
        a = (a - 1) & 0xFFFF;
        a = (a << 1) & 0xFFFF;
        a = (a - 1) & 0xFFFF;
        bank_store16(w, D + 0xF0, a);
        TB(x) = 0x01;
        TB(x + 1) = 0x00; // 301CA TXY / INY / INY / LDA #0001 / STA / MVN
        for (unsigned i = 0; i <= a; i++) {
            TB(x + 2 + i) = TB(x + i);
        }
    }
    k->c = 1;
    a = sbc16(k, cy, r); // 301AB LDA $52 / SEC / SBC $54
    k->c = a >= 1;
    if (!((a - 1) & 0x8000) && a != 1) { // CMP #0001 / BMI / BEQ: the lines above, empty
        a = (a - 1) & 0xFFFF;
        a = (a << 1) & 0xFFFF;
        a = (a - 1) & 0xFFFF;
        bank_store16(w, D + 0xF0, a);
        x = tbl;
        TB(x) = 0x01;
        TB(x + 1) = 0x00;
        for (unsigned i = 0; i <= a; i++) {
            TB(x + 2 + i) = TB(x + i);
        }
    }
#undef TB
}

// $7E:7FCB (D = $0B00) -- THE WINDOW's CIRCLE: page B's r6 as the centre and the radius (`$0350` /
// `$0352` / `$0354`), C3/0077 in mode $80 (every line mirrored, no fills) into $7E:E060; the HDMA
// tables' bytes $7C5C / $7C66 = r2 - r6 - 1, $7C69 = r6 x 2, $7C5F = it | $80; then the (r6 + 1) x
// 2 lines from $E060 to $E0E0, each its left byte + r1 (clamped at 0) | $FF00.
static void task7FCB(Cpu6 *k)
{
    uint8_t *w = k->w;
    uint8_t r6 = w[0x0B0C];
    w[0x0354] = r6;
    w[0x0350] = r6;
    w[0x0352] = r6;
    circle0077(k, 0x80); // 7FDE LDA #80 / JSL C3/0077 (its flags restored)
    k->c = 0;            // 7FE6 CLC
    {
        unsigned t = (unsigned)w[0x0B04] - r6 - 1;
        w[0x7C5C] = w[0x7C66] = (uint8_t)t;
        k->c = (int)(t <= 0xFF && w[0x0B04] >= r6 + 1);
    } // SBC $0C
    {
        unsigned t = (unsigned)r6 << 1;
        k->c = (int)(t >> 8);
        w[0x7C69] = (uint8_t)t;
        w[0x7C5F] = (uint8_t)(t | 0x80);
    } // ASL / ORA #80
    unsigned a = (bank_load16(w, 0x0B0C) + 1) & 0xFFFF;
    k->c = (int)((a >> 15) & 1);
    a = (a << 1) & 0xFFFF; // REP / LDA $0C / INC / ASL
    if (!a) {
        return;
    }
    for (unsigned x = 0, n = a; n; n--, x += 2) { // 8006 .. 801C
        unsigned v =
            adc16(k, w[0xE060 + x], bank_load16(w, 0x0B02)); // LDA $E060,X / AND #00FF / ADC $02
        if (v & 0x8000) {
            v = 0;
        }
        bank_store16(w, 0xE0E0 + x, v | 0xFF00);
    }
}

// $7E:80D3 -- a draw & 6 picks one of four tile / attr words at $80E1 (X = it), into `$F0`.
static void pick80D3(Cpu6 *k)
{
    uint8_t *w = k->w;
    rng16(k);
    unsigned a = k->a & 0x0006;
    k->x = a;
    a = bank_load16(w, 0x80E1 + a);
    bank_store16(w, 0x00F0, a);
    k->a = a;
}

// $7E:80A6 (8-bit A) -- two sprites of the lightning through WMDATA: an 8-bit draw & $18 picks four
// bytes at a time from $80E9 (X), the third + `$F0` (x); called twice ($F0 = $38, then $C0), the
// four sprites go to $7E:8112 on.
static unsigned spark80A6(Cpu6 *k, unsigned wm)
{
    uint8_t *w = k->w;
    uint8_t a = rng8w(k, (uint8_t)k->a); // (the data bank $7E: 8079's PHK / PLB)
    a &= 0x18;
    k->x = a;
    k->a = (k->a & 0xFF00) | a;   // AND #18 / TAX (B = 0)
    for (int s = 0; s < 2; s++) { // 80AC JSR $80AF, then on into it
        unsigned x = k->x;
        w[wm++ & 0xFFFF] = w[0x80E9 + x];
        w[wm++ & 0xFFFF] = w[0x80EA + x];
        {
            unsigned t = (unsigned)w[0x80EB + x] + w[0x00F0];
            k->c = t > 0xFF;
            w[wm++ & 0xFFFF] = (uint8_t)t;
        } // CLC / ADC $F0
        w[wm++ & 0xFFFF] = w[0x80EC + x];
        k->x = (x + 4) & 0xFFFF;
        k->a = (k->a & 0xFF00) | w[0x80EC + x];
    }
    return wm;
}

// $7E:8079 -- THE LIGHTNING: the first two sprites' words of the list $8109 ($810A, $810E) from
// $80D3, then the next four through WMDATA from $8112 ($80A6 at x $38 and $C0). A enters as the
// task's address (the dispatcher's `LDA $0950,X`).
static void task8079(Cpu6 *k)
{
    uint8_t *w = k->w;
    k->dbr7e = 1; // 8079 PHK / PLB
    pick80D3(k);
    bank_store16(w, 0x810A, k->a);
    pick80D3(k);
    bank_store16(w, 0x810E, k->a);
    unsigned wm = 0x8112; // 8089 $2181 = $8112, $2183 = $7E
    k->a = 0x0000;
    k->a = 0x007E; // LDA #0000 / SEP / LDA #7E
    w[0x00F0] = 0x38;
    k->a = 0x0038;
    wm = spark80A6(k, wm);
    w[0x00F0] = 0xC0;
    k->a = (k->a & 0xFF00) | 0xC0;
    spark80A6(k, wm);
}

// $7E:835B (the data bank $7E) -- THE EXPLOSION's frames: `$4C` counts the current one's frames
// down; at 0 the pointer `$4E` steps 3 through the table from $84F6 (a count byte, then the list's
// address; a 0 count starts it again) -- then the list drawn at page B's r1 / r2 through $3A97.
static void task835B(Cpu6 *k)
{
    uint8_t *w = k->w;
    unsigned c = (bank_load16(w, 0x004C) - 1) & 0xFFFF;
    bank_store16(w, 0x004C, c); // 835F DEC $4C
    if (!c) {
        for (unsigned guard = 0; guard < 0x100; guard++) {
            bank_store16(w, 0x004E, bank_load16(w, 0x004E) + 2); // 8363 INC $4E / INC $4E
            unsigned n = w[bank_load16(w, 0x004E)];              // LDA ($4E) / AND #00FF
            if (n) {
                bank_store16(w, 0x004C, n);
                break;
            }
            bank_store16(w, 0x004E, 0x84F6); // 836E: the table again
        }
        bank_store16(w, 0x004E, bank_load16(w, 0x004E) + 1); // 8377 INC $4E
    }
    bank_store16(w, 0x15, bank_load16(w, 0x0B02));
    bank_store16(w, 0x17, bank_load16(w, 0x0B04));
    k->a = bank_load16(w, bank_load16(w, 0x004E)); // 8383 LDA ($4E)
    draw3A97(k, k->a);
}

// $7E:7BF2 (8-bit) -- the HDMA table's opening ($7E:7BE2..): while $7BE2 is not 2, it - 2, $7BE8 +
// 2, $7BEB + 1; then while $7BE6 is not $1E, it + 2, $7BE5 - 2, $7BE8 + 2, and channel 0's table
// address ($4302) = $7BE5.
static void task7BF2(Cpu6 *k)
{
    uint8_t *w = k->w;
    if (w[0x7BE2] != 0x02) {
        w[0x7BE2] -= 2;
        w[0x7BE8] += 2;
        w[0x7BEB]++;
        return;
    }
    if (w[0x7BE6] == 0x1E) {
        return;
    }
    w[0x7BE6] += 2;
    w[0x7BE5] -= 2;
    w[0x7BE8] += 2;
    CtSeqVisual(k->io, w, CT_EPOCH_WINDOW, 0x7BE5, 0); // 7C28 LDA #7BE5 / STA $004302
}

unsigned epoch_crash_picture_task(uint8_t *w, unsigned slot, unsigned t, const CtRaceIo *io)
{
    (void)io;
    Cpu6 kk = {io, w, 0, 0, slot, 0},
         *k = &kk; // the dispatcher: X = the slot, its CPX #0020 clears the carry

    switch (t) {
    case 0x7F7D:
        task7F7D(k);
        return 1;
    case 0x7FCB:
        task7FCB(k);
        return 1;
    case 0x8079:
        k->a = 0x8079;
        task8079(k);
        return 1;
    case 0x835B:
        task835B(k);
        return 1;
    case 0x7BF2:
        task7BF2(k);
        return 1;
    default:
        return 0;
    }
}

/* The state of $357B's per-line loop (3603..3636) as it starts. */
typedef struct MatrixLines {
    unsigned cos_p, sin_p, x, y, limit, wm, p1, p2, step;
    int cneg, wmx;
} MatrixLines;

typedef uint16_t __attribute__((may_alias)) WramWord;

/* 3603..3636 (and 3662's distance through WMDATA) when every store lands on an even
   address below $10000 and Y reaches the limit: the generic loop's quotients and words,
   as halfword stores. Line Y's four words are $F100 / $F102 and $F488 / $F48A + Y: the
   cosine quotient at $F100 and $F48A, the sine quotient and its negation at $F102 and
   $F488, swapped when the sine is negative ($3616's patched pair). Only the divisor's low
   byte is used, so X is not wrapped. After the first dive $8042 redraws the matrix twice
   every frame, and this loop was most of those frames' logic. In FF26's IWRAM frame bank. */
__attribute__((section(".fast_epoch"), target("arm"), noinline)) static void
matrix_lines(uint8_t *w, const MatrixLines *m)
{
    const uint32_t *reciprocal = ct_sequence_reciprocal;
    const unsigned cos_p = m->cos_p, sin_p = m->sin_p;
    const unsigned cos_sign = m->cneg ? ~0u : 0u, sin_sign = m->p1 == 0xF484 ? ~0u : 0u;
    const int wmx = m->wmx;
    const uint8_t *distance = w + m->wm;
    unsigned x = m->x, step = m->step;
    WramWord *low = (WramWord *)(w + 0xF100 + m->y);
    WramWord *high = (WramWord *)(w + 0xF488 + m->y);
    WramWord *const end = (WramWord *)(w + 0xF100 + m->limit);
    do {
        /* sequence_div16x8 for both dividends of one divisor (a Thumb inline
           function is not inlined into ARM code). */
        unsigned d = x & 255, q1 = 65535, q2 = 65535;
        if (d) {
            uint32_t r = reciprocal[d];
            q1 = (cos_p * r) >> 16;
            q1 += cos_p - q1 * d >= d;
            q2 = (sin_p * r) >> 16;
            q2 += sin_p - q2 * d >= d;
        }
        q1 = (q1 ^ cos_sign) - cos_sign;
        q2 = (q2 ^ sin_sign) - sin_sign;
        low[0] = q1;
        high[1] = q1;
        low[1] = q2;
        high[0] = 0u - q2;
        low += 2;
        high += 2;
        x = wmx ? *distance++ : x + step;
    } while (low != end);
}

/* Whether matrix_lines can run the loop: Y even, the limit reached by steps of 4
   within the guard, the patched pair the usual one, and the last store (F487 + the
   limit) inside bank $7E. */
static int matrix_lines_fit(const MatrixLines *m, int alt)
{
    unsigned span = (m->limit - m->y) & 0xFFFF;
    return !alt && !(m->y & 1) && m->limit > m->y && !(span & 3) && span / 4 < 0x4000 &&
           0xF487 + m->limit <= 0xFFFF && (!m->wmx || m->wm + span / 4 <= 0x10000) &&
           m->p1 + m->p2 == 0xF0FE + 0xF484 && (m->p1 == 0xF0FE || m->p1 == 0xF484);
}

void epoch_crash_matrix(uint8_t *w, const CtRaceIo *io)
{
    const unsigned D = 0x0A00;
    unsigned reg0 = bank_load16(w, D + 0x00), reg5 = bank_load16(w, D + 0x0A);
    unsigned c = CtSeqSine(io, reg5 + 0x100);
    int cneg = (c & 0x8000) != 0; // 357F JSR $3461
    bank_store16(w, D + 0xF0, cneg ? ((c ^ 0xFFFF) + 1) & 0xFFFF : c);
    bank_store16(w, D + 0xF2, reg0 & 0xFF);
    CtSeqMul31BF(w, D);
    unsigned cosP = bank_load16(w, D + 0xF4);
    bank_store16(w, 0x3623, cosP);
    bank_store16(w, 0x3616, cneg ? 0x0080 : 0x0480);
    unsigned s = CtSeqSine(io, reg5);
    int sneg = (s & 0x8000) != 0; // 35B7 JSR $3465
    bank_store16(w, D + 0xF0, sneg ? ((s ^ 0xFFFF) + 1) & 0xFFFF : s);
    bank_store16(w, D + 0xF2, reg0 & 0xFF);
    CtSeqMul31BF(w, D);
    unsigned sinP = bank_load16(w, D + 0xF4);
    bank_store16(w, 0x360B, sinP);
    unsigned p1 = sneg ? 0xF484 : 0xF0FE, p2 = sneg ? 0xF0FE : 0xF484;
    bank_store16(w, 0x362B, p1);
    bank_store16(w, 0x3632, p2);
    unsigned x = 0, y = 0, wm = 0;
    unsigned pre = bank_load16(w, 0x35FD);
    if (pre == 0x8042) {
        unsigned n = (bank_load16(w, 0x44) + 1) & 65535;
        bank_store16(w, 0x44, n);
        if (n & 1) {
            bank_store16(w, 0x3634, 0xCACA);
            bank_store16(w, 0xA0E, bank_load16(w, 0xA0E) + 1);
            bank_store16(w, 0x3637, 0x1C0);
            x = 255;
            y = 0;
        } else {
            bank_store16(w, 0x3634, 0xE8E8);
            bank_store16(w, 0x3637, bank_load16(w, 0x46) << 2);
            x = 32;
            y = 512;
        }
    } else if (pre == 0x801F) {
        bank_store16(w, 0x3637, 0x318);
        y = 0x68;
        x = w[0xE260];
        wm = 0xE261;
    } else {
        CtSeqFault(io, 0x35FD, CT_SEQ_FAULT_VISUAL);
        return;
    } // 35FC JSR (the entry's)
    uint8_t t0 = w[0x3634], t1 = w[0x3635];
    unsigned tgt =
        t0 == 0x80 ? (0x3636 + (unsigned)(int8_t)t1) & 0xFFFF : 0; // a BRA: the tail's code
    int alt = tgt == 0x366C; // the race's: the line again, the distance 2 on
    int wmx = tgt == 0x3662; // entry 6's turn: the next distance read through WMDATA
    if (tgt && !alt && !wmx) {
        CtSeqFault(io, 0x3634, CT_SEQ_FAULT_VISUAL);
        return;
    }
    int step = tgt ? 0
                   : ((t0 == 0xE8) - (t0 == 0xCA) + (t1 == 0xE8) -
                      (t1 == 0xCA));         // INX = +1, DEX = -1, NOP = 0
    unsigned limit = bank_load16(w, 0x3637); // 3636 CPY #imm
    {
        const MatrixLines lines = {cosP, sinP, x, y, limit, wm, p1, p2, (unsigned)step, cneg, wmx};
        if (matrix_lines_fit(&lines, alt)) {
            matrix_lines(w, &lines);
            return;
        }
    }
    unsigned dividend = cosP, guard = 0; // 3603 LDA $3623 / STA $4204
    do {
        unsigned q1 = sequence_div16x8(dividend, x); // 3608 STX $4206
        dividend = sinP;                             // 360A
        y = (y + 3) & 0xFFFF;
        unsigned a = q1;
        unsigned q2 = sequence_div16x8(dividend, x); // 3614 STX $4206
        if (cneg) {
            a = ((a ^ 0xFFFF) + 1) & 0xFFFF; // 3616: the patched branch
        }
        bank_store16(w, 0xF0FD + y, a);
        bank_store16(w, 0xF487 + y, a);
        dividend = cosP; // 3622
        y = (y + 1) & 0xFFFF;
        bank_store16(w, p1 + y, q2);
        bank_store16(w, p2 + y, ((q2 ^ 0xFFFF) + 1) & 0xFFFF);
        if (alt) { // 366C: the line again, the distance 2 on
            bank_store16(w, 0xF100 + y, bank_load16(w, 0xF0FC + y));
            bank_store16(w, 0xF48A + y, bank_load16(w, 0xF0FC + y));
            bank_store16(w, 0xF102 + y, bank_load16(w, 0xF0FE + y));
            bank_store16(w, 0xF488 + y, bank_load16(w, 0xF484 + y));
            x = (x + 2) & 0xFFFF;
            y = (y + 4) & 0xFFFF;
        } else if (wmx) {
            x = w[wm & 0xFFFF];
            wm = (wm + 1) & 0xFFFF;
        } // 3662 LDA $2180 / AND #00FF / TAX
        else {
            x = (x + (unsigned)step) & 0xFFFF; // 3634: the tail
        }
    } while (y != limit && ++guard < 0x4000); // 3636 CPY #imm / BNE
}

void epoch_crash_oam_list(uint8_t *w, unsigned a)
{
    unsigned y = bank_load16(w, 0x11), x = bank_load16(w, 0x13), n = w[a & 0xFFFF];
    a++;
    for (;;) {
        n = (n - 1) & 0xFF;
        if (!n) {
            break;
        }
        w[lo(0x0702 + y)] = w[a++ & 0xFFFF];
        w[lo(0x0703 + y)] = w[a++ & 0xFFFF];
        unsigned v =
            (w[a++ & 0xFFFF] + bank_load16(w, 0x15)) & 0xFFFF; // 0D82 REP #21 / AND #00FF / ADC $15
        if (!((v - 0x0100) & 0x8000)) {
            v = 0x9801; // 0D89 CMP #0100 / BMI
        }
        w[lo(0x0700 + y)] = (uint8_t)v;
        w[lo(0x0701 + y)] = (uint8_t)(v >> 8);
        unsigned h = w[lo(x)];
        h = (h >> 1) | ((v >> 15) << 7);
        h = (h >> 1) | 0x80; // 0D94 ASL A / ROR A / SEC / ROR A
        w[lo(x)] = (uint8_t)h;
        w[lo(0x0701 + y)] = (uint8_t)(w[a++ & 0xFFFF] + w[0x17]);
        y = (y + 4) & 0xFFFF;
        if (!(y & 0x0F)) {
            x = (x + 1) & 0xFFFF;
        }
    }
    bank_store16(w, 0x13, x);
    bank_store16(w, 0x11, y);
}

// C3/0DBC -- one small sprite from the record $7E:t (tile, attr, x, y); the high table through
// `($13)`, its low byte stepped
// (`INC $13` with an 8-bit A).
