#ifndef CTA_SEQUENCE_CPU_H
#define CTA_SEQUENCE_CPU_H
#include "sequence_core.h"
#include <stdint.h>

/* 16-bit 65816 arithmetic with its carry, shared by the race and the scripted
   sequences. Their routines pass the carry from one operation to the next. */
typedef struct {
    uint8_t *w;
    int c;
    const CtRaceIo *io;
} R;

static inline unsigned rd(const R *r, unsigned a)
{
    return (unsigned)(r->w[a & 0xFFFF] | (r->w[(a + 1) & 0xFFFF] << 8));
}

static inline void wr(R *r, unsigned a, unsigned v)
{
    r->w[a & 0xFFFF] = (uint8_t)v;
    r->w[(a + 1) & 0xFFFF] = (uint8_t)(v >> 8);
}

static inline unsigned adc(R *r, unsigned a, unsigned v)
{
    unsigned s = (a & 0xFFFF) + (v & 0xFFFF) + (unsigned)r->c;
    r->c = s > 0xFFFF;
    return s & 0xFFFF;
}

static inline unsigned sbc(R *r, unsigned a, unsigned v)
{
    int s = (int)(a & 0xFFFF) - (int)(v & 0xFFFF) - (1 - r->c);
    r->c = s >= 0;
    return (unsigned)s & 0xFFFF;
}

static inline int cmpn(R *r, unsigned a, unsigned v)
{
    r->c = (a & 0xFFFF) >= (v & 0xFFFF);
    return (((a - v) & 0xFFFF) & 0x8000) != 0;
} // -> N

static inline unsigned lsr(R *r, unsigned a)
{
    r->c = (int)(a & 1);
    return (a & 0xFFFF) >> 1;
}

static inline unsigned ror(R *r, unsigned a)
{
    int nc = (int)(a & 1);
    a = ((a & 0xFFFF) >> 1) | ((unsigned)r->c << 15);
    r->c = nc;
    return a;
}

static inline unsigned asl(R *r, unsigned a)
{
    r->c = (int)((a >> 15) & 1);
    return (a << 1) & 0xFFFF;
}

static inline int neg(unsigned v)
{
    return (v & 0x8000) != 0;
}

// The task-list library (C3 overlay): $3934 removes X from the task list $0920, $395E adds it at
// the first free slot, $3974 adds a vblank hook at the first free slot of $0940. Each is `PHP ...
// PLP`: the caller's flags survive the call. ⚠ NONE OF THE THREE HAS A BOUND: `LDA $0920,X / BEQ /
// INX / INX / BRA` walks on past the list's sixteen slots until it meets a zero (the task list runs
// into the hook list at $0940, the hook list into $0960). Kept; the cap only stops a runaway.
static inline void taskDel(R *r, unsigned x)
{
    for (unsigned i = 0; i < 0x1000; i += 2) {
        if (rd(r, 0x0920 + i) == x) {
            wr(r, 0x0920 + i, 0);
            return;
        }
    }
}

static inline void taskAdd(R *r, unsigned x)
{
    for (unsigned i = 0; i < 0x1000; i += 2) {
        if (!rd(r, 0x0920 + i)) {
            wr(r, 0x0920 + i, x);
            return;
        }
    }
}

static inline void vblAdd(R *r, unsigned x)
{
    for (unsigned i = 0; i < 0x1000; i += 2) {
        if (!rd(r, 0x0940 + i)) {
            wr(r, 0x0940 + i, x);
            return;
        }
    }
}

#endif
