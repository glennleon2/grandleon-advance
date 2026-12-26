/* Native64KiB GBA adaptation of the originalC3 ending machines.
 * Readable reference: BelthasarProject, revision
 * 9dcdf6261fa1b85ad282bfa82222350008633032 (MIT;
 * third_party/belthasar/LICENSE). OriginalROM tables remain the authority.
 * Source address comments identify the original handlers. Visual services
 * require explicit native consumers; there is no SNES CPU or PPU here.
 */
#include "ending_sequence.h"
#include "byte_access.h"
#include "star_tunnel.h"
#include <stddef.h>
#include <string.h>

static CtEndingSequence *ending_state(const CtRaceIo *io)
{
    return (CtEndingSequence *)io->stage_state;
}

static int ending_common_hook(uint8_t *w, unsigned h, const CtRaceIo *io);

static unsigned ending_picture_hook(uint8_t *w, unsigned slot, unsigned h, const CtRaceIo *io)
{
    if (ending_common_hook(w, h, io)) {
        return h;
    }
    (void)CtSeqVisual(io, w, CT_END_VISUAL_HOOK, h, slot);
    return h;
}

static void ending_text(uint8_t *w, unsigned address, const CtRaceIo *io)
{
    if (CtSeqText64CA(w, address) < 0) {
        CtSeqFault(io, address, CT_SEQ_FAULT_RESOURCE);
    }
}

typedef struct CtObjSlotIo {
    uint8_t *s;
    void (*onRange)(void *, int, int, int, int);
    void *ctx;
    const char *tag;
    int frame, colourModes;
    const uint8_t *rom;
    long romLen;
    const CtRaceIo *seq;
} CtObjSlotIo;

#define CT_OBJSLOT_KIND_SUB   0x10
#define CT_OBJSLOT_KIND_WHITE 0x20

static void objslotTrace(CtObjSlotIo *io, const uint8_t *r, const char *restore, int k,
                         const char *suffix)
{
    (void)io;
    (void)r;
    (void)restore;
    (void)k;
    (void)suffix;
}

static int CtObjSlotSubMask(int sub)
{
    static const uint8_t m[7] = {7, 6, 5, 4,
                                 3, 2, 1}; // FD/E5ED-E61F: E64F E7C0 E73A E6A1 E779 E6D1 E708
    return m[sub < 0 ? 0 : sub > 6 ? 6 : sub];
}

static void objslotPalRange(CtObjSlotIo *io, int dst, int cnt, int k, int kind)
{
    uint8_t *s = io->s;
    int mask = (kind & CT_OBJSLOT_KIND_SUB) ? (kind & 7)
                                            : 7; // the mode-5 sub-mode's components (kind 0: all)
    for (int w = dst; w < dst + cnt && w < 256; w++) {
        int b = 0x2000 + w * 2, l = 0x2200 + w * 2;
        if (k < 0) {
            s[l] = s[b];
            s[l + 1] = s[b + 1];
            continue;
        } // FD/E63B-E63F (FD/E8C3-E8CE the same)
        int word = s[b] | (s[b + 1] << 8);
        if (kind == 1) { // FD/E8DB-E929
            int b4 = (word >> 8) & 0x7C, r5 = word & 0x1F, g8 = ((word & 0x03E0) >> 2) & 0xFF;
            int hi = (b4 + ((k * (b4 ^ 0x7C)) >> 8)) & 0xFF;
            int lo = (r5 + ((k * (r5 ^ 0x1F)) >> 8)) & 0xFF;
            int c0c = ((hi << 8) | lo) & 0x7C1F;
            int g = (((g8 + ((k * (g8 ^ 0xF8)) >> 8)) & 0xF8) << 2) & 0xFFFF;
            int v = g | c0c;
            s[l] = (uint8_t)v;
            s[l + 1] = (uint8_t)(v >> 8);
            continue;
        }
        // Each arm scales its components through the multiplier and takes the others from the base
        // word as they are: B = `LDA $7E2001,X / AND #7C / STA $4203 ... LDA $4217 / XBA` (or the
        // raw high byte, E779), R = `AND #1F` the same (or the raw low byte, E7C0), G = `AND #03E0
        // / LSR / LSR` through the product, `AND #F8 / ASL / ASL` (or the raw `AND #03E0`, E73A);
        // E6A1 / E6D1 / E708 mask the untouched pair in one `AND #03FF` / `#7C1F` / `#7FE0`.
        int hi =
            (mask & 4) ? ((k * ((word >> 8) & 0x7C)) >> 8) & 0xFF : (word >> 8); // FD/E653-E65F
        int lo = (mask & 1) ? (k * (word & 0x1F)) >> 8 : (word & 0xFF);          // FD/E663-E66F
        int c0c = ((hi << 8) | lo) & 0x7C1F;                                     // FD/E672-E677
        int g = (mask & 2)
                    ? (((k * (((word & 0x03E0) >> 2) & 0xFF)) >> 8) & 0xF8) << 2 // FD/E679-E692
                    : (word & 0x03E0);
        int v = g | c0c;
        s[l] = (uint8_t)v;
        s[l + 1] = (uint8_t)(v >> 8); // FD/E695
    }
    if (io->onRange) {
        io->onRange(io->ctx, dst, cnt, k, kind);
    }
}

static void objslotMode5(CtObjSlotIo *io, uint8_t *r)
{
    int a;
    if (r[5] & 0x80) {
        a = r[5]; // 3DE5A5-5A8 -> 3DE5D8 (literal)
    } else {
        int acc = r[7], lim = r[8], step = r[3];
        if (acc >= lim) {   // 3DE5AD BCS -> 3DE5C6
            a = acc - step; // 3DE5C6 SBC
            if (a < 0 || a < lim) {
                r[0] = 0;
                a = lim;
            } // 3DE5C9 BCC / 3DE5CE BCS -> 3DE5D0: mode off, at the limit
        } else {
            a = acc + step; // 3DE5B2 ADC (C = 0)
            if (a > 0xFF) { // 3DE5B5 BCS -> 3DE624: mode off, the base page
                r[0] = 0;
                objslotPalRange(io, r[1], r[2], -1,
                                0); //   copied back ($7E2000 -> $7E2200), no acc store
                objslotTrace(io, r, "", 0, "");
                return;
            }
            if (a >= lim) {
                r[0] = 0;
                a = lim;
            } // 3DE5B7-5BE
        }
    }
    r[7] = (uint8_t)a; // 3DE5D8
    // 3DE5ED `LDA $0526,Y / BNE / JSR FD/E64F`, then DEC A / BNE down the chain: 1 -> E7C0, 2 ->
    // E73A, 3 -> E6A1, 4 -> E779, 5 -> E6D1, anything else -> E708 (CtObjSlotSubMask).
    // Marle's vanish in Guardia Castle 600 (scene 122, `2E 56 10 70 0F 08` right after `5A 10`) is
    // sub-mode 6: R alone.
    objslotPalRange(io, r[1], r[2], a, r[6] ? (CT_OBJSLOT_KIND_SUB | CtObjSlotSubMask(r[6])) : 0);
    objslotTrace(io, r, NULL, a, "");
}

static void objslotWhiteSub(CtObjSlotIo *io, int dst, int cnt, int k, int sub)
{
    uint8_t *s = io->s;
    for (int w = dst; w < dst + cnt && w < 256; w++) {
        int b = 0x2000 + w * 2, l = 0x2200 + w * 2;
        int lo = s[b], hi = s[b + 1], word = lo | (hi << 8);
        int b4 = hi & 0x7C, r5 = lo & 0x1F, g8 = ((word & 0x03E0) >> 2) & 0xFF;
        int bw = (b4 + ((k * (b4 ^ 0x7C)) >> 8)) & 0xFF; // E939-E949 / E9CE-E9DE / EA15-EA25
        int rw = (r5 + ((k * (r5 ^ 0x1F)) >> 8)) & 0xFF; // E966-E976 / E9E2-E9F2 / EA60-EA70
        int gw =
            (g8 + ((k * (g8 ^ 0xF8)) >> 8)) & 0xF8; // E995-E9AD / EA30-EA48 / EA7A-EA92 (`AND #F8`)
        switch (sub) {
        case 1:
            s[l] = (uint8_t)((lo & 0xE0) | (rw & 0x1F));
            break; // E979-E985
        case 2: {
            int v = (word & 0x7C1F) | ((gw << 2) & 0xFFFF); // E9AF-E9BE
            s[l] = (uint8_t)v;
            s[l + 1] = (uint8_t)(v >> 8);
            break;
        }
        case 3: {
            int v = (rw & 0x1F) | ((gw << 2) & 0xFFFF); // EA73-EA9A
            s[l] = (uint8_t)v;
            s[l + 1] = (uint8_t)(v >> 8);
            break;
        }
        case 4:
            s[l + 1] = (uint8_t)((bw & 0x7C) | (hi & 0x03));
            break; // E94C-E958
        case 5: {
            int v = (((bw << 8) | rw) & 0x7C1F) | (word & 0x03E0); // E9E1-EA05
            s[l] = (uint8_t)v;
            s[l + 1] = (uint8_t)(v >> 8);
            break;
        }
        default: {
            int v = ((bw << 8) & 0x7C00) | ((gw << 2) & 0xFFFF); // EA28-EA50
            s[l] = (uint8_t)v;
            s[l + 1] = (uint8_t)(v >> 8);
            break;
        }
        }
    }
    if (io->onRange) {
        io->onRange(io->ctx, dst, cnt, k, CT_OBJSLOT_KIND_WHITE | (sub > 6 ? 6 : sub));
    }
}

static void objslotMode4(CtObjSlotIo *io, uint8_t *r)
{
    int a;
    if (r[5] & 0x80) {
        a = r[5]; // FD/E82D-E830 -> E860 (literal)
    } else {
        int acc = r[7], lim = r[8], step = r[3];
        if (acc >= lim) {   // FD/E835 BCS -> E84E
            a = acc - step; // FD/E84E SBC (C = 1)
            if (a < 0) {    // FD/E851 BCC -> E8AC: off, the base page back
                r[0] = 0;
                objslotPalRange(io, r[1], r[2], -1, 0);
                objslotTrace(io, r, "mode4 ", 0, "");
                return;
            }
            if (a < lim) {
                r[0] = 0;
                a = lim;
            } // FD/E853-E85D
        } else {
            a = acc + step; // FD/E83A ADC (C = 0)
            if (a > 0xFF || a >= lim) {
                r[0] = 0;
                a = lim;
            } // FD/E83D BCS -> E844 / E83F-E84C
        }
    }
    r[7] = (uint8_t)a; // FD/E860
    if (r[6] == 0) {
        objslotPalRange(io, r[1], r[2], a, 1); // FD/E875-E87A -> FD/E8D7
    } else {
        objslotWhiteSub(io, r[1], r[2], a, r[6]); // FD/E87F-E8A7 -> E962 E98F EA5C E935 E9CA EA11
    }
    objslotTrace(io, r, NULL, a, " (white)");
}

static int w16(const uint8_t *s, int a)
{
    return s[a & 0xFFFF] | (s[(a + 1) & 0xFFFF] << 8);
}

static void p16(uint8_t *s, int a, int v)
{
    s[a & 0xFFFF] = (uint8_t)v;
    s[(a + 1) & 0xFFFF] = (uint8_t)(v >> 8);
}

static uint8_t romByte(const CtObjSlotIo *io, int bank, int addr)
{ // HiROM: $C0-$FF (and $40-$7D) -> file offset
    long o = ((long)(bank & 0x3F) << 16) | (addr & 0xFFFF);
    return CtSeqRomByte(io->seq, (unsigned)o); // (romview.h)
}

static void objslotTableCopy(CtObjSlotIo *io, const uint8_t *r, int x)
{
    int dst = 0x2200 + (r[1] << 1), n = r[2] ? r[2] : 0x10000;
    for (; n > 0; n--, dst += 2, x += 2) {
        p16(io->s, dst, romByte(io, 0xF6, x & 0xFFFF) | (romByte(io, 0xF6, (x + 1) & 0xFFFF) << 8));
    }
}

static void objslotMode1(CtObjSlotIo *io, const uint8_t *r)
{
    objslotTableCopy(io, r, (r[6] | (r[7] << 8)) + r[3] * ((r[2] << 1) & 0xFF));
}

static void objslotMode8(CtObjSlotIo *io, const uint8_t *r)
{
    int sel = romByte(io, r[11], (r[3] + (r[9] | (r[10] << 8))) & 0xFFFF);
    objslotTableCopy(io, r, (r[6] | (r[7] << 8)) + sel * ((r[2] << 1) & 0xFF));
}

static void objslotMode3(CtObjSlotIo *io, const uint8_t *r)
{
    uint8_t *s = io->s;
    int lo = r[1] << 1, x = (lo + ((r[2] << 1) & 0xFF)) & 0xFFFF;
    int c = w16(s, 0x2000 + x), e = w16(s, 0x2200 + x); // E503-E50B
    do {
        p16(s, 0x2000 + x, w16(s, 0x1FFE + x));
        p16(s, 0x2200 + x, w16(s, 0x21FE + x));
        x = (x - 2) & 0xFFFF;
    } while (x != lo); // E50D-E51D
    p16(s, 0x2000 + x, c);
    p16(s, 0x2200 + x, e); // E51F-E526
}

static void objslotMode2(CtObjSlotIo *io, const uint8_t *r)
{
    uint8_t *s = io->s;
    int x = r[1] << 1, hi = (x + ((r[2] << 1) & 0xFF)) & 0xFFFF;
    int c = w16(s, 0x2000 + x), e = w16(s, 0x2200 + x); // E54D-E555
    do {
        p16(s, 0x2000 + x, w16(s, 0x2002 + x));
        p16(s, 0x2200 + x, w16(s, 0x2202 + x));
        x = (x + 2) & 0xFFFF;
    } while (x != hi); // E557-E567
    p16(s, 0x2000 + x, c);
    p16(s, 0x2200 + x, e); // E569-E570
}

static void CtObjSlotService(CtObjSlotIo *io)
{
    uint8_t *s = io->s;
    for (int Y = 0; Y < 0x90; Y += 0x0C) { // 3DE425-42F
        uint8_t *r = s + 0x0520 + Y;
        r[4]++; // 3DE3AC-3B0
        if (r[4] != r[5]) {
            continue; // 3DE3B3-3B6
        }
        r[4] = 0; // 3DE3B8-3BA
        int m = r[0];
        if ((m & 0xF0) == 0x10 || (m & 0xF0) == 0x80) { // 3DE3BD-3DE
            r[3]++;
            if (r[3] == (m & 0x0F) + 1) {
                r[3] = 0;
            }
        }
        int mode = m >> 4;
        if (mode == 4) {
            objslotMode4(io, r); // 3DE405
        }
        if (mode == 5) {
            objslotMode5(io, r); // 3DE40D
        }
        if (!io->colourModes) {
            continue;
        }
        if (mode == 1) {
            objslotMode1(io, r); // 3DE3ED
        }
        if (mode == 2) {
            objslotMode2(io, r); // 3DE3F5
        }
        if (mode == 3) {
            objslotMode3(io, r); // 3DE3FD
        }
        if (mode >= 8) {
            objslotMode8(io, r); // 3DE422
        }
    }
}

void CtSeqStars5777(uint8_t *w, uint8_t a, int c)
{
    for (unsigned x = 0; x < 0x200; x += 4) {
        a = CtSeqRng02DD8(w, a, &c, x);
        w[0x0C00 + x] = a; // 577A JSR $3443 / STA $0C00,X
        a = CtSeqRng02DD8(w, a, &c, x);
        w[0x0C01 + x] = a; // 5780 JSR $3443 / STA $0C01,X
        a = CtSeqRng02DD8(w, a, &c, x);
        a &= 0x7F;
        w[0x0E00 + x] = a;          // 5786 JSR $3443 / AND #7F / STA $0E00,X
        bank_store16(w, 0x00F2, x); // 578E STX $00F2
        c = 0;                      // 5795 CPX #0200 (X < 200)
    }
}

static uint8_t star_random(uint8_t *w, uint8_t a, int *c, unsigned x, const CtRaceIo *io)
{
    (void)io;
    return CtSeqRng02DD8(w, a, c, x);
}

__attribute__((section(".fast_ending"), target("arm"), noinline)) void
CtSeqStars579B(uint8_t *w, unsigned slot, int c)
{
    star_tunnel_step(w, slot, c, NULL, star_random);
}

static unsigned spin56D1(uint8_t *w, unsigned v)
{
    const unsigned d = 0x0A00;
    int neg = (v & 0x8000) != 0; // 56D1 PHP / BPL
    if (neg) {
        v = ((v ^ 0xFFFF) + 1) & 0xFFFF; // 56D4 EOR #FFFF / INC A
    }
    bank_store16(w, d + 0xF0, v);                        // 56D8 STA $F0
    bank_store16(w, d + 0xF2, bank_load16(w, d + 0x00)); // 56DA LDA $00 / STA $F2
    CtSeqMul31BF(w, d);                                  // 56DE JSR $31BF
    unsigned a = bank_load16(w, d + 0xF5);               // 56E1 LDA $F5
    return neg ? ((a ^ 0xFFFF) + 1) & 0xFFFF : a;        // 56E3 PLP / BPL / EOR #FFFF / INC A
}

void CtSeqMatrix56B4(uint8_t *w, const CtRaceIo *io)
{
    const unsigned d = 0x0A00;
    unsigned a = spin56D1(w, CtSeqSine(io, bank_load16(w, d + 0x0A) +
                                               0x0100)); // 56B4 LDA $0A / JSR $3461 / JSR $56D1
    bank_store16(w, d + 0x14, a);
    bank_store16(w, d + 0x1A, a); // 56BC STA $14 / STA $1A
    a = spin56D1(w,
                 CtSeqSine(io, bank_load16(w, d + 0x0A)));  // 56C0 LDA $0A / JSR $3465 / JSR $56D1
    bank_store16(w, d + 0x16, a);                           // 56C8 STA $16
    bank_store16(w, d + 0x18, ((a ^ 0xFFFF) + 1) & 0xFFFF); // 56CA EOR #FFFF / INC A / STA $18
}

void CtSeqOamHigh3870(uint8_t *w)
{
    unsigned x = (w[0x11] >> 2) & 3;
    unsigned a = bank_load16(w, 0x13);
    uint8_t v = w[a];
    while (x != 4) {
        x++;
        v = (uint8_t)(((v >> 1) | 0x80) >> 1);
    } // 3882 INX / SEC / ROR A / LSR A
    w[a] = v;
}

void CtSeqOam0DBC(uint8_t *w, unsigned t)
{
    unsigned y = bank_load16(w, 0x11), p = bank_load16(w, 0x13);
    w[(0x0702 + y) & 0x1FFF] = w[t & 0xFFFF];
    w[(0x0703 + y) & 0x1FFF] = w[(t + 1) & 0xFFFF];
    w[(0x0700 + y) & 0x1FFF] = (uint8_t)(w[(t + 2) & 0xFFFF] + w[0x15]);
    w[(0x0701 + y) & 0x1FFF] = (uint8_t)(w[(t + 3) & 0xFFFF] + w[0x17]);
    if (w[p & 0x1FFF]) {
        w[p & 0x1FFF] >>= 2;
    }
    y = (y + 4) & 0xFFFF;
    if (!(y & 0x0F)) {
        w[0x13]++;
    }
    bank_store16(w, 0x11, y);
}

int CtSeqText64CA(uint8_t *w, unsigned x)
{
    unsigned y = bank_load16(w, 0x11);
    w[0x15] = w[0x64D6];
    w[0x17] = w[0x64DA]; // 64D5 LDA #imm / STA $15, 64D9 LDA #imm / STA $17
    for (unsigned guard = 0; guard < 0x400; guard++) {
        uint8_t c = w[x & 0xFFFF];
        x++;
        if (c == 0x40) {
            bank_store16(w, 0x11, y);
            return 0;
        } // 64E1 CMP #40 / BEQ -> 64C5 STY $11
        if (c == 0x00) { // 64E5: the pen moved, the operands rewritten
            w[0x64D6] = w[0x15] = w[x & 0xFFFF];
            x++;
            w[0x64DA] = w[0x17] = w[x & 0xFFFF];
            x++;
            continue;
        }
        if (c == 0x2F) {
            w[0x15] = w[0x64D6];
            w[0x17] = (uint8_t)(w[0x17] + 0x10);
            continue;
        }
        if (c == 0x20) {
            w[0x15] = (uint8_t)(w[0x15] + 8);
            continue;
        }
        unsigned o = 0x0700 + y;
        w[(o + 2) & 0x1FFF] = w[(0x664F + c) & 0xFFFF];
        w[(o + 3) & 0x1FFF] = w[0x6525]; // 6524 LDA #imm (the operand: entry 7 $3E, the ending $3F)
        w[o & 0x1FFF] = w[0x15];
        w[(o + 1) & 0x1FFF] = w[0x17];
        uint8_t wd = w[(0x662F + c) & 0xFFFF];
        unsigned p = bank_load16(w, 0x13);
        if (!((uint8_t)(wd - 9) & 0x80)) {         // 6536 CMP #09 / BMI: a large sprite
            w[0x15] = (uint8_t)(w[0x15] + wd + 1); // 653A SEC / ADC $15
            w[p & 0x1FFF] = (uint8_t)(((w[p & 0x1FFF] >> 1) >> 1) | 0x80); // 653F LSR / SEC / ROR
            y = (y + 4) & 0xFFFF;
            if (!(y & 0x0F)) {
                bank_store16(w, 0x13, p + 1);
            }
            continue;
        }
        w[p & 0x1FFF] = (uint8_t)(w[p & 0x1FFF] >> 2); // 6559 LSR / LSR: small
        y = (y + 4) & 0xFFFF;
        if (!(y & 0x0F)) {
            bank_store16(w, 0x13, p + 1);
        }
        o = 0x0700 + y; // 656E: the lower half
        w[o & 0x1FFF] = w[0x15];
        w[(o + 1) & 0x1FFF] = (uint8_t)(w[0x17] + 8);
        w[(o + 2) & 0x1FFF] = (uint8_t)(w[(o - 2) & 0x1FFF] + 0x10);
        w[(o + 3) & 0x1FFF] = w[(o - 1) & 0x1FFF];
        w[0x15] = (uint8_t)(w[0x15] + wd + 1); // 658D SEC / ADC $15
        p = bank_load16(w, 0x13);
        w[p & 0x1FFF] = (uint8_t)(w[p & 0x1FFF] >> 2); // 6592 LSR / CLC / ROR
        y = (y + 4) & 0xFFFF;
        if (!(y & 0x0F)) {
            bank_store16(w, 0x13, p + 1);
        }
    }
    return -1;
}

static int ending_common_hook(uint8_t *w, unsigned h, const CtRaceIo *io)
{
    switch (h) {
    case 0x380B:
        CtSeqOamHigh3870(w);
        (void)CtSeqVisual(io, w, CT_SEQ_VISUAL_HOOK, h, 0);
        bank_store16(w, 0x11, 0);
        bank_store16(w, 0x13, 0x900);
        return 1;
    case 0x3843:
        memset(w + 0x700, 0xE0, 0x200);
        return 1;
    case 0x388B:
        (void)CtSeqVisual(io, w, CT_SEQ_VISUAL_CGRAM, h, 0);
        return 1;
    default:
        return 0;
    }
}

static int entry7_has(uint8_t operand)
{
    return (operand & 0x1F) == 7 && !(operand & 0x40);
}

// $7E:37FA -- the palette records' frame: FD/E39C over the twelve records at $0520
// (seq_entry3.c's).
static void entry7Objslot(uint8_t *w, const CtRaceIo *io)
{
    CtObjSlotIo o;
    memset(&o, 0, sizeof o);
    o.s = w;
    o.seq = io;
    o.colourModes = 1;
    o.rom = io ? io->rom : NULL;
    o.romLen = io ? io->romLen : 0;
    CtObjSlotService(&o);
}

void CtSeqColourAnimations(uint8_t *w, const CtRaceIo *io)
{
    entry7Objslot(w, io);
}

void CtSeqPaletteService(uint8_t *w, const CtRaceIo *io, unsigned direct_page)
{
    bank_store16(w, direct_page + 0xF0, 0x4242);
    entry7Objslot(w, io);
}

// $7E:3448 -- the overlay's RNG: `LDA $039B / INC A / STA $039B / TAX / LDA $C0FE00,X` (PHP / PLP
// around it: the caller's carry stands).
static uint8_t rng3448(uint8_t *w, const CtRaceIo *io)
{
    uint8_t x = ++w[0x039B];
    return io ? CtSeqRomByte(io, 0xFE00 + x) : 0;
}

// $7E:65AE -- one sparkle drawn anew, its record at X: x = rnd & 7F + 40, y = E0 while the word
// `$0044` is set (the text is up) else rnd & 7F + 30, the delay rnd & 3F + 1, the frame count 0A,
// the step 04. Every caller enters with the carry clear
// ($6598 / $65DD: the loop's `CLC / ADC #0008` before each record, and the first record's the
// script's yield or the dispatcher's `CPX #0020`), and no ADC here can carry out (7F + 40 + 0, 7F +
// 30 + 0).
static void entry7Spark(uint8_t *w, unsigned x, const CtRaceIo *io)
{
    w[x + 0] = (uint8_t)((rng3448(w, io) & 0x7F) +
                         0x40); // 65AE JSR $3448 / AND #7F / ADC #40 / STA $0000,X
    if (bank_load16(w, 0x0044)) {
        w[x + 1] = 0xE0; // 65B8 LDA #E0 / LDY $0044 / BNE (16-bit Y)
    } else {
        w[x + 1] = (uint8_t)((rng3448(w, io) & 0x7F) + 0x30); // 65BF JSR $3448 / AND #7F / ADC #30
    }
    w[x + 2] = (uint8_t)((rng3448(w, io) & 0x3F) + 1); // 65C9 JSR $3448 / AND #3F / INC A
    w[x + 3] = 0x0A;                                   // 65D2
    w[x + 4] = 0x04;                                   // 65D7
}

// $7E:65DD -- the sparkles' frame (M = 8): for each of the 24 records at $0C00, a delay counts down
// first; then the step $0004 counts 4 frames a frame of $0003, and a record whose frame count
// reaches 0 is drawn anew. A record still alive is drawn (C3/0DBC from the descriptor at $6640,
// whose first byte is its frame: (0A - $0003) | 80 -- the picture's).
static void entry7Sparkles(uint8_t *w, const CtRaceIo *io)
{
    int draw = io != NULL;
    bank_store16(w, 0x0015, 0);
    bank_store16(w, 0x0017, 0);                      // 65DF LDX #0000 / STX $15 / STX $17
    for (unsigned x = 0x0C00; x != 0x0CC0; x += 8) { // 65E6 .. 663D
        if (w[x + 2]) {
            w[x + 2]--;
            continue;
        } // 65E9 LDA $0002,X / BEQ / DEC
        if (--w[x + 4] == 0) { // 65F3 DEC $0004,X / BNE
            w[x + 4] = 0x04;   // 65FB
            if (--w[x + 3] == 0) {
                entry7Spark(w, x, io);
                continue;
            } // 6600 DEC $0003,X / BNE / JSR $65AE
        }
        w[0x0015] = w[x + 0];
        w[0x0017] = w[x + 1]; // 660D-6615
        w[0x6640] =
            (uint8_t)((0x0A - w[x + 3]) | 0x80); // 6617 LDA #0A / SEC / SBC $0003,X / ORA #80 / STA
        if (draw) {
            CtSeqOam0DBC(w, 0x6640); // 6629 JSL C3/0DBC (the picture's)
        }
    }
}

// $7E:6439 -- the WRAM palette fade (D = $0300): every 16 frames (`LDA $08 / AND #0F`; $6422 makes
// it #1F), while $0366 counts down, each of the $0364 colours at ($0362) steps one unit per
// component toward the one at ($0360). The scratch $03F0 / $03F2 / $03FE is the routine's own.
void CtSeqPalFade6439(uint8_t *w)
{
    if (w[0x0008] & w[0x643E]) {
        return; // 643B LDA $08 / AND #0F (the operand at $643E)
    }
    if (!w[0x0366]) {
        return; // 6445 LDA $66 / BEQ
    }
    w[0x0366]--;                                                     // 6449 DEC $66
    unsigned x = bank_load16(w, 0x0360), y = bank_load16(w, 0x0362); // 644F LDX $60 / LDY $62
    bank_store16(w, 0x03FE, bank_load16(w, 0x0364));                 // 6453 LDA $64 / STA $FE
    do {
        unsigned s = bank_load16(w, x), d = bank_load16(w, y); // (B = K = 7E: PHK / PLB)
        unsigned t = s & 0x001F, c = d & 0x001F;               // 6457-6465
        bank_store16(w, 0x03F0, t);
        if (c != t) {
            c = ((int)c - (int)t) > 0 ? c - 1 : c + 1; // 6467 BEQ / BPL DEC / INC
        }
        bank_store16(w, 0x03F2, c);
        t = s & 0x03E0;
        unsigned g = d & 0x03E0; // 6471-647C
        bank_store16(w, 0x03F0, t);
        if (g != t) {
            g = ((int)g - (int)t) > 0 ? g - 0x20 : g + 0x20; // 6481-648C
        }
        bank_store16(w, 0x03F2, g | bank_load16(w, 0x03F2)); // 648F ORA $F2 / STA $F2
        t = s & 0x7C00;
        unsigned b = d & 0x7C00; // 6493-649E
        bank_store16(w, 0x03F0, t);
        if (b != t) {
            b = ((int)b - (int)t) > 0 ? b - 0x0400 : b + 0x0400; // 64A3-64AE
        }
        bank_store16(w, y, b | bank_load16(w, 0x03F2)); // 64B1 ORA $F2 / STA $0000,Y
        x = (x + 2) & 0xFFFF;
        y = (y + 2) & 0xFFFF;                                // 64B6-64B9
        bank_store16(w, 0x03FE, bank_load16(w, 0x03FE) - 1); // 64BA DEC $FE / BNE
    } while (bank_load16(w, 0x03FE));
}

// $7E:63D5 -- the end, waiting for the pad (M = 16): `LDA $02 / BEQ`; then `81 40` through $377E
// (LDA #0081 / STA $1E00, LDX #0040 / STX $1E01), the fade-out $3495 added to the list ($395E: the
// first empty slot of $0920) and the slot handed to $63F5. $63F5: `DEC $0399` (16-bit, the setup's
// 0080) and at 0 `JML $00FF00`.
static unsigned entry7End(uint8_t *w, unsigned t, const CtRaceIo *io)
{
    if (t == 0x63D5) {
        if (!bank_load16(w, 0x0002)) {
            return t; // 63D5 LDA $02 / BEQ -> RTS
        }
        bank_store16(w, 0x1E00, 0x0081);
        bank_store16(w, 0x1E01, 0x0040); // 63D9-63E2
        if (io && io->post) {
            io->post(io->ctx); // 63E5 JSR $377E
        }
        for (unsigned x = 0; x < 0x20; x += 2) { // 63E8 LDX #3495 / JSR $395E
            if (!bank_load16(w, 0x0920 + x)) {
                bank_store16(w, 0x0920 + x, 0x3495);
                break;
            }
        }
        return 0x63F5; // 63EE LDX #63F5 / JMP $39B1
    }
    bank_store16(w, 0x0399, bank_load16(w, 0x0399) - 1); // 63F5 DEC $0399
    if (!bank_load16(w, 0x0399)) {
        ending_state(io)->reset = 1; // 63F8 BNE / 63FA JML $00FF00
    }
    return t;
}

// The script's `F0` calls ($0AF0 -> JSL $37F3 -> JSR ($00F0,X)).
static int entry7Call(uint8_t *w, unsigned page, unsigned tgt, const CtRaceIo *io)
{
    (void)page;
    (void)io;
    switch (tgt) {
    case 0x63FE:
    case 0x6403: // the WRAM palette fade's arm (6403: entry 8's)
        bank_store16(w, 0x0360,
                     tgt == 0x63FE ? 0xB7B4
                                   : 0xB5B4); // 63FE LDA #B7B4 / 6403 LDA #B5B4 / STA $0360
        bank_store16(w, 0x038E, 0x0808);      // 6409
        bank_store16(w, 0x0362, 0x2240);      // 640F
        bank_store16(w, 0x0366, 0x0020);      // 6415
        bank_store16(w, 0x0364, 0x00C0);      // 641B
        return 0;
    case 0x6422: // the fade's second target, at half the rate
        bank_store16(w, 0x0360, 0xB5B4);
        bank_store16(w, 0x0366, 0x0020); // 6422-642B
        w[0x643E] = 0x1F;                // 6430 LDA #1F / STA $7E643E (6439's AND #0F)
        return 0;
    case 0x5DB4: // palette record 0's fade (the title's "(c)" one)
        w[0x0520] = 0x50;
        w[0x0521] = 0xC0;
        w[0x0522] = 0x10;
        w[0x0523] = 0x04;
        w[0x0524] = 0;
        w[0x0525] = 0x01;
        w[0x0526] = 0;
        w[0x0527] = 0;
        w[0x0528] = 0xFF; // 5DBA-5DE2
        return 0;
    }
    return -1;
}

static unsigned entry7Task(uint8_t *w, unsigned slot, unsigned t, const CtRaceIo *io)
{
    switch (t) {
    case 0x3749:
        if (CtSeqScript(w, 0x0A00, io, entry7Call) < 0) {
            CtSeqFault(io, bank_load16(w, 0x0A00 + 0x20), CT_SEQ_FAULT_SCRIPT);
        }
        return t;
    case 0x3754:
        if (CtSeqScript(w, 0x0B00, io, entry7Call) < 0) {
            CtSeqFault(io, bank_load16(w, 0x0B00 + 0x20), CT_SEQ_FAULT_SCRIPT);
        }
        return t;
    case 0x347A:
    case 0x3495:
    case 0x34E3:
        return CtSeqTaskFade(w, slot, t, io);
    case 0x37FA:
        bank_store16(w, 0x00F0, 0x4242);
        entry7Objslot(w, io);
        return t; // `LDX $4202` reads the open bus ($42), as entry 3
    case 0x65DD:
        entry7Sparkles(w, io);
        return t;
    case 0x6439:
        CtSeqPalFade6439(w);
        return t;
    case 0x63D5:
    case 0x63F5:
        return entry7End(w, t, io);
    default: // 64BF: the text's sprites (the picture's)
        if (t == 0x64BF) {
            ending_text(w, 0x6644, io);
        } else {
            CtSeqFault(io, t, CT_SEQ_FAULT_TASK);
        }
        return t;
    }
}

static unsigned entry7Hook(uint8_t *w, unsigned slot, unsigned h, const CtRaceIo *io)
{
    (void)slot;
    return ending_picture_hook(w, slot, h, io);
}

static int entry7_open(uint8_t *w, uint8_t operand, const CtRaceIo *io)
{
    if (!entry7_has(operand)) {
        return -1;
    }
    if (CtSeqStageBegin(w, operand, io) < 0) {
        return -1;
    }
    ending_state(io)->reset = 0;
    ending_state(io)->song_hold = 0;
    // $7E:6248 -- the setup. Its VRAM packets ($3691 / C3/0557), the CGRAM shadow it builds ($8772,
    // the copy $38AF), the DMAs and the PPU are the picture's; what the logic reads, in order:
    if (io != NULL) {
        CtSeqVisual(io, w, CT_END_VISUAL_ENTRY7_SETUP_A, 0x6248,
                    0); // 6248-62EB: the picture's loads (seq_entry7pic.c)
    }
    bank_store16(w, 0x0A20,
                 (operand & 0x0F) == 8 ? 0x63A6
                                       : 0x633D); // 62D7-62E8 (`LDA $0384 / AND #000F / CMP #0008`)
    if (CtSeqScript(w, 0x0A00, io, entry7Call) < 0) {
        return -1; // 62F0 JSR $3749 -- page A runs once in the setup
    }
    for (unsigned x = 0x0C00; x != 0x0CC0; x += 8) {
        entry7Spark(w, x, io); // 62FA JSR $6598 (the carry clear: see 65AE)
    }
    for (unsigned y = 0; y < 0x90; y += 0x0C) {
        w[0x0520 + y] = 0; // 62FD JSL $FD:FFEE -> FD/E275
    }
    if (io != NULL) {
        CtSeqVisual(io, w, CT_END_VISUAL_ENTRY7_SETUP_B, 0x6301, 0);
    } // 6301-6333: the registers
    bank_store16(w, 0x0399, 0x0080); // 6336 LDX #0080 / STX $0399
    // $7E:300D .. 301E: $388B, $31B0, JSL C3/08D0 (one NMI, run here, without C3/09A4), NMI on, STZ
    // $00, STZ $0392
    if (io != NULL) {
        CtSeqVisual(io, w, CT_SEQ_VISUAL_CGRAM, 0x388B, 0); // 300D JSR $388B
    }
    CtSeqStageNmiHooks(w, 0, io, (io != NULL) ? entry7Hook : NULL, entry7Task);
    bank_store16(w, 0x0000, 0);
    bank_store16(w, 0x0392, 0);
    return 0;
}

static int entry7_frame(uint8_t *w, uint16_t joy, const CtRaceIo *io)
{
    int st = CtSeqStageNmiHooks(w, joy, io, (io != NULL) ? entry7Hook : NULL, entry7Task);
    if (ending_state(io)->reset) {
        return 2;
    }
    if (st != 2) {
        ending_state(io)->song_hold = CtSeqStageSongTick(w, io, ending_state(io)->song_hold);
    }
    return st;
}

static void entry7_close(uint8_t *w, const CtRaceIo *io)
{
    CtSeqStageEnd(w, io);
}

enum { ENTRY_STARS = 13 };

static int stars_has(uint8_t operand)
{
    return !(operand & 0x40) && (operand & 0x1F) == ENTRY_STARS;
}

static int ending_has(uint8_t operand)
{
    unsigned e = operand & 0x1F;
    return !(operand & 0x40) && (e == 10 || e == 11 || e == 14 || e == 15);
}

// The scripts' inline calls (op `F0`, C3/0C51 -> JSL $7E:37F3 -> JSR ($00F0)). Most only draw: 8790
// / 87CC load the world (87CC is page A's first op in `FF 2B`), 9919 copies $0064 into the HDMA
// table ($64D6 / $64DA), 9FC8 / 9FEA set two colour animations ($052C.. / $0538..), 98F6 / 98FB /
// 9900 a palette transfer ($0360-$0366), 8DF3 / 96FB / 9702 / 9F8A the last screens' palettes and
// layers. The backdrop reloads of the last screens also reset the stage's lists, and that is logic:
// $7E:7EF8 copies 32 bytes of $D2:0000 (zeros) over the task list $0920 and $7E:7F05 16 over the
// hooks $0940 -- the script re-adds what it wants right after (`gosub $9325`) -- and they set
// $038C. 8CD0 is where entry 15 leaves entry 14's path.
static void endingClearTasks(uint8_t *w)
{
    memset(w + 0x0920, 0, 0x20);
} // $7E:7EF8 `MVN $7E,$D2` (LDA #001F)

static void endingClearHooks(uint8_t *w)
{
    memset(w + 0x0940, 0, 0x10);
} // $7E:7F05 `MVN $7E,$D2` (LDA #000F)

static void endingCopies(uint8_t *w, unsigned src)
{ // 9903 (M = 16): the palette fade's request ($6439)
    bank_store16(w, 0x0360, src);
    bank_store16(w, 0x0362, 0x2200);
    bank_store16(w, 0x0366, 0x0020);
    bank_store16(w, 0x0364, 0x0070);
}

static int endingCall(uint8_t *w, unsigned page, unsigned tgt, const CtRaceIo *io)
{
    const CtRaceIo *pic = io;
    switch (tgt) {
    case 0x87CC:
    case 0x8790:
        if (pic) {
            CtSeqVisual(io, w, CT_END_VISUAL_CALL, tgt, page);
        }
        return 0; // the world's loads (the picture's)
    case 0x9702:
        memmove(w + 0x2200, w + 0xC995, 0x0101);
        return 0; // 9702 LDX #C995 / LDY #2200 / LDA #0100 / MVN $7E,$7E
    case 0x96FB:
        bank_store16(w, 0x3024, 0x3176);
        return 0; // 96FB: the main loop's call back to the RTS
    case 0x9F8A:  // 9F8A (16-bit X): colour animation $0520, the last fade
        bank_store16(w, 0x0527, 0xFF00);
        bank_store16(w, 0x0520, 0x0050);
        bank_store16(w, 0x0521, 0x0FE1);
        bank_store16(w, 0x0523, 0x0001);
        bank_store16(w, 0x0525, 0x0001);
        return 0;
    case 0x9919:
        w[0x64D6] = w[0x0064];
        w[0x64DA] = w[0x0065];
        return 0; // 991B: the credits' pen, into $64CA's operands
    case 0x996F: // 996F LDA $006A / AND #00FF / BEQ, else LDA #9415 / STA $20 (D = the page)
        if (w[0x006A]) {
            bank_store16(w, page + 0x20, 0x9415);
        }
        return 0;
    case 0x9FA9: // 9FA9 (16-bit X): colour animation $0520, "The End" from white
        bank_store16(w, 0x0527, 0x00E0);
        bank_store16(w, 0x0520, 0x0040);
        bank_store16(w, 0x0521, 0x0F11);
        bank_store16(w, 0x0523, 0x0001);
        bank_store16(w, 0x0525, 0x0001);
        return 0;
    case 0x9FC8: // 9FC8 (8-bit A): colour animation $052C, a fade
        bank_store16(w, 0x0533, 0xFF00);
        w[0x052C] = 0x50;
        bank_store16(w, 0x052D, 0x4001);
        bank_store16(w, 0x052F, 0x0001);
        bank_store16(w, 0x0531, 0x0002);
        return 0;
    case 0x9FEA: // 9FEA: colour animation $0538
        bank_store16(w, 0x053F, 0xFF00);
        w[0x0538] = 0x50;
        bank_store16(w, 0x0539, 0x3F41);
        bank_store16(w, 0x053B, 0x0001);
        bank_store16(w, 0x053D, 0x0002);
        return 0;
    case 0x98F6:
        endingCopies(w, 0xC995);
        return 0;
    case 0x98FB:
        endingCopies(w, 0xCA95);
        return 0;
    case 0x9900:
        endingCopies(w, 0xCB95);
        return 0;
    }
    switch (tgt) {
    case 0x8A01:
        endingClearTasks(w);
        endingClearHooks(w);
        w[0x038C] = 0x01; // 8A02 / 8A05, 8AD0 LDA #01 / STA $038C
        if (pic) {
            CtSeqVisual(io, w, CT_END_VISUAL_CALL, tgt, page);
        }
        return 0;
    case 0x8AF5:
        endingClearTasks(w);
        endingClearHooks(w);
        w[0x038C] = 0x0F; // 8AF6 / 8AF9, 8B15 LDA #0F / STA $038C
        if (pic) {
            CtSeqVisual(io, w, CT_END_VISUAL_CALL, tgt, page);
        }
        return 0;
    case 0x8BAF:
        endingClearTasks(w);
        endingClearHooks(w);
        w[0x038C] = 0x00;           // 8BB0 / 8BB3, 8BC3 (A = $0000, TCD)
        CtSeqStars5777(w, 0x80, 0); // 8BCB JSR $5777: A = $80 (8BC6), the carry the `F0` op's
        if (pic) {
            CtSeqVisual(io, w, CT_END_VISUAL_CALL, tgt,
                        page); //   dispatch left clear (C3/0B6F ASL of op & 0F)
        }
        return 0;
    case 0x8C14:
        endingClearTasks(w);
        endingClearHooks(w);
        w[0x038C] = 0x00; // 8C15 / 8C18, 8C28 (A = $0000, TCD)
        if (pic) {
            CtSeqVisual(io, w, CT_END_VISUAL_CALL, tgt, page);
        }
        return 0;
    case 0x8CD0: // 8CD1 JSR $7EF8 (the tasks only)
        endingClearTasks(w);
        if ((w[0x0384] & 0x0F) == 0x0F) {
            bank_store16(w, 0x0A20, 0x9315);
            return 0;
        } // 8CE0 LDA $0384 / AND #0F / CMP #0F / BNE: entry
        if (pic) {
            CtSeqVisual(io, w, CT_END_VISUAL_CALL, tgt,
                        page); //   15's end (8CE9 LDX #9315 / STX $0A20 -- the IP the
        }
        return 0; //   call returns to)
    case 0x8DF3:  // the last screen's planet:
        if (pic) {
            CtSeqVisual(io, w, CT_END_VISUAL_CALL, tgt,
                        page); //   (8DFA-8E17: its palettes, the picture's)
        }
        memset(w + 0x23C0, 0, 0x20); //   8E26 MVN $7E,$D2 (a palette row)
        bank_store16(w, 0x71, 0x00E0);
        bank_store16(w, 0x73, 0x0080);
        bank_store16(w, 0x75, 0x0080); //   8E2C .. 8E3E: the pan that
        bank_store16(w, 0x77, 0x0080);
        bank_store16(w, 0x79, 0x0080); //   task $9A0C runs out
        return 0;
    default:
        return -1;
    }
}

// ---- the two tasks that write the script pages' registers ----
// (Everything else the scripts' registers hold comes from the scripts themselves; these two tasks
// are why page A's r2 and page B's r1 / r2 move on frames no script op runs.)

// $7E:90C1 -- page A's r2 turns by page B's r8: `LDA $0A04 / CLC / ADC $0B10 / AND #03FF / STA
// $0A04` (an angle, 0-$3FF).
static void task90C1(uint8_t *w)
{
    bank_store16(w, 0x0A04, (bank_load16(w, 0x0A04) + bank_load16(w, 0x0B10)) & 0x03FF);
}

// $7E:3465 / $7E:3461 -- the overlay's sine and cosine (seq_race.h CtSeqSine).
static unsigned sine3465(const CtRaceIo *io, unsigned a)
{
    return CtSeqSine(io, a);
}

// $7E:33D6 -- the signed product $F0 * $F2 into $F4-$F7 (D = the page): the sign of $F0 ^ $F2 kept,
// both made positive, then $7E:31BF's unsigned 16 x 16 (seq_race.h CtSeqMul31BF), and the 32-bit
// result negated if the sign was set.
void CtSeqMul33D6(uint8_t *w, unsigned d)
{
    unsigned f0 = bank_load16(w, d + 0xF0), f2 = bank_load16(w, d + 0xF2);
    int negr = ((f0 ^ f2) & 0x8000) != 0;
    if (f0 & 0x8000) {
        f0 = ((f0 ^ 0xFFFF) + 1) & 0xFFFF;
    }
    if (f2 & 0x8000) {
        f2 = ((f2 ^ 0xFFFF) + 1) & 0xFFFF;
    }
    bank_store16(w, d + 0xF0, f0);
    bank_store16(w, d + 0xF2, f2);
    CtSeqMul31BF(w, d); // 31BF
    if (negr) {         // 33F6 CLC / EOR #FFFF / ADC #0001 ...
        unsigned lo = (bank_load16(w, d + 0xF4) ^ 0xFFFF) + 1, c = lo > 0xFFFF;
        bank_store16(w, d + 0xF4, lo);
        bank_store16(w, d + 0xF6,
                     (bank_load16(w, d + 0xF6) ^ 0xFFFF) + c); // ... EOR #FFFF / ADC #0000
    }
}

// $7E:992A -- page B's orbit (D = $0B00): r1 = (sin r5 * r8)'s bits 12-27 + $80, r2 = (cos r5 *
// r8)'s bits 13-28 + $70, and the main thread's $004E from -r5 (8921: the world's angle, the
// picture's). The carries are the ROM's: `SBC #0300` takes the one `ADC #0070` left, 8921's `ADC
// #1200` the last `ASL`'s.
static void task992A(uint8_t *w, const CtRaceIo *io)
{
    const unsigned d = 0x0B00;
    bank_store16(w, d + 0xF0,
                 sine3465(io, bank_load16(w, d + 0x0A))); // 992E LDA $0A / JSR $3465 / STA $F0
    bank_store16(w, d + 0xF2, bank_load16(w, d + 0x10));  // 9935 LDA $10 / STA $F2
    CtSeqMul33D6(w, d);
    bank_store16(w, d + 0x02,
                 ((bank_load16(w, d + 0xF5) >> 4) + 0x0080) &
                     0xFFFF); // 993C LDA $F5 / LSR x4 / CLC / ADC #0080 / STA $02
    bank_store16(
        w, d + 0xF0,
        sine3465(io, bank_load16(w, d + 0x0A) + 0x0100)); // 9948 LDA $0A / JSR $3461 / STA $F0
    bank_store16(w, d + 0xF2, bank_load16(w, d + 0x10));
    CtSeqMul33D6(w, d);
    unsigned s =
        (bank_load16(w, d + 0xF5) >> 5) + 0x0070; // 9956 LDA $F5 / LSR x5 / CLC / ADC #0070
    unsigned c = s > 0xFFFF;
    bank_store16(w, d + 0x04, s & 0xFFFF); // 9961 STA $04
    unsigned a =
        ((bank_load16(w, d + 0x0A) ^ 0xFFFF) + 1) & 0xFFFF; // 9963 LDA $0A / EOR #FFFF / INC A
    a = (a - 0x0300 - (1 - c)) & 0xFFFF;                    // 9969 SBC #0300
    a &= 0x03E0;                                            // 8921 AND #03E0
    for (int k = 0; k < 5; k++) {
        c = (a >> 15) & 1;
        a = (a << 1) & 0xFFFF;
    } // ASL x5
    bank_store16(w, 0x004E, (a + 0x1200 + c) & 0xFFFF); // 8929 ADC #1200 / STA $004E
}

// $7E:99B5 (D = 0) -- `$6D` / `$6F` = sin / cos of `$08` x 4 / x 2 times `$6B` (|sine| x `$6B` by
// $31BF, its bits 8-23, the sign put back).
static void task99B5(uint8_t *w, const CtRaceIo *io)
{
    unsigned fe = (bank_load16(w, 0x08) << 1) & 0xFFFF;
    bank_store16(w, 0xFE, fe); // 99B5 LDA $08 / ASL / STA $FE
    for (int k = 0; k < 2; k++) {
        unsigned s = k ? sine3465(io, fe + 0x0100)
                       : sine3465(io, (fe << 1) & 0xFFFF); // 99BA ASL / JSR $3465; 99D9 JSR $3461
        int neg = (s & 0x8000) != 0;
        bank_store16(w, 0xF0, neg ? ((s ^ 0xFFFF) + 1) & 0xFFFF : s);
        bank_store16(w, 0xF2, bank_load16(w, 0x6B));
        CtSeqMul31BF(w, 0);
        unsigned a = bank_load16(w, 0xF5);
        if (neg) {
            a = ((a ^ 0xFFFF) + 1) & 0xFFFF;
        }
        bank_store16(w, k ? 0x6F : 0x6D, a);
    }
}

// $7E:9D48 (the data bank $7E) -- every 8th frame the twinkle: four pairs of colours swapped in the
// CGRAM shadow ($2228/$222A, $2222/$2224, $221A/$225A, $221C/$225C) and the same four in the
// palette's copy at $2000.
static void task9D48(uint8_t *w)
{
    static const uint16_t pr[8][2] = {{0x2228, 0x222A}, {0x2222, 0x2224}, {0x221A, 0x225A},
                                      {0x221C, 0x225C}, {0x2028, 0x202A}, {0x2022, 0x2024},
                                      {0x201A, 0x205A}, {0x201C, 0x205C}};
    if (bank_load16(w, 0x08) & 0x0007) {
        return; // 9D48 LDA $08 / AND #0007 / BNE
    }
    for (int i = 0; i < 8; i++) {
        unsigned a = bank_load16(w, pr[i][0]);
        bank_store16(w, pr[i][0], bank_load16(w, pr[i][1]));
        bank_store16(w, pr[i][1], a);
    }
}

// $7E:9C58 (D = 0) -- ENTRY 10's SPRITE: its frame anew when `$A3` changed (`$A5`, the hook $9CE2
// added, C3's $3974); at x =
// -(page B's r1 + `$6D`), y = -(r2 + `$6F`), the window's HDMA bytes from them and the size `$AB` /
// `$AC`; every 4th frame
// (`$A9`) the next of three tiles (`$A7`) written into the list's own bytes $A0F6 / $A0FA; then the
// list $9D27 + ($A3 & 3) x 8 through $A03D (the picture's).
static void task9C58(uint8_t *w, const CtRaceIo *io)
{
    bank_store16(w, 0x15, 0);
    bank_store16(w, 0x17, 0); // 9C58 STZ $15 / STZ $17 (16-bit)
    if (w[0xA3] != w[0xA5]) { // 9C5E LDA $A3 / CMP $A5 / BEQ
        w[0xA5] = w[0xA3];
        unsigned x = 0;
        while (x < 0x10 && bank_load16(w, 0x0940 + x)) {
            x += 2; // 9C66 LDX #9CE2 / JSR $3974
        }
        if (x < 0x10) {
            bank_store16(w, 0x0940 + x, 0x9CE2);
        }
    }
    unsigned t = (unsigned)w[0x0B02] + w[0x6D];     // 9C6C CLC / ADC $6D
    uint8_t a = (uint8_t)(((t & 0xFF) ^ 0xFF) + 1); // EOR #FF / INC A
    w[0x15] = a;
    w[0x9077] = w[0x907A] = a;
    t = (unsigned)a + w[0xAB]; // 9C7F CLC / ADC $AB
    w[0x9078] = w[0x907B] = (uint8_t)t;
    t = (unsigned)w[0x0B04] + w[0x6F]; // 9C8A CLC / ADC $6F
    a = (uint8_t)(((t & 0xFF) ^ 0xFF) + 1);
    w[0x17] = a;
    int c = a & 1;
    a >>= 1;
    w[0x9070] = a;
    w[0x9073] = (uint8_t)(a + c); // 9C95 LSR A / ADC #00
    a = w[0xAC];
    c = a & 1;
    a >>= 1;
    w[0x9076] = a;
    w[0x9079] = (uint8_t)(a + c); // 9CA0
    if (++w[0xA9] == 4) {         // 9CAD INC $A9 / CMP #04
        w[0xA9] = 0;
        uint8_t n = (uint8_t)(w[0xA7] + 1);
        if (!((uint8_t)(n - 3) & 0x80)) {
            n = 0; // 9CB7 INC A / CMP #03 / BMI
        }
        w[0xA7] = n;
        w[0xA0F6] = (uint8_t)((n << 2) | 0xE0);
        w[0xA0FA] = (uint8_t)(w[0xA0F6] + 2); // 9CC2 ASL / ASL / ORA #E0, INC / INC
    }
    if (io != NULL) {
        CtSeqVisual(io, w, CT_END_VISUAL_SPRITE_LIST,
                    bank_load16(w, 0x9D27 + ((unsigned)(w[0xA3] & 3) << 3)),
                    CT_END_LIST_WITHIN_PICTURE); // 9CDB LDA $9D27,X / JMP $A03D
    }
}

// $7E:891B -- the main thread's `$004E` from page A's r5: ((r5 + $10) & $3E0) << 5, + $1200 (the
// dispatcher's carry clear).
static void task891B(uint8_t *w)
{
    bank_store16(w, 0x004E,
                 ((((bank_load16(w, 0x0A0A) + 0x0010) & 0x03E0) << 5) + 0x1200) & 0xFFFF);
}

// $7E:37FA -- the object slots' service (FD/FFF7: the colour animations $0520..), `LDX $4202 / STX
// $F0` the open bus around it.
static void task37FA(uint8_t *w, const CtRaceIo *io)
{
    bank_store16(w, 0x00F0, 0x4242);
    CtObjSlotIo o;
    memset(&o, 0, sizeof o);
    o.s = w;
    o.seq = io;
    o.colourModes = 1;
    o.rom = io ? io->rom : NULL;
    o.romLen = io ? io->romLen : 0;
    CtObjSlotService(&o);
}

// $7E:999C -- the star screen's frame: once, the first 64 sprites kept for the stars (`$11` < $100:
// $3870's high-table byte, `$11` = $100, `$13` = $0910), then entry 4's $579B -- X = 4 after $3870
// (else the task's slot), the carry set (3870's `CPX #0004`, or `CMP #0100`).
static void task999C(uint8_t *w, unsigned slot)
{
    unsigned x = slot;
    if ((bank_load16(w, 0x11) - 0x0100) & 0x8000) { // 999C LDA $11 / CMP #0100 / BPL
        CtSeqOamHigh3870(w);
        x = 4; // 99A3 JSR $3870
        bank_store16(w, 0x11, 0x0100);
        bank_store16(w, 0x13, 0x0910);
    }
    CtSeqStars579B(w, x, 1); // 99B2 JMP $579B
}

// $7E:997D -- the last screens' page B (D = $0B00): r2 = sin r5 >> 6, r0 = cos r5 >> 6 (logical
// shifts of the 16-bit value).
static void task997D(uint8_t *w, const CtRaceIo *io)
{
    bank_store16(w, 0x0B04,
                 sine3465(io, bank_load16(w, 0x0B0A)) >>
                     6); // 9981 LDA $0A / JSR $3465 / LSR x6 / STA $04
    bank_store16(w, 0x0B00,
                 sine3465(io, bank_load16(w, 0x0B0A) + 0x0100) >>
                     6); // 998E LDA $0A / JSR $3461 / LSR x6 / STA $00
}

// $7E:64CA's walk over one credits page (D = 0, DB = $7E): from X, a byte at a time -- `00 x y`
// places the pen (two bytes more), `2F` is a new line, `20` a space, anything else a glyph (drawn:
// the picture's) -- to the `40` that ends the page. Returns X past the `40`, as 64C5 leaves it.
static unsigned creditsPageEnd(const uint8_t *w, unsigned x)
{
    for (int guard = 0; guard < 0x10000; guard++) {
        uint8_t b = w[x & 0xFFFF];
        x = (x + 1) & 0xFFFF; // 64DD LDA $0000,X / INX
        if (b == 0x40) {
            return x; // 64E1 CMP #40 / BEQ -> 64C5
        }
        if (b == 0x00) {
            x = (x + 2) & 0xFFFF; // 64E5 .. 64F5: the pen's x and y
        }
    }
    return x;
}

// $7E:9B4F -- THE CREDITS' PAGER (M = 16): $85 pages left, $83 the phase (odd: a page up; even: the
// gap), $81 the frames left in it, $7D / $7F the two lengths. On an odd phase it draws the page at
// $0382 (64CA) every frame and, once the screen is fully lit ($038D = $0F), counts $81 down (at $20
// the page's fade-out colours, 9B99); at 0 the next phase, and the page's end becomes $0382 -- or,
// past the last page ($AB1A), the task removes itself. On an even phase it counts the gap and
// starts the next page's fade-in colours (9B94). The colour animation slot it writes is
// $0520-$0528.
static void creditsColours(uint8_t *w, unsigned x)
{ // 9B9C .. 9BB4 (16-bit stores, in this order)
    bank_store16(w, 0x0527, x);
    bank_store16(w, 0x0520, 0x0050);
    bank_store16(w, 0x0521, 0x04F0);
    bank_store16(w, 0x0523, 0x0008);
    bank_store16(w, 0x0525, 0x0001);
}

static unsigned task9B4F(uint8_t *w, unsigned t, const CtRaceIo *io)
{
    if (!bank_load16(w, 0x85)) {
        return t; // 9B4F LDA $85 / BNE / RTS
    }
    if (bank_load16(w, 0x83) & 1) {                             // 9B54 LDA $83 / LSR A / BCC
        unsigned x = creditsPageEnd(w, bank_load16(w, 0x0382)); // 9B59 LDX $0382 / JSR $64CA
        if (io != NULL) {
            CtSeqVisual(io, w, CT_END_VISUAL_PAGE, bank_load16(w, 0x0382), 0);
            ending_text(w, bank_load16(w, 0x0382), io); //   (its sprites: the picture's)
        }
        if ((bank_load16(w, 0x038D) & 0x000F) != 0x000F) {
            return t; // 9B5F AND #000F / CMP #000F / BNE
        }
        bank_store16(w, 0x81, bank_load16(w, 0x81) - 1); // 9B6A DEC $81
        if (bank_load16(w, 0x81)) {                      // 9B6C BNE -> 9B82
            if (bank_load16(w, 0x81) == 0x0020) {
                creditsColours(w, 0x00FF); // 9B84 CMP #0020 / BEQ -> 9B99
            }
            return t;
        }
        bank_store16(w, 0x85, bank_load16(w, 0x85) - 1); // 9B6E DEC $85
        bank_store16(w, 0x83, bank_load16(w, 0x83) + 1); // 9B70 INC $83
        bank_store16(w, 0x81, bank_load16(w, 0x7D));     // 9B72 LDA $7D / STA $81
        if (!(((x - 0xAB1A) & 0xFFFF) & 0x8000)) {
            return 0; // 9B76 CPX #AB1A / BMI -> 9B7E, else JMP $39A7
        }
        bank_store16(w, 0x0382, x); // 9B7E STX $0382
        return t;
    }
    bank_store16(w, 0x81, bank_load16(w, 0x81) - 1); // 9B8A DEC $81 / BNE -> RTS
    if (bank_load16(w, 0x81)) {
        return t;
    }
    bank_store16(w, 0x81, bank_load16(w, 0x7F));     // 9B8E LDA $7F / STA $81
    bank_store16(w, 0x83, bank_load16(w, 0x83) + 1); // 9B92 INC $83
    creditsColours(w, 0xFF00);                       // 9B94 LDX #FF00 / BRA 9B9C
    return t;
}

// $7E:9E7B -- "The End"'s rolling text (M = 16, D = 0): every 16th frame (or every frame while $AD
// is set) it clears the line buffer $1414-$1433 and copies the next line of the text at $4A into
// $141C.. through the WRAM port (`20` a blank, `00 a b` skipped, each code less $40), to the `/`
// that ends it -- $4A past it, $48 the next tilemap row (+$20, in $4800-$4BE0). At the `\` that
// ends the text: `INC $6A`, the hook $9EFC out ($3949), the task out ($39A7). The scroll $46 (9ED6:
// +8 with $AD, else +1 on frames the PPU's field bit `$213F` bit 7 is set) is the picture's (stage
// 2).
static void scroll9ED6(uint8_t *w, const CtRaceIo *io)
{
    if (w[0xAD]) {
        bank_store16(w, 0x46,
                     bank_load16(w, 0x46) +
                         0x0008); // 9ED8 LDA $AD / AND #00FF / BNE; 9EE8 CLC / ADC #0008
    } else if (io && io->field && io->field(io->ctx)) {
        bank_store16(w, 0x46,
                     bank_load16(w, 0x46) + 1); // 9EDF LDA $213E (16-bit) / ASL A / BCC / INC $46
    }
}

static unsigned task9E7B(uint8_t *w, unsigned t, const CtRaceIo *io)
{
    if (!bank_load16(w, 0xAD) && (bank_load16(w, 0x08) & 0x000F)) {
        scroll9ED6(w, io);
        return t;
    } // 9E7B LDA $AD / BNE; LDA $08 / AND #000F / BNE
    memset(w + 0x1414, 0, 0x20);                   // 9E86 MVN $00,$D2: 32 zeros into $1414
    unsigned x = bank_load16(w, 0x4A), o = 0x141C; // 9E99 $2181 = $141C, 9E9F LDX $4A
    for (int guard = 0; guard < 0x10000; guard++) {
        uint8_t b = w[x & 0xFFFF];
        x = (x + 1) & 0xFFFF;         // 9EA1 LDA $7E0000,X / INX
        if (b == 0x2F) {              // 9EA6 CMP #2F -> 9EC4
            bank_store16(w, 0x4A, x); // 9EC4 STX $4A
            bank_store16(w, 0x48,
                         (((bank_load16(w, 0x48) + 0x0020) & 0x03E0) + 0x4800) &
                             0xFFFF); // 9EC6 REP #21 / ADC #0020 / AND #03E0 / ADC #4800
            scroll9ED6(w, io);        // (on into 9ED6)
            return t;
        }
        if (b == 0x5C) { // 9EAA CMP #5C -> 9EF1
            w[0x6A]++;   // 9EF1 INC $6A
            for (unsigned i = 0; i < 0x1000; i += 2) {
                if (bank_load16(w, 0x0940 + i) == 0x9EFC) {
                    bank_store16(w, 0x0940 + i, 0);
                    break;
                } // 3949
            }
            return 0; // 9EF9 JMP $39A7
        }
        if (b == 0x00) {
            x = (x + 2) & 0xFFFF;
            continue;
        } // 9EB2 INX / INX
        if (b == 0x20) {
            b = 0x40; // 9EB6 CMP #20 / LDA #40
        }
        w[o & 0xFFFF] = (uint8_t)(b - 0x40);
        o++; // 9EBC SEC / SBC #40 / STA $2180
    }
    return t;
}

// $7E:9A0C -- the last screen's planet (M = 16, D = 0). Its palette window ($0350-$0367, C3/0EFA)
// and the sprite it draws (7E:3A97) are the picture; what runs it out: $71 falls by 2 a frame from
// $E0 (with $73 = $79 += 4), then $73 climbs by 1 and $79 by 3 up to $390; every frame $75 climbs
// by 1 and $77 by 3, and once $75 reaches $390 the task ends (9A9B `STZ $2132 / JMP $39A7`). And on
// the frames the PPU's field bit is set (9AB1 `SEP #20 / LDA $213F / ASL A`) it turns the planet,
// `DEC $0A04` -- eight bits, page A's r2.
static unsigned task9A0C(uint8_t *w, unsigned t, const CtRaceIo *io)
{
    unsigned a;
    // 9A0C-9A4F: the window's quad, C3/0EFA into $7E:E000 -- (`$71`, `$73` / 4 + 8), (`$71`, `$79`
    // / 4 + 9), ($FF, `$77` / 4), ($FF,
    // `$75` / 4); the 16-bit stores in the ROM's order, the 8-bit ones after.
    bank_store16(w, 0x0351, 0x7E00);
    bank_store16(w, 0x0350, 0xE000);
    bank_store16(w, 0x0367, bank_load16(w, 0x75) >> 2);
    bank_store16(w, 0x0365, bank_load16(w, 0x77) >> 2);
    bank_store16(w, 0x0363, (bank_load16(w, 0x79) >> 2) + 0x0009);
    bank_store16(w, 0x0361, (bank_load16(w, 0x73) >> 2) + 0x0008);
    w[0x0364] = 0xFF;
    w[0x0366] = 0xFF;
    w[0x0360] = w[0x71];
    w[0x0362] = w[0x71];
    CtSeqVisual(io, w, CT_END_VISUAL_QUAD, 0x0EFA, 0); // 9A4F JSL C3/0EFA
    if (bank_load16(w, 0x71)) {                        // 9A55 LDA $71 / BEQ -> 9A7E
        bank_store16(w, 0x15, bank_load16(w, 0x71) - 0x000C);
        bank_store16(w, 0x17, bank_load16(w, 0x73) >> 2); // 9A59 SEC / SBC #000C, 9A61 LSR / LSR
        if (io != NULL) {
            CtSeqVisual(io, w, CT_END_VISUAL_SPRITE_LIST, 0xA1E2,
                        0); // 9A67 JSL $7E3A97 (the planet's sprite: the picture's)
        }
        bank_store16(w, 0x71, bank_load16(w, 0x71) - 2); // 9A6E DEC $71 / DEC $71
        a = (bank_load16(w, 0x73) + 4) & 0xFFFF;
        bank_store16(w, 0x73, a);
        bank_store16(w, 0x79, a); // 9A72 .. 9A7A, BRA 9A94
    } else {
        a = bank_load16(w, 0x73);
        if (((a - 0x0390) & 0xFFFF) & 0x8000) {
            bank_store16(w, 0x73, a + 1); // 9A7E CMP #0390 / BPL
        }
        a = bank_load16(w, 0x79);
        if (((a - 0x0390) & 0xFFFF) & 0x8000) {
            bank_store16(w, 0x79, a + 3); // 9A88 CMP #0390 / BPL
        }
    }
    a = bank_load16(w, 0x75);
    if (!(((a - 0x0390) & 0xFFFF) & 0x8000)) {
        return 0; // 9A96 CMP #0390 / BMI, else STZ $2132 / JMP $39A7
    }
    bank_store16(w, 0x75, a + 1); // 9AA2 INC A / STA $75
    a = bank_load16(w, 0x77);
    if (((a - 0x0390) & 0xFFFF) & 0x8000) {
        bank_store16(w, 0x77, a + 3); // 9AA5 CMP #0390 / BPL
    }
    if (io && io->field && io->field(io->ctx)) {
        w[0x0A04]--; // 9AB3 LDA $213F / ASL A / BCC / DEC $0A04
    }
    return t;
}

// The vblank hooks' logic. They draw (the DMAs, the PPU, the HDMA tables -- stage 2); what the
// stage's logic reads from them: $7E:8D56 (the last screen's text, added by page A at `F5 08`)
// points the rolling text at its start -- 8DB7 `$4A = $B099`,
// `$48 = $FFE0` -- sets $038C = 1 (8DB2) and removes itself (8DF0 JMP $39DE).
static unsigned endingHook(uint8_t *w, unsigned slot, unsigned h, const CtRaceIo *io)
{
    const CtRaceIo *pic = io;
    switch (h) {
    case 0x8D56:
        if (pic) {
            CtSeqVisual(io, w, CT_END_VISUAL_HOOK, h,
                        slot); // its VRAM, HDMA and layers (the picture's)
        }
        w[0x038C] = 0x01;
        bank_store16(w, 0x4A, 0xB099);
        bank_store16(w, 0x48, 0xFFE0);
        return 0;
    case 0x8C05:
        memset(w + 0x0900, 0, 0x20);
        return h; // 8C05 MVN $00,$D2: the OAM's high table cleared (the stars')
    case 0x9CE2:  // entry 10's sprite frame: its DMA the picture's; the
        if (pic) {
            CtSeqVisual(io, w, CT_END_VISUAL_HOOK, h,
                        slot); //   sprite's width / height for $9C58 from the table
        }
        {
            unsigned x = (unsigned)(w[0xA3] & 3) << 3;
            w[0xAB] = w[0x9D29 + x];
            w[0xAC] = w[0x9D2B + x];
        } // 9D09 / 9D0F
        return 0; //   9D22 JMP $39DE
    case 0x8E44:  // the last screen's layers (the picture's), HDMA on:
        if (pic) {
            CtSeqVisual(io, w, CT_END_VISUAL_HOOK, h, slot);
        }
        w[0x038C] = 0x01;
        return 0; //   8E80 LDA #01 / STA $038C, 8E85 JMP $39DE
    case 0x9F2B:
    case 0x9F39:
    case 0x9F47:
    case 0x9F73: // one VRAM transfer each (the picture's), then out ($39DE)
        if (pic) {
            CtSeqVisual(io, w, CT_END_VISUAL_HOOK, h, slot);
        }
        return 0;
    default:
        return (io != NULL) ? ending_picture_hook(w, slot, h, io) : h;
    }
}

// The ending's tasks (the logic ones, and the ones above): the two script pages and the overlay's
// brightness fades. The rest draw (stage 2): 37FA, 99B5, 9ABD, 9D48, 9BF9 (the shooting stars, on
// the RNG $039B), 891B, 6439, 8850, ...
/* $7E:98E3: a speed from -4 to 3 and the frames it lasts, 1 to 1024. The original draws read the
   beam position; these take the generator's next bytes. */
static unsigned drift_draw(uint8_t *w, unsigned *speed)
{
    int carry = 0;
    uint8_t low = CtSeqRng02DD8(w, w[0x0386], &carry, 0);
    *speed = ((low & 7u) - 4u) & 0xFFFF;
    low = CtSeqRng02DD8(w, low, &carry, 0);
    uint8_t high = CtSeqRng02DD8(w, low, &carry, 0);
    return ((low | (unsigned)high << 8) & 0x3FF) + 1;
}

enum { DRIFT_AXES = 3, DRIFT_FRAMES = 0x58, STAR_SPEED = 0x0B00 };

/* $7E:9897: how long each of the stars' speeds lasts; then $98AC takes over the slot. */
static unsigned drift_begin(uint8_t *w)
{
    for (unsigned axis = 0; axis < DRIFT_AXES; axis++) {
        unsigned speed;
        bank_store16(w, DRIFT_FRAMES + axis * 2, drift_draw(w, &speed));
    }
    return 0x98AC;
}

/* $7E:98AC: draw a new sideways, vertical or forward speed when the last one ends. */
static void drift_step(uint8_t *w)
{
    static const uint16_t speeds[DRIFT_AXES] = {STAR_SPEED + 2, STAR_SPEED + 4, STAR_SPEED};
    unsigned moving = 0;
    for (unsigned axis = 0; axis < DRIFT_AXES; axis++) {
        unsigned frames = (bank_load16(w, DRIFT_FRAMES + axis * 2) - 1) & 0xFFFF;
        if (!frames) {
            unsigned speed;
            frames = drift_draw(w, &speed);
            bank_store16(w, speeds[axis], speed);
        }
        bank_store16(w, DRIFT_FRAMES + axis * 2, frames);
        moving |= bank_load16(w, speeds[axis]);
    }
    if (!moving) {
        bank_store16(w, STAR_SPEED, 1); /* 98DF: the stars never stand still */
    }
}

static unsigned endingTask(uint8_t *w, unsigned slot, unsigned t, const CtRaceIo *io)
{
    switch (t) {
    case 0x3749:
        if (CtSeqScript(w, 0x0A00, io, endingCall) < 0) {
            CtSeqFault(io, bank_load16(w, 0x0A00 + 0x20), CT_SEQ_FAULT_SCRIPT);
        }
        return t;
    case 0x3754:
        if (CtSeqScript(w, 0x0B00, io, endingCall) < 0) {
            CtSeqFault(io, bank_load16(w, 0x0B00 + 0x20), CT_SEQ_FAULT_SCRIPT);
        }
        return t;
    case 0x347A:
    case 0x3495:
    case 0x34E3:
        return CtSeqTaskFade(w, slot, t, io);
    case 0x90C1:
        task90C1(w);
        return t;
    case 0x992A:
        task992A(w, io);
        return t;
    case 0x997D:
        task997D(w, io);
        return t;
    case 0x9B4F:
        return task9B4F(w, t, io);
    case 0x9E7B:
        return task9E7B(w, t, io);
    case 0x9A0C:
        return task9A0C(w, t, io);
    case 0x37FA:
        task37FA(w, io);
        return t;
    case 0x6439:
        CtSeqPalFade6439(w);
        return t;
    case 0x99B5:
        task99B5(w, io);
        return t;
    case 0x9D48:
        task9D48(w);
        return t;
    case 0x891B:
        task891B(w);
        return t;
    case 0x999C:
        task999C(w, slot);
        return t;
    case 0x579B:
        CtSeqStars579B(w, slot, 0); // 39A1 CPX #0020 leaves the carry clear
        return t;
    case 0x9897:
        return drift_begin(w);
    case 0x98AC:
        drift_step(w);
        return t;
    case 0x9D45:
        bank_store16(w, 0x0A0A, bank_load16(w, 0x0A0A) - 1);
        task9D48(w);
        return t; // 9D45 DEC $0A0A, then $9D48
    case 0x9C58:
        task9C58(w, io);
        return t;
    default: // 9ABD 9BF9 8850 99FA: the picture's
        if (io != NULL) {
            CtSeqVisual(io, w, CT_END_VISUAL_TASK, t, slot);
        }
        return t;
    }
}

// $7E:300D .. $7E:3023 -- after every setup: $388B (CGRAM), $31B0 (the vblank), JSL C3/08D0 (one
// NMI, run here), NMI on, STZ $00, STZ $0392, then the main loop's first pass.
static void ending_first_frame(uint8_t *w, const CtRaceIo *io)
{
    CtSeqVisual(io, w, CT_SEQ_VISUAL_CGRAM, 0x388B, 0);
    CtSeqStageNmiHooks(w, 0, io, endingHook, endingTask);
    bank_store16(w, 0x0000, 0);
    bank_store16(w, 0x0392, 0);
    CtSeqVisual(io, w, CT_END_VISUAL_THREAD, 0x8930, 0);
}

static void colour_animations_off(uint8_t *w)
{ // JSL $FD:FFEE -> FD/E275
    for (unsigned y = 0; y < 0x90; y += 0x0C) {
        w[0x0520 + y] = 0;
    }
}

// $7E:8EA8 -- entry 13's setup, "The End" among the stars. Its picture's loads ($3691, $36AA) are
// the display's; the driver has no use for the `F6 01` it posts first (8EA8).
static int stars_open(uint8_t *w, uint8_t operand, const CtRaceIo *io)
{
    enum { ENDING_SONG = 0x1B };

    ending_state(io)->song_hold = 0;
    if (CtSeqStageBegin(w, operand, io) < 0) {
        return -1;
    }
    w[0xAD]++;                       // 8EB5: the rolling text goes at full speed
    bank_store16(w, 0x0B00, 0xFFF9); // 8EB8: the stars' depth step
    CtSeqStars5777(w, 0x80, 0);      // 8EBE
    colour_animations_off(w);        // 8EC1
    if (CtSeqVisual(io, w, CT_END_VISUAL_STARS_SETUP, 0x8EC5, 0) < 0) {
        return -1;
    }
    w[0x038C] = 1;     // 8F80
    endingClearTasks(w); // 8F86 JSR $7EF4
    endingClearHooks(w);
    bank_store16(w, 0x582E, 0x0080); // 8F8B JSR $5640: the stars never use the far palette
    bank_store16(w, 0x0A20, 0x93E3); // 8F8E
    if (CtSeqScript(w, 0x0A00, io, endingCall) < 0) {
        return -1; // 8F94 JSR $3749
    }
    bank_store16(w, 0x4A, 0xAB1A); // 8FD8: the staff list
    bank_store16(w, 0x48, 0xFFE0); // 8FDE
    w[0x038A] = w[0x0389] = w[0x1E01] = ENDING_SONG; // 8FE4 LDA #1B / JSR $375F
    w[0x1E00] = 0x10;
    bank_store16(w, 0x1E02, 0xFFFF);
    if (io->post) {
        io->post(io->ctx);
    }
    ending_first_frame(w, io);
    return 0;
}

static int ending_open(uint8_t *w, uint8_t operand, const CtRaceIo *io)
{
    if (!ending_has(operand)) {
        return -1;
    }
    ending_state(io)->song_hold = 0;
    if (CtSeqStageBegin(w, operand, io) < 0) {
        return -1;
    }
    unsigned e = operand & 0x0F; // 85D4 / 86B5 LDA $0384 / AND #0F
    // $7E:8538 -- the setup. Its picture (the VRAM packets $3691, the WRAM tables $36AA / $38E7 /
    // C3/09E9, the DMAs, the PPU) is stage 2; what the logic reads follows, in the setup's order.
    if (io != NULL) {
        CtSeqVisual(io, w, CT_END_VISUAL_ENDING_SETUP_A, 0x8538, 0);
    } // 8538-86A1: the picture's loads
    w[0x6525] = 0x3F; // 8552 LDA #3F / STA $7E6525 (a byte of the overlay)
    if (e == 0x0A) {  // 864F LDX #9CE2 / JSR $3974: entry 10's own hook, in
        unsigned x = 0;
        while (bank_load16(w, 0x0940 + x)) {
            x += 2; //   the first free slot of $0940
        }
        bank_store16(w, 0x0940 + x, 0x9CE2);
    }
    memset(w + 0x2200, 0, 0xEF + 1); // 86A1 STZ $2200 / MVN: the CGRAM shadow's first 240 bytes
    unsigned a = 0x9613, b = 0x970F; // 86AF entries 14 and 15
    if (e == 0x0A) {
        bank_store16(w, 0x0382, 0xA651);
        a = 0x90CF;
        b = 0x9341;
    } // 86BF entry 10
    else if (e == 0x0B) {
        bank_store16(w, 0x0382, 0xA651);
        a = 0x9450;
        b = 0x97A6;
    } // 86D1 entry 11
    bank_store16(w, 0x0A20, a);
    bank_store16(w, 0x0B20, b); // 86DD STX $0A20 / STY $0B20
    if (CtSeqScript(w, 0x0A00, io, endingCall) < 0) {
        return -1; // 86E6 JSR $3749 -- page A runs once in the setup
    }
    bank_store16(w, 0x35FD, 0x9B46); // 86E9 LDA #9B46 / STA $35FD (a word of the overlay)
    colour_animations_off(w); // 86F2
    bank_store16(w, 0x81, 0x0001);
    bank_store16(w, 0x7D, 0x0040);
    bank_store16(w, 0x7F, 0x0140); // 86FA .. 8707 (16-bit stores: $81-$82, $7D-$7E, $7F-$80)
    w[0x0396] = 1;                 // 8709 LDA #01 / STA $0396: no soft reset while it plays
    if (io != NULL) {
        CtSeqVisual(io, w, CT_END_VISUAL_ENDING_SETUP_B, 0x870E,
                    0); // 870E-8714, 8722-874E: the stars, HDMA, the layers
    }
    w[0x038C] = 0x1F;                // 8717
    bank_store16(w, 0x038E, 0x0101); // 871C LDX #0101 / STX $038E: a fade step every frame
    ending_first_frame(w, io);
    return 0;
}

static int ending_frame(uint8_t *w, uint16_t joy, const CtRaceIo *io)
{
    int st =
        CtSeqStageNmiHooks(w, joy, io, endingHook,
                           endingTask); // (the NMIs run on over a song's post: CtSeqStageSongTick)
    if (st != 2) {
        ending_state(io)->song_hold = CtSeqStageSongTick(w, io, ending_state(io)->song_hold);
    }
    if (st != 2 && io != NULL) {
        CtSeqVisual(io, w, CT_END_VISUAL_THREAD, 0x8930, 0); // the main loop's pass after the NMI
    }
    return st;
}

static void ending_close(uint8_t *w, const CtRaceIo *io)
{
    CtSeqStageEnd(w, io);
}

int ending_sequence_has(uint8_t operand)
{
    return entry7_has(operand) || ending_has(operand) || stars_has(operand);
}

int ending_sequence_open(CtEndingSequence *s, uint8_t *w, uint8_t operand, const CtRaceIo *source)
{
    CtRaceIo io;
    int result;
    if (!s || !w || !source || !source->fault || !ending_sequence_has(operand)) {
        return -1;
    }
    memset(s, 0, sizeof(*s));
    s->operand = operand;
    io = *source;
    io.stage_state = s;
    result = entry7_has(operand)  ? entry7_open(w, operand, &io)
             : stars_has(operand) ? stars_open(w, operand, &io)
                                  : ending_open(w, operand, &io);
    if (result < 0 || CtSeqFailed(&io)) {
        return -1;
    }
    s->active = 1;
    return 0;
}

int ending_sequence_frame(CtEndingSequence *s, uint8_t *w, uint16_t joy, const CtRaceIo *source)
{
    CtRaceIo io;
    int result;
    if (!s || !s->active || !w || !source || !source->fault || CtSeqFailed(source)) {
        return -1;
    }
    io = *source;
    io.stage_state = s;
    result = entry7_has(s->operand) ? entry7_frame(w, joy, &io) : ending_frame(w, joy, &io);
    return CtSeqFailed(&io) ? -1 : result;
}

void ending_sequence_close(CtEndingSequence *s, uint8_t *w, const CtRaceIo *source)
{
    CtRaceIo io;
    if (!s || !w || !source) {
        return;
    }
    io = *source;
    io.stage_state = s;
    if (entry7_has(s->operand)) {
        entry7_close(w, &io);
    } else {
        ending_close(w, &io);
    }
    s->active = 0;
}
