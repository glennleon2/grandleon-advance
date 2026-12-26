#ifndef CTA_MODE7_LINES_H
#define CTA_MODE7_LINES_H
/* $7E:357B, the Mode 7 matrix of every line, as FF26 and the endings use it: A and B at $F100,
   C and D at $F488, four words a line. */
#include "byte_access.h"
#include "sequence_core.h"
#include "sequence_math.h"

/* The state of $357B's per-line loop (3603..3636) as it starts. */
typedef struct MatrixLines {
    unsigned cos_p, sin_p, x, y, limit, wm, p1, p2, step;
    int cneg, wmx;
} MatrixLines;

typedef uint16_t __attribute__((may_alias)) WramWord;

/* 357B-35FA: page A's angle r5 and scale r0 as the two dividends and their signs. */
void mode7_lines_begin(uint8_t *w, const CtRaceIo *io, MatrixLines *m);

/* Whether mode7_lines_run can run the loop: Y even, the limit reached by steps of 4
   within the guard, the patched pair the usual one, and the last store (F487 + the
   limit) inside bank $7E. */
static inline int mode7_lines_fit(const MatrixLines *m)
{
    unsigned span = (m->limit - m->y) & 0xFFFF;
    return !(m->y & 1) && m->limit > m->y && !(span & 3) && span / 4 < 0x4000 &&
           0xF487 + m->limit <= 0xFFFF && (!m->wmx || m->wm + span / 4 <= 0x10000) &&
           m->p1 + m->p2 == 0xF0FE + 0xF484 && (m->p1 == 0xF0FE || m->p1 == 0xF484);
}

/* 3603..3636 (and 3662's distance through WMDATA) when every store lands on an even
   address below $10000 and Y reaches the limit: the generic loop's quotients and words,
   as halfword stores. Line Y's four words are $F100 / $F102 and $F488 / $F48A + Y: the
   cosine quotient at $F100 and $F48A, the sine quotient and its negation at $F102 and
   $F488, swapped when the sine is negative ($3616's patched pair). Only the divisor's low
   byte is used, so X is not wrapped. Inlined
   into each sequence's IWRAM frame bank. */
__attribute__((target("arm"), always_inline)) static inline void
mode7_lines_run(uint8_t *w, const MatrixLines *m)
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
#endif
