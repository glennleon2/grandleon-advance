/* Native GBA projection arithmetic adapted from MIT BelthasarProject
   seq_racepic.c at9dcdf6261fa1b85ad282bfa82222350008633032.
   This operates only on caller-owned64KiB sequence RAM and source tables.
   No SNES CPU/PPU state or high WRAM bank is allocated. */
#pragma GCC optimize("O2")
#pragma GCC target("arm")
#include "race_projection.h"
#include "platform.h"
#include "sequence_math.h"
#include <string.h>
typedef uint16_t RaceHalf __attribute__((may_alias));
typedef uint32_t RaceWord __attribute__((may_alias));

static inline unsigned rw(const uint8_t *w, unsigned a)
{
    a &= 65535;
    if (!(a & 1)) {
        return *(const RaceHalf *)(const void *)(w + a);
    }
    return w[a] | (unsigned)w[(a + 1) & 65535] << 8;
}

static inline void ww(uint8_t *w, unsigned a, unsigned v)
{
    a &= 65535;
    if (!(a & 1)) {
        *(RaceHalf *)(void *)(w + a) = (uint16_t)v;
    } else {
        w[a] = (uint8_t)v;
        w[(a + 1) & 65535] = (uint8_t)(v >> 8);
    }
}

static void CtRacePicTables(uint8_t *w)
{
    memset(w + 0x1446, 0, 0x100);
}

typedef struct {
    uint16_t joy;
} CtRaceProjectionInput;

/* SNES $4204/$4206 does this in hardware, twice per projected scanline.
   With a 16-bit numerator a rounded-down reciprocal is at most one short. */
#define R(n) (65536u / (n))
const uint32_t ct_sequence_reciprocal[256] = {
    0,      R(1),   R(2),   R(3),   R(4),   R(5),   R(6),   R(7),   R(8),   R(9),   R(10),  R(11),
    R(12),  R(13),  R(14),  R(15),  R(16),  R(17),  R(18),  R(19),  R(20),  R(21),  R(22),  R(23),
    R(24),  R(25),  R(26),  R(27),  R(28),  R(29),  R(30),  R(31),  R(32),  R(33),  R(34),  R(35),
    R(36),  R(37),  R(38),  R(39),  R(40),  R(41),  R(42),  R(43),  R(44),  R(45),  R(46),  R(47),
    R(48),  R(49),  R(50),  R(51),  R(52),  R(53),  R(54),  R(55),  R(56),  R(57),  R(58),  R(59),
    R(60),  R(61),  R(62),  R(63),  R(64),  R(65),  R(66),  R(67),  R(68),  R(69),  R(70),  R(71),
    R(72),  R(73),  R(74),  R(75),  R(76),  R(77),  R(78),  R(79),  R(80),  R(81),  R(82),  R(83),
    R(84),  R(85),  R(86),  R(87),  R(88),  R(89),  R(90),  R(91),  R(92),  R(93),  R(94),  R(95),
    R(96),  R(97),  R(98),  R(99),  R(100), R(101), R(102), R(103), R(104), R(105), R(106), R(107),
    R(108), R(109), R(110), R(111), R(112), R(113), R(114), R(115), R(116), R(117), R(118), R(119),
    R(120), R(121), R(122), R(123), R(124), R(125), R(126), R(127), R(128), R(129), R(130), R(131),
    R(132), R(133), R(134), R(135), R(136), R(137), R(138), R(139), R(140), R(141), R(142), R(143),
    R(144), R(145), R(146), R(147), R(148), R(149), R(150), R(151), R(152), R(153), R(154), R(155),
    R(156), R(157), R(158), R(159), R(160), R(161), R(162), R(163), R(164), R(165), R(166), R(167),
    R(168), R(169), R(170), R(171), R(172), R(173), R(174), R(175), R(176), R(177), R(178), R(179),
    R(180), R(181), R(182), R(183), R(184), R(185), R(186), R(187), R(188), R(189), R(190), R(191),
    R(192), R(193), R(194), R(195), R(196), R(197), R(198), R(199), R(200), R(201), R(202), R(203),
    R(204), R(205), R(206), R(207), R(208), R(209), R(210), R(211), R(212), R(213), R(214), R(215),
    R(216), R(217), R(218), R(219), R(220), R(221), R(222), R(223), R(224), R(225), R(226), R(227),
    R(228), R(229), R(230), R(231), R(232), R(233), R(234), R(235), R(236), R(237), R(238), R(239),
    R(240), R(241), R(242), R(243), R(244), R(245), R(246), R(247), R(248), R(249), R(250), R(251),
    R(252), R(253), R(254), R(255),
};
#undef R

// $7E:357B -- THE ROAD's per-line mode-7 matrix (D = $0A00, page A's registers): the cosine and the
// sine of reg 5 scaled by reg 0's low byte (C2-style 16 x 16, $7E:31BF), then for each line from
// reg 6 down the screen the hardware divider gives cos / X and sin / X with X the line's distance
// (reg 8 on, a step a line): M7A = M7D = cos / X, M7B = sin / X, M7C = -(sin / X) (the signs as the
// angle's), into $7E:F100 + 4n (A, B) and $7E:F488 + 4n (C, D). The routine patches its own loop
// with what it computed -- the products as the loop's immediates ($3623, $360B), the negation as a
// branch ($3616: `80 00` falls into it, `80 04` skips), the two sine tables' order ($362B / $3632)
// and, with reg 11 set, the loop's tail ($3634 = $368F's `BRA` to $366C: every line computed is
// copied to the next and the distance steps 2). Those bytes are written here too: they are the
// overlay's WRAM. The routine is the overlay's, shared: what each entry patches before its loop is
// the `JSR` at $35FD (the race's $45B0, entry 6's $8042), which leaves X (the first distance) and Y
// and writes the loop's tail at $3634 (`NOP / INX`, `INX / INX`, `DEX / DEX`, or the race's `BRA`
// to $366C) and its limit at $3637 (`CPY #imm`) -- read back here from WRAM.
static SEQUENCE_HOT void build357B(uint8_t *w, const CtRaceIo *io)
{
    const unsigned D = 0x0A00;
    unsigned reg0 = rw(w, D + 0x00), reg5 = rw(w, D + 0x0A);
    unsigned c = CtSeqSine(io, reg5 + 0x100);
    int cneg = (c & 0x8000) != 0; // 357F JSR $3461
    ww(w, D + 0xF0, cneg ? ((c ^ 0xFFFF) + 1) & 0xFFFF : c);
    ww(w, D + 0xF2, reg0 & 0xFF);
    CtSeqMul31BF(w, D);
    unsigned cosP = rw(w, D + 0xF4);
    ww(w, 0x3623, cosP);
    ww(w, 0x3616, cneg ? 0x0080 : 0x0480);
    unsigned s = CtSeqSine(io, reg5);
    int sneg = (s & 0x8000) != 0; // 35B7 JSR $3465
    ww(w, D + 0xF0, sneg ? ((s ^ 0xFFFF) + 1) & 0xFFFF : s);
    ww(w, D + 0xF2, reg0 & 0xFF);
    CtSeqMul31BF(w, D);
    unsigned sinP = rw(w, D + 0xF4);
    ww(w, 0x360B, sinP);
    unsigned p1 = sneg ? 0xF484 : 0xF0FE, p2 = sneg ? 0xF0FE : 0xF484;
    ww(w, 0x362B, p1);
    ww(w, 0x3632, p2);
    /* $45B0 selects one matrix per scanline or copies it onto a pair.
       Both hardware-quotient paths write two contiguous halfword pairs. */
    if (rw(w, D + 0x0C) < 1) {
        ww(w, D + 0x0C, 1);
    }
    unsigned first = rw(w, D + 0x0C), x = rw(w, D + 0x10);
    unsigned step = rw(w, D + 0x16) ? 2 : 1;
    ww(w, 0x3634, step == 2 ? rw(w, 0x368F) : 0xE8EA);
    unsigned limit = rw(w, 0x3637) / 4;
    if (first >= limit || limit > 224 || ((limit - first) & (step - 1))) {
        CtSeqFault(io, 0x3637, CT_SEQ_FAULT_VISUAL);
        return;
    }
    RaceWord *ab = (RaceWord *)(void *)(w + 0xF100);
    RaceWord *cd = (RaceWord *)(void *)(w + 0xF488);
    for (unsigned y = first; y < limit; y += step, x += step) {
        unsigned a = sequence_div16x8(cosP, x), b = sequence_div16x8(sinP, x);
        if (cneg) {
            a = 0u - a;
        }
        if (sneg) {
            b = 0u - b;
        }
        uint32_t ab_word = (uint16_t)a | (b << 16);
        uint32_t cd_word = (uint16_t)(0u - b) | (a << 16);
        ab[y] = ab_word;
        cd[y] = cd_word;
        if (step == 2) {
            ab[y + 1] = ab_word;
            cd[y + 1] = cd_word;
        }
    }
}

// $7E:42CE -- the matrix is rebuilt when page A's reg 0, 5, 6, 8 or 11 changed since the last build
// ($0A30-$0A38 keep them); a change of reg 0 also clears the requests $1446-$1545 ($4309). The
// ROM's branches enter its store chain at the changed one.
static void task42CE(uint8_t *w, const CtRaceIo *io)
{
    static const uint8_t r[5] = {0x00, 0x0A, 0x0C, 0x10, 0x16};
    int k;
    for (k = 0; k < 5; k++) {
        if (rw(w, 0x0A00 + r[k]) != rw(w, 0x0A30 + 2 * k)) {
            break;
        }
    }
    if (k == 5) {
        return;
    }
    if (k == 0) {
        ww(w, 0x0A30, rw(w, 0x0A00));
        CtRacePicTables(w);
        k = 1;
    }
    for (; k < 5; k++) {
        ww(w, 0x0A30 + 2 * k, rw(w, 0x0A00 + r[k]));
    }
    build357B(w, io);
}

static void mul33D6(uint8_t *w, unsigned D)
{
    unsigned f0 = rw(w, D + 0xF0), f2 = rw(w, D + 0xF2);
    int neg = ((f0 ^ f2) & 0x8000) != 0;
    if (f0 & 0x8000) {
        f0 = ((f0 ^ 0xFFFF) + 1) & 0xFFFF;
    }
    if (f2 & 0x8000) {
        f2 = ((f2 ^ 0xFFFF) + 1) & 0xFFFF;
    }
    ww(w, D + 0xF0, f0);
    ww(w, D + 0xF2, f2);
    CtSeqMul31BF(w, D);
    if (neg) { // 33F6 CLC / EOR #FFFF / ADC #0001, then ADC #0000
        unsigned lo = (rw(w, D + 0xF4) ^ 0xFFFF) + 1, c = lo > 0xFFFF;
        ww(w, D + 0xF4, lo & 0xFFFF);
        ww(w, D + 0xF6, ((rw(w, D + 0xF6) ^ 0xFFFF) + c) & 0xFFFF);
    }
}

typedef struct {
    uint8_t *w;
    int c;
    unsigned x;
    const CtRaceIo *io;
    unsigned dvd, quo, mpa, prod;
} K; // the divider and the multiplier too

static unsigned kadc(K *k, unsigned a, unsigned v)
{
    unsigned s = (a & 0xFFFF) + (v & 0xFFFF) + (unsigned)k->c;
    k->c = s > 0xFFFF;
    return s & 0xFFFF;
}

static unsigned ksbc(K *k, unsigned a, unsigned v)
{
    int s = (int)(a & 0xFFFF) - (int)(v & 0xFFFF) - (1 - k->c);
    k->c = s >= 0;
    return (unsigned)s & 0xFFFF;
}

static unsigned kneg(unsigned v)
{
    return ((v ^ 0xFFFF) + 1) & 0xFFFF;
}

// $4206: the quotient of the dividend $4204 by the byte written (LakeSnes: at once; by 0, FFFF).
static void kdiv(K *k, unsigned b)
{
    k->quo = sequence_div16x8(k->dvd, b);
}

// $7E:3461 / $7E:3465 -- the sine of A (3461: of A + $100, the cosine), from C0:F900; X = the
// index, the carry = X >= $200.
static unsigned ksin(K *k, unsigned a)
{
    k->x = a & 0x03FF;
    k->c = k->x >= 0x0200;
    return CtSeqSine(k->io, a);
}

// C3/094C -- the signed 16 x 8 product $F0 x $F2 (low byte) into $F4..$F7, through $4202 / $4203;
// the flags survive (PHP / PLP). ⚠ $F6 IS NOT CLEARED: `STZ $F7` is an 8-bit store and the 16-bit
// `ADC $F5` reads $F6 as the last product left it.
static void mul094C(K *k)
{
    uint8_t *w = k->w;
    unsigned f0 = rw(w, 0xF0);
    uint8_t f2 = w[0xF2];
    int neg = ((f0 >> 8) ^ f2) & 0x80;                               // 094F LDA $F1 / EOR $F2 / PHP
    unsigned m = (f2 & 0x80) ? (unsigned)(uint8_t)(0x100 - f2) : f2; // 0954 -> $4202
    unsigned a = (f0 & 0x8000) ? kneg(f0) : f0;                      // 0960
    w[0xF7] = 0;                                                     // 096D STZ $F7
    unsigned p1 = (a & 0xFF) * m, p2 = (a >> 8) * m;
    k->x = p1;
    ww(w, 0xF4, p1);                          // 0970 LDX $4216 / 0976 STX $F4
    ww(w, 0xF5, (p2 + rw(w, 0xF5)) & 0xFFFF); // 0978 REP #21 / LDA $4216 / ADC $F5 / STA $F5
    if (neg) {                                // 0984 the 32 bits negated
        unsigned lo = (rw(w, 0xF4) ^ 0xFFFF) + 1, c = lo > 0xFFFF;
        ww(w, 0xF4, lo & 0xFFFF);
        ww(w, 0xF6, ((rw(w, 0xF6) ^ 0xFFFF) + c) & 0xFFFF);
    }
}

// $7E:32E2 -- the restoring divide of A by $F2, unrolled: 8 steps take the dividend's high byte
// from `ROL $F0` (the first takes the caller's carry into $F0's bit 0), 8 more shift zeros (`ASL
// A`); $F8 = $F2 - 1 (the subtrahend); the quotient in $F4.
static void div32E2(K *k, unsigned a)
{
    uint8_t *w = k->w;
    unsigned divisor = rw(w, 0xF2);
    /* All race callers pass a 12-bit divisor. A restoring step cannot
       overflow the remainder, so the quotient is ordinary division. The
       zero case takes the original SBC/ADC restore path on every bit. */
    ww(w, 0xF4, divisor ? (a & 0xFF00) / divisor : 0);
    ww(w, 0xF8, divisor - 1);
    ww(w, 0xF0, a << 8 | (unsigned)k->c << 7);
    k->c = 0;
}

// $7E:4D4E -- the first bike's turn: $46 = sin x ($8E or, with $B0, $B2) + cos x ($4F - $40); $48 =
// cos x it + -sin x ($4F - $40).
static void bike4D4E(K *k)
{
    uint8_t *w = k->w;
    unsigned m = rw(w, rw(w, 0xB0) ? 0xB2 : 0x8E);
    ww(w, 0xF0, rw(w, 0x90));
    ww(w, 0xF2, m);
    mul094C(k);
    unsigned t = rw(w, 0xF4);
    ww(w, 0xF0, rw(w, 0x92));
    k->c = 0;
    ww(w, 0xF2, kadc(k, rw(w, 0x4F), 0xFFC0));
    mul094C(k);
    k->c = 0;
    ww(w, 0x46, kadc(k, t, rw(w, 0xF4)));
    ww(w, 0xF0, rw(w, 0x92));
    ww(w, 0xF2, m);
    mul094C(k);
    t = rw(w, 0xF4);
    ww(w, 0xF0, rw(w, 0x94));
    k->c = 0;
    ww(w, 0xF2, kadc(k, rw(w, 0x4F), 0xFFC0));
    mul094C(k);
    k->c = 0;
    ww(w, 0x48, kadc(k, t, rw(w, 0xF4)));
}

// $7E:4DA5 -- the second bike's (none with $1444): the same over $74, its `$B2` only with $44 too,
// every ADC on the carry as it stands.
static void bike4DA5(K *k)
{
    uint8_t *w = k->w;
    if (rw(w, 0x1444)) {
        return;
    }
    unsigned m = rw(w, (rw(w, 0xB0) && rw(w, 0x44)) ? 0xB2 : 0x8E);
    ww(w, 0xF0, rw(w, 0x94));
    ww(w, 0xF2, m);
    mul094C(k);
    unsigned t = rw(w, 0xF4);
    ww(w, 0xF0, rw(w, 0x92));
    ww(w, 0xF2, kadc(k, rw(w, 0x74), 0xFFC0));
    mul094C(k);
    ww(w, 0x6B, kadc(k, t, rw(w, 0xF4)));
    ww(w, 0xF0, rw(w, 0x96));
    ww(w, 0xF2, m);
    mul094C(k);
    t = rw(w, 0xF4);
    ww(w, 0xF0, rw(w, 0x94));
    ww(w, 0xF2, kadc(k, rw(w, 0x74), 0xFFC0));
    mul094C(k);
    ww(w, 0x6D, kadc(k, t, rw(w, 0xF4)));
}

// $7E:4EEB -- a bike's screen line from its depth $F0: the row $F4 = (-$F0)'s high byte + reg 2 +
// reg 0 (low bytes); its divisor cached in $1446,row, else searched (D = $4200, C3/0E29: from $B4
// up, the first X whose (reg 0 x 256) / X falls under $F4, plus one); then $F8 = reg 6 - reg 8, $B4
// = X - 1, and A = (X x 256 x ($E0 - $F8)) >> 16 through $7E:31BF. A row of 0 skips both.
static SEQUENCE_HOT unsigned bike4EEB(K *k)
{
    uint8_t *w = k->w;
    unsigned r0 = w[0x0A00];
    ww(w, 0xF2, r0);             // 4EEB LDA $0A00 / AND #00FF / STA $F2
    k->dvd = (r0 << 8) & 0xFFFF; // 4EF3 XBA / STA $4204
    k->x &= 0xFF;                // 4EF7 SEP #10
    unsigned a = kneg(rw(w, 0xF0));
    a = ((a >> 8) | (a << 8)) & 0xFFFF;   // 4EF9 .. 4EFF XBA
    a = kadc(k, a, rw(w, 0x0A04)) & 0xFF; // 4F00 ADC $0A04 / AND #00FF
    if (a) {
        a = kadc(k, a, rw(w, 0xF2));
        ww(w, 0xF4, a);                // 4F08 ADC $F2 / STA $F4
        k->x = w[0x1446 + (a & 0xFF)]; // 4F0C TAY / LDX $1446,Y
        if (!k->x) {
            /* C3/0E29 tests the previous divisor's quotient after INX.
               floor(n / d) < a first holds at floor(n / a) + 1. The race's
               nonzero row is added to reg 0, so that divisor fits a byte. */
            unsigned first = k->dvd / a + 1;
            unsigned start = w[0xB4];
            if (start > first) {
                first = start;
            }
            k->x = (first + 1) & 255;
            kdiv(k, k->x);
            k->c = 0;
            w[0x1446 + w[0xF4]] = (uint8_t)k->x; // 4F20 LDY $00F4 / TXA / STA $1446,Y
        }
    }
    unsigned f8 = ksbc(k, rw(w, 0x0A0C), rw(w, 0x0A10)); // 4F31 LDA $0A0C / SBC $0A10
    ww(w, 0xF8, f8);
    ww(w, 0xFE, f8);
    ww(w, 0xB4, (k->x - 1) & 0xFFFF);  // 4F3B TXA / STA $B4 / DEC $B4
    ww(w, 0xF0, (k->x << 8) & 0xFFFF); // 4F40 XBA / STA $F0
    ww(w, 0xF2, ksbc(k, 0x00E0, f8));  // 4F43 LDA #00E0 / SBC $F8
    CtSeqMul31BF(w, 0);                // 4F4A (its flags survive)
    ww(w, 0xF8, rw(w, 0xFE));
    return rw(w, 0xF6);
}

// $7E:4E06 -- the first bike on the screen: $48 = the line + $F8 - $5D, $0B00 = (reg 0 x 256) /
// that (12 bits), the size $FC = max($0B00 / 2, $40): $5D = $0C00 / $FC, $61 = $5D + $48, $5B =
// $1000 / $FC; $46 = ($8000 / $0B00 x 2) x $46 (bits 16-31, signed) + $80 - $5B / 2, $5F = $46 +
// $5B.
static SEQUENCE_HOT void bike4E06(K *k)
{
    uint8_t *w = k->w;
    ww(w, 0xF0, rw(w, 0x48));
    unsigned a = bike4EEB(k);
    kdiv(k, a); // 4E0D STA $4206
    a = kadc(k, a, rw(w, 0xF8));
    k->c = 1;
    ww(w, 0x48, ksbc(k, a, rw(w, 0x5D)));
    a = k->quo & 0x0FFF;
    ww(w, 0x0B00, a);
    a >>= 1; // 4E20 LSR A
    k->c = a >= 0x40;
    if ((a - 0x40) & 0x8000) {
        a = 0x40; // 4E21 CMP #0040 / BPL
    }
    ww(w, 0xFC, a);
    ww(w, 0xF2, a);
    div32E2(k, 0x0C00);
    ww(w, 0x5D, rw(w, 0xF4));
    k->c = 0;
    ww(w, 0x61, kadc(k, rw(w, 0x5D), rw(w, 0x48)));
    ww(w, 0xF2, rw(w, 0xFC));
    div32E2(k, 0x1000);
    ww(w, 0x5B, rw(w, 0xF4) & 0xFF);
    ww(w, 0xF2, rw(w, 0x0B00));
    div32E2(k, 0x8000);
    a = rw(w, 0xF4);
    k->c = (int)(a >> 15);
    ww(w, 0xF0, (a << 1) & 0xFFFF); // 4E58 ASL A
    ww(w, 0xF2, rw(w, 0x46));
    mul33D6(w, 0);
    k->c = 0;
    ww(w, 0xF2, kadc(k, rw(w, 0xF6), 0x0080));
    a = rw(w, 0x5B);
    k->c = (int)(a & 1);
    ww(w, 0xF0, a >> 1); // 4E6C LSR A
    ww(w, 0x46, ksbc(k, rw(w, 0xF2), rw(w, 0xF0)));
    k->c = 0;
    ww(w, 0x5F, kadc(k, rw(w, 0x46), rw(w, 0x5B)));
}

// $7E:4E7D -- the second bike's (none with $1444): $6D, $0B0C, $80 = $82 = $0C00 / size, $6B, $84 =
// $6B + $80, $86 = $6D + $82.
static SEQUENCE_HOT void bike4E7D(K *k)
{
    uint8_t *w = k->w;
    if (rw(w, 0x1444)) {
        return;
    }
    ww(w, 0xF0, rw(w, 0x6D));
    unsigned a = bike4EEB(k);
    kdiv(k, a);
    a = kadc(k, a, rw(w, 0xF8));
    k->c = 1;
    ww(w, 0x6D, ksbc(k, a, rw(w, 0x82)));
    a = k->quo & 0x0FFF;
    ww(w, 0x0B0C, a);
    a >>= 1;
    k->c = a >= 0x40;
    if ((a - 0x40) & 0x8000) {
        a = 0x40;
    }
    ww(w, 0xF2, a);
    div32E2(k, 0x0C00);
    ww(w, 0x80, rw(w, 0xF4) & 0xFF);
    ww(w, 0x82, rw(w, 0xF4) & 0xFF);
    ww(w, 0xF2, rw(w, 0x0B0C));
    div32E2(k, 0x8000);
    a = rw(w, 0xF4);
    k->c = (int)(a >> 15);
    ww(w, 0xF0, (a << 1) & 0xFFFF);
    ww(w, 0xF2, rw(w, 0x6B));
    mul33D6(w, 0);
    ww(w, 0xF2, kadc(k, rw(w, 0xF6), 0x0080)); // 4ECE ADC #0080 -- the ASL's carry
    a = rw(w, 0x80);
    k->c = (int)(a & 1);
    ww(w, 0xF0, a >> 1);
    ww(w, 0x6B, ksbc(k, rw(w, 0xF2), rw(w, 0xF0)));
    ww(w, 0x84, kadc(k, rw(w, 0x6B), rw(w, 0x80)));
    ww(w, 0x86, kadc(k, rw(w, 0x6D), rw(w, 0x82)));
}

// $7E:4D0D -- the angle $F0 = $100 - reg 5: $92 / $96 = its cosine and the negation, $90 / $94 its
// sine; the two bikes turned (4D4E, 4DA5), $B4 = reg 6, then put on the screen, the nearer one last
// ($48 against $6D: BMI). `c` = the carry the task enters with: the dispatcher $7E:398A's `PLP`
// gives back the flags of its `CPX #0020` (clear) for every slot but the first.
static SEQUENCE_HOT void task4D0D(uint8_t *w, const CtRaceIo *io, int c)
{
    K kk = {w, c, 0, io, 0, 0, 0, 0}, *k = &kk;
    unsigned f0 = kadc(k, kneg(rw(w, 0x0A0A)), 0x0100);
    ww(w, 0xF0, f0);
    unsigned a = ksin(k, f0 + 0x100);
    ww(w, 0x92, a);
    ww(w, 0x96, kneg(a));
    a = ksin(k, rw(w, 0xF0));
    ww(w, 0x90, a);
    ww(w, 0x94, kneg(a));
    bike4D4E(k);
    bike4DA5(k);
    ww(w, 0xB4, rw(w, 0x0A0C));
    unsigned x48 = rw(w, 0x48), x6D = rw(w, 0x6D);
    k->c = x48 >= x6D; // 4D3C CMP $6D / BMI
    if ((x48 - x6D) & 0x8000) {
        bike4E06(k);
        bike4E7D(k);
    } else {
        bike4E7D(k);
        bike4E06(k);
    }
}

// ---- the sprites: C3's OAM library over the shadow $0700 (low table, 4 bytes a sprite at `$11`)
// and $0900 (the high table, its byte at `$13`); the data bank is $00, so the shadow is the low
// WRAM ----
static unsigned lo(unsigned a)
{
    return a & 0x1FFF;
}

// C3/0D0E -- a sprite list read through WMDATA ($2181 = A, bank $7E): a count n + 1, then n x
// (tile, attr, x, y), x and y offset by the bytes $15 / $17; the high table's byte shifted down 2 a
// sprite (small, x < 256; a 0 is left), the next byte every 4.
static void oam0D0E(uint8_t *w, unsigned a)
{
    unsigned y = rw(w, 0x11), x = rw(w, 0x13), n = w[a & 0xFFFF];
    a++;
    for (;;) {
        n = (n - 1) & 0xFF;
        if (!n) {
            break; // 0D1F DEC $19 / BEQ
        }
        w[lo(0x0702 + y)] = w[a++ & 0xFFFF];
        w[lo(0x0703 + y)] = w[a++ & 0xFFFF];
        w[lo(0x0700 + y)] = (uint8_t)(w[a++ & 0xFFFF] + w[0x15]);
        w[lo(0x0701 + y)] = (uint8_t)(w[a++ & 0xFFFF] + w[0x17]);
        if (w[lo(x)]) {
            w[lo(x)] >>= 2; // 0D41 LDA $0000,X / BEQ / LSR / LSR
        }
        y = (y + 4) & 0xFFFF;
        if (!(y & 0x0F)) {
            x = (x + 1) & 0xFFFF;
        }
    }
    ww(w, 0x13, x);
    ww(w, 0x11, y);
}

// C3/0D5E -- the same, large sprites with a 9-bit x: x = the byte + $15 (16 bits); from $100 up
// (`CMP #0100 / BMI`) the word $9801 is stored instead (x = 1, its bit 8 set: off the screen); the
// high table takes x's bit 15 and the size bit (`ROR`, `SEC / ROR`), then y overwrites the word's
// high byte.
static void oam0D5E(uint8_t *w, unsigned a)
{
    unsigned y = rw(w, 0x11), x = rw(w, 0x13), n = w[a & 0xFFFF];
    a++;
    for (;;) {
        n = (n - 1) & 0xFF;
        if (!n) {
            break;
        }
        w[lo(0x0702 + y)] = w[a++ & 0xFFFF];
        w[lo(0x0703 + y)] = w[a++ & 0xFFFF];
        unsigned v = (w[a++ & 0xFFFF] + rw(w, 0x15)) & 0xFFFF; // 0D82 REP #21 / AND #00FF / ADC $15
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
    ww(w, 0x13, x);
    ww(w, 0x11, y);
}

// C3/0DBC -- one small sprite from the record $7E:t (tile, attr, x, y); the high table through
// `($13)`, its low byte stepped
// (`INC $13` with an 8-bit A).
static void oam0DBC(uint8_t *w, unsigned t)
{
    unsigned y = rw(w, 0x11), p = rw(w, 0x13);
    w[lo(0x0702 + y)] = w[t & 0xFFFF];
    w[lo(0x0703 + y)] = w[(t + 1) & 0xFFFF];
    w[lo(0x0700 + y)] = (uint8_t)(w[(t + 2) & 0xFFFF] + w[0x15]);
    w[lo(0x0701 + y)] = (uint8_t)(w[(t + 3) & 0xFFFF] + w[0x17]);
    if (w[lo(p)]) {
        w[lo(p)] >>= 2;
    }
    y = (y + 4) & 0xFFFF;
    if (!(y & 0x0F)) {
        w[0x13]++;
    }
    ww(w, 0x11, y);
}

// $7E:39F5 -- a number ($F0) as digit sprites: the ten-thousands, thousands and hundreds by
// subtraction into $7E:3A8E / 3A8A / 3A86 (tile $20 + the digit), the tens and ones through the
// divider into $3A82 / $3A7E; leading zeros cut from the count $3A7D (the ones always drawn); the
// list $3A7D through C3/0D0E.
static void num39F5(uint8_t *w, unsigned a)
{
    static const unsigned pw[3] = {10000, 1000, 100}, at[3] = {0x3A8E, 0x3A8A, 0x3A86};
    for (int i = 0; i < 3; i++) {
        unsigned y = 0x1F;
        int c;
        do {
            c = a >= pw[i];
            a = (a - pw[i]) & 0xFFFF;
            y++;
        } while (c); // SEC / SBC / INY / BCS
        a = (a + pw[i]) & 0xFFFF; // ADC (the carry clear)
        w[at[i]] = (uint8_t)y;
    }
    w[0x3A82] = (uint8_t)(0x20 + a / 10);
    w[0x3A7E] = (uint8_t)(a % 10 + 0x20); // 3A2A $4204 = A, $4206 = 10
    unsigned x = 6;
    if (w[0x3A8E] == 0x20) {
        x--;
        if (w[0x3A8A] == 0x20) {
            x--;
            if (w[0x3A86] == 0x20) {
                x--;
                if (w[0x3A82] == 0x20) {
                    x--;
                }
            }
        }
    }
    w[0x3A7D] = (uint8_t)x;
    oam0D0E(w, 0x3A7D);
}

// $7E:50D3 / 50E7 -- a minimap marker's place: y = $BE - the product's high byte, x = $C0 + A / 8.
// ⚠ `SBC $4217` IS 16-BIT: its high byte is $4218, the pad's auto-read (JOY1L) -- what lands in
// $16, the word's high byte (the sprite reads only $15).
static void hud50D3(K *k, const CtRaceProjectionInput *sp, unsigned a)
{
    uint8_t *w = k->w;
    a = (a & 0xFFFF) >> 3;
    k->prod = k->mpa * (a & 0xFF); // 50D6 STA $4203
    unsigned v = ((k->prod >> 8) & 0xFF) | ((sp->joy & 0xFF) << 8);
    unsigned y0 = (rw(w, 0x50DA) + rw(w, 0x50DF)) &
                  0xFFFF; // 50D9 LDA #imm / SEC / CLC / ADC #imm: the overlay's bytes
    k->c = 0;
    ww(w, 0x15, ksbc(k, y0, v)); // SBC $4217 ($B8 + 6; FF 09's setup writes $D8 at $50DA)
}

static void hud50E7(K *k, unsigned a)
{
    ww(k->w, 0x17, (((a & 0xFFFF) >> 3) + 0xC0) & 0xFFFF);
    k->c = 0;
}

// $7E:50F1 / 5100 -- the two bikes' markers on the minimap (second $77 / $74, first $52 / $4F), the
// sprite $7E:538D / 5391 unless `$B0` -- or the shared tail 510D is an `RTS`: the finish writes $60
// over its `LDA $B0` (seq_race.c, 487C), and the markers are gone from then on.
static void hud510D(K *k, unsigned x)
{
    if (k->w[0x510D] == 0x60) {
        return; // 510D: the overlay's own byte
    }
    if (!rw(k->w, 0xB0)) {
        oam0DBC(k->w, x);
    }
}

static void hud50F1(K *k, const CtRaceProjectionInput *sp)
{
    hud50D3(k, sp, rw(k->w, 0x77));
    hud50E7(k, rw(k->w, 0x74));
    hud510D(k, 0x538D);
}

static void hud5100(K *k, const CtRaceProjectionInput *sp)
{
    hud50D3(k, sp, rw(k->w, 0x52));
    hud50E7(k, rw(k->w, 0x4F));
    hud510D(k, 0x5391);
}

// $7E:5116 -- the boosts left ($9A icons from x $EA leftwards, the last one $5385 unless `$BA`),
// the panel $7E:5395 and the labels $7E:53AE at 0 / 0, REST (the distance to the end less the
// immediate of 5170's `SBC`; 0 with `$B0` or from 1001 up) at $10 / $0E, that immediate ($7E:5171,
// the routine's own code) stepped down every 64 frames of `$BC` while not 0, the score `$69`
// (floored at 0) / 2 at $10 / $18.
static void hud5116(K *k)
{
    uint8_t *w = k->w;
    ww(w, 0x17, 0x00D0);
    ww(w, 0x15, 0x00EA);
    if (rw(w, 0x9A)) {
        ww(w, 0xF0, rw(w, 0x9A));
        do {
            unsigned x = 0x5389;
            if (rw(w, 0xF0) == 1 && !rw(w, 0xBA)) {
                x = 0x5385;
            }
            oam0DBC(w, x);
            ww(w, 0x15, (rw(w, 0x15) - 8) & 0xFFFF);
            ww(w, 0xF0, (rw(w, 0xF0) - 1) & 0xFFFF);
        } while (rw(w, 0xF0));
    }
    ww(w, 0x17, 0);
    ww(w, 0x15, 0);
    oam0D5E(w, 0x5395);
    oam0D0E(w, 0x53AE);
    unsigned a = 0;
    if (!rw(w, 0xB0)) {
        k->c = 1;
        ww(w, 0xF0, ksbc(k, 0, rw(w, 0x51)));      // 515D LDA #0000 / SEC / SBC $51
        ww(w, 0xF2, ksbc(k, 0x0008, rw(w, 0x53))); // 5165 LDA #0008 / SBC $53
        a = rw(w, 0xF1) >> 1;
        k->c = 1;
        a = ksbc(k, a,
                 rw(w, 0x5171)); // 516F SEC / SBC #imm -- the immediate is $7E:5171, stepped below
        if (!((a - 0x03E9) & 0x8000)) {
            a = 0; // 5173 CMP #03E9 / BMI
        }
    }
    ww(w, 0xF0, a);
    ww(w, 0x15, 0x0010);
    ww(w, 0x17, 0x000E);
    num39F5(w, rw(w, 0xF0));
    if (!((rw(w, 0xBC) + 1) & 0x3F) && rw(w, 0x5171)) {
        ww(w, 0x5171, rw(w, 0x5171) - 1);
    }
    ww(w, 0x17, 0x0018);
    if (w[0x6A] & 0x80) {
        ww(w, 0x69, 0); // 51A2: the score's floor
    }
    ww(w, 0xF0, rw(w, 0x69) >> 1);
    num39F5(w, rw(w, 0xF0));
}

// $7E:4FAD -- the first bike's sprite: unless a frame is on its way ($1402 = 1; 2 = sent: cleared,
// `$AA` raised for the hook $5221), the frame's request -- $140C / $1406 from $7E:52EB / 52FB by
// the turn $FE, the zoom's level into the list's count $7E:531B ($1408 under $80: $7E:530B; under
// $100: 5; else 2), $1408 = max($0B00, $80) / 2, every other frame ($0A14) 16 on, $1404 from
// $7E:528B by $AE x 32 + that, $1400 = 4, $1402 = 1 (the main thread's $51D1 decompresses it); then
// the list $7E:531B at $46 / $48 unless `$63`.
static void bike4FAD(K *k)
{
    uint8_t *w = k->w;
    unsigned a = rw(w, 0x1402);
    if (a != 1) {
        if (a == 2) {
            ww(w, 0x1402, 0);
            ww(w, 0xAA, rw(w, 0xAA) + 1);
        }
        unsigned x = rw(w, 0xFE);
        ww(w, 0xF0, x);
        ww(w, 0x140C, rw(w, 0x52EB + x));
        ww(w, 0x1406, rw(w, 0x52FB + x));
        a = rw(w, 0x1408);
        a = ((a - 0x80) & 0x8000) ? rw(w, 0x530B + x) : ((a - 0x100) & 0x8000) ? 5 : 2;
        w[0x531B] = (uint8_t)a;
        a = rw(w, 0x0B00);
        if ((a - 0x80) & 0x8000) {
            a = 0x80;
            ww(w, 0x0B00, a);
        }
        ww(w, 0x1408, a >> 1);
        ww(w, 0x0A14, rw(w, 0x0A14) + 1);
        if (rw(w, 0x0A14) & 1) {
            ww(w, 0xF0, rw(w, 0xF0) + 0x10); // 500C LSR / BCC / ADC #000F (the carry set)
        }
        a = rw(w, 0xAE);
        for (int i = 0; i < 5; i++) {
            k->c = (int)((a >> 15) & 1);
            a = (a << 1) & 0xFFFF;
        }
        x = kadc(k, a, rw(w, 0xF0)); // 501D ADC $F0 (the last ASL's carry)
        ww(w, 0x1404, rw(w, (0x528B + x) & 0xFFFF));
        ww(w, 0x1400, 4);
        ww(w, 0x1402, 1);
    }
    if (!rw(w, 0x63)) {
        ww(w, 0x15, rw(w, 0x46));
        ww(w, 0x17, rw(w, 0x48));
        oam0D5E(w, 0x531B);
    }
}

// $7E:5047 -- the second's: $1410 / `$AC`; $1416 = max($0B0C / 2 (12 bits), $40) (the floor also
// written to $0B0C), the count $7E:535C ($0A / 5 / 2), $1412 from $7E:51B1 by $FE (16 on on the
// even frames of $0A14), $141A = $600, $1414 = $30, $140E = 3, $1410 = 1; the list $7E:535C at $6B
// / $6D unless `$88`.
static void bike5047(K *k)
{
    uint8_t *w = k->w;
    unsigned a = rw(w, 0x1410);
    if (a != 1) {
        if (a == 2) {
            ww(w, 0x1410, 0);
            ww(w, 0xAC, rw(w, 0xAC) + 1);
        }
        a = (rw(w, 0x0B0C) >> 1) & 0x0FFF;
        if ((a - 0x40) & 0x8000) {
            a = 0x40;
            ww(w, 0x0B0C, a);
        }
        ww(w, 0x1416, a);
        a = ((a - 0x80) & 0x8000) ? 0x0A : ((a - 0x100) & 0x8000) ? 5 : 2;
        w[0x535C] = (uint8_t)a;
        unsigned x = rw(w, 0xFE);
        if (!(rw(w, 0x0A14) & 1)) {
            x = (x + 0x10) & 0xFFFF; // 5098 LSR / BCS / ADC #0010 (the carry clear)
        }
        ww(w, 0x1412, rw(w, 0x51B1 + x));
        ww(w, 0x141A, 0x0600);
        ww(w, 0x1414, 0x0030);
        ww(w, 0x140E, 3);
        ww(w, 0x1410, 1);
    }
    if (!rw(w, 0x88)) {
        ww(w, 0x15, rw(w, 0x6B));
        ww(w, 0x17, rw(w, 0x6D));
        oam0D5E(w, 0x535C);
    }
}

// $7E:4F54 -- THE HUD AND THE BIKES' SPRITES: the turn $FE = ((reg 5 + $40) / 128 + reg 12) x 2 (3
// bits), $0A14 cleared while page B's reg 13 is 0, the multiplier's $4202 = $B8 - $21 (the ASL's
// borrow); then, unless the attract's `$0384` bit 6, the minimap markers and the panel, and the two
// bikes, the one further down the screen ($61 against $86) first.
static SEQUENCE_HOT void task4F54(CtRaceProjectionInput *sp, uint8_t *w, int c)
{
    K kk = {w, c, 0, NULL, 0, 0, 0, 0}, *k = &kk;
    unsigned a = kadc(k, rw(w, 0x0A0A), 0x0040); // 4F57 ADC #0040 (the carry the task enters with)
    a >>= 7;
    k->c = 0;
    a = kadc(k, a, rw(w, 0x0A18));
    k->c = (int)((a >> 15) & 1);
    a = (a << 1) & 0xFFFF; // 4F65 ASL A
    ww(w, 0xFE, a & 0x000E);
    if (!rw(w, 0x0B1A)) {
        ww(w, 0x0A14, 0);
    }
    k->mpa = ksbc(k, rw(w, 0x4F74), rw(w, 0x4F77)) & 0xFF;
    k->prod = 0; // 4F73 LDA #imm / SBC #imm / STA $4202 (16-bit: $4203 = 0
                 // too); the immediates are the overlay's ($B8, $21; FF 09: $D8)
    unsigned x61 = rw(w, 0x61), x86 = rw(w, 0x86);
    int hud = !(w[0x0384] & 0x40);
    k->c = x61 >= x86;
    if (!((x61 - x86) & 0x8000)) {
        if (hud) {
            hud5100(k, sp);
            hud50F1(k, sp);
            hud5116(k);
        }
        bike4FAD(k);
        bike5047(k);
    } else {
        if (hud) {
            hud50F1(k, sp);
            hud5100(k, sp);
            hud5116(k);
        }
        bike5047(k);
        bike4FAD(k);
    }
}

SEQUENCE_HOT int ct_race_projection_task(uint8_t *w, const CtRaceIo *io, uint16_t joy,
                                         unsigned slot, unsigned task)
{
    CtRaceProjectionInput input = {joy};
    /* Source dispatcher CPX0020 supplies carry0 after slot0. The race's
       fixed task lists never install projection in slot0. */
    if (!slot && (task == 0x4D0D || task == 0x4F54)) {
        CtSeqFault(io, task, CT_SEQ_FAULT_VISUAL);
        return -1;
    }
    switch (task) {
    case 0x42CE:
        task42CE(w, io);
        return 1;
    case 0x4D0D:
        task4D0D(w, io, 0);
        return 1;
    case 0x4F54:
        task4F54(&input, w, 0);
        return 1;
    default:
        return 0;
    }
}

#include "sequence_assets.h"

/* At 1:1 scale or larger the sampled columns reach one byte past a row (and
   0307's carry byte one more), so the last row of 7F:0A00..C5FF reads
   7F:C600 and C601. Those hold whatever an earlier stage left in 7F, not
   pixels; read past the stored rows as 0, transparent. Only the attract's
   race draws a bike that large. */
static unsigned bike_pixel(const uint8_t *pixels, unsigned source)
{
    return source < CT_RACE_BIKE_BYTES ? pixels[source] : 0;
}

static void bike_row_clipped(uint32_t *row, const uint8_t *pixels, unsigned source,
                             const uint8_t *columns, unsigned groups)
{
    for (unsigned g = 0; g < groups; g++, columns += 8) {
        uint32_t word = 0;
        for (unsigned k = 0; k < 8; k++) {
            word |= (uint32_t)bike_pixel(pixels, source + columns[k]) << (4 * k);
        }
        row[g] = word;
    }
}

/* $C3:0353: a bike out of the view is shrunk by the largest step, whose columns pass 65,535.
   The ADC's carry then enters the next column; $050F clears it after each group of eight. */
static __attribute__((noinline)) void wrapped_columns(uint8_t *columns, unsigned step,
                                                      unsigned groups)
{
    unsigned x = 0;
    for (unsigned g = 0; g < groups; g++) {
        unsigned carry = 0;
        for (unsigned k = 0; k < 8; k++) {
            x = (x & 0xFFFF) + step + carry;
            carry = x >> 16;
            *columns++ = (uint8_t)(x >> 8);
        }
    }
}

static SEQUENCE_HOT void scale0307(uint8_t *w, const CtRaceIo *io, uint32_t *out, unsigned carry)
{
    const unsigned step = rw(w, 0x29), groups = rw(w, 0x1F) * 2;
    const unsigned step_y = rw(w, 0x27), limit = rw(w, 0x2B), base = rw(w, 0x23);
    const uint8_t *pixels = ct_race_display.bike_pixels;
    const unsigned extent = step * 8 * groups;
    unsigned remaining = rw(w, 0x25), dst = rw(w, 0x2D), previous = rw(w, 0x31);
    unsigned accumulator = 0, last_source = 0;
    int failed = 0;
    uint8_t columns[64];
    unsigned last_column = 255;

    /* The ASL that made the step leaves it even, so the source's
       first ADC carry cannot change a sampled column. */
    if (extent > 65535) {
        wrapped_columns(columns, step, groups);
    } else {
        last_column = extent >> 8;
        for (unsigned i = 0, x = step; i < groups * 8; i++, x += step) {
            columns[i] = (uint8_t)(x >> 8);
        }
    }
    /* No other task reads these scratch words until this pass returns. Keep
       them in registers per row and publish the original WRAM state at exit. */
    for (unsigned rows = 0; rows < 65; rows++) {
        remaining = (remaining - 1) & 0xFFFF; /* 0309 DEC $25 */
        if (!remaining) {
            break;
        }
        accumulator = (accumulator + step_y + carry) & 0xFFFF; /* 030D ADC $27 */
        unsigned offset = (accumulator >> 1) & 0xFFC0;
        carry = offset >= limit;
        if (!((offset - limit) & 0x8000)) {
            break; /* 0317 CMP $2B / BMI */
        }
        unsigned address = (offset + base) & 0xFFFF;
        if (dst >= 0xA00 || (address == previous && dst == 0x200)) {
            CtSeqFault(io, dst, CT_SEQ_FAULT_MEMORY);
            failed = 1;
            break;
        }
        uint32_t *row = out + (dst - 0x200) / 4;
        if (address == previous) {
            memcpy(row, row - 8, 32); /* 0344 MVN $7F,$7F */
        } else {
            previous = address;
            unsigned source = address - CT_RACE_BIKE_BASE;
            if (source >= CT_RACE_BIKE_BYTES) {
                CtSeqFault(io, address, CT_SEQ_FAULT_MEMORY);
                failed = 1;
                break;
            }
            if (source + last_column + 1 >= CT_RACE_BIKE_BYTES) {
                bike_row_clipped(row, pixels, source, columns, groups);
                last_source = source + 1;
                dst += 32;
                carry = 0;
                continue;
            }
            /* Write the same sampled nibbles directly in GBA order. */
            const uint8_t *in = pixels + source;
            const uint8_t *column = columns;
            for (unsigned g = 0; g < groups; g++, column += 8) {
                row[g] = (uint32_t)in[column[0]] | (uint32_t)in[column[1]] << 4 |
                         (uint32_t)in[column[2]] << 8 | (uint32_t)in[column[3]] << 12 |
                         (uint32_t)in[column[4]] << 16 | (uint32_t)in[column[5]] << 20 |
                         (uint32_t)in[column[6]] << 24 | (uint32_t)in[column[7]] << 28;
            }
            last_source = source + 1;
        }
        dst += 32;
        carry = 0; /* 051C CLC / ADC #$20 */
    }
    ww(w, 0x25, remaining);
    ww(w, 0x33, accumulator);
    ww(w, 0x31, previous);
    ww(w, 0x2D, dst);
    ww(w, 0x2F, dst);
    if (last_source) {
        ww(w, 0x35, 0);
    }
    if (failed) {
        return;
    }
    if (last_source) {
        memset(w + 0x3B, 0, 8); /* The source pixels are 4-bit palette indices. */
        w[0x43] = (uint8_t)bike_pixel(pixels, last_source + columns[groups * 8 - 1]);
    }
    unsigned tail = (rw(w, 0x37) - dst - (1 - carry)) & 0xFFFF; /* 031B SBC $2D */
    if (!(tail & 0x8000) && tail) {
        unsigned end = dst + tail + 2;
        /* Overlapping forward MVN propagates the first zero through the tail. */
        if (end <= 0xA02) {
            if (dst < 0xA00) {
                memset((uint8_t *)out + dst - 0x200, 0, (end < 0xA00 ? end : 0xA00) - dst);
            }
        } else {
            CtSeqFault(io, dst, CT_SEQ_FAULT_MEMORY);
        }
    }
    ww(w, 0x37, dst);
}

/* $7E:51F4 copies the 14-byte request, sets the destination to $0200
   and doubles the column step. The ASL carry enters C3:0307's first ADC. */
SEQUENCE_HOT void ct_race_scale_frame(uint8_t *w, const CtRaceIo *io, uint32_t *out, unsigned req)
{
    if (rw(w, req) > 4 || !rw(w, req) || rw(w, req + 6) > 65) {
        CtSeqFault(io, req, CT_SEQ_FAULT_MEMORY);
        return;
    }
    memmove(w + 0x1F, w + req, 14);
    ww(w, 0x2D, 0x0200);
    ww(w, 0x2F, 0x0200);
    unsigned step = rw(w, 0x27);
    ww(w, 0x29, (step << 1) & 0xFFFF);
    scale0307(w, io, out, step >> 15);
}

SEQUENCE_HOT void ct_race_scale_tiles(uint32_t *tiles, const uint32_t *rows)
{
    static const uint16_t offsets[8] = {0, 128, 64, 192, 256, 384, 320, 448};
    for (unsigned band = 0; band < 8; band++) {
        for (unsigned x = 0; x < 8; x++) {
            for (unsigned y = 0; y < 8; y++) {
                *tiles++ = rows[offsets[band] + y * 8 + x];
            }
        }
    }
}
