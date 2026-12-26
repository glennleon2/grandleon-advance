#ifndef CTA_STAR_TUNNEL_H
#define CTA_STAR_TUNNEL_H
/* $7E:579B, the 128 stars flown through by FF24 and the endings. ARM code, inlined into each
   sequence's own IWRAM frame bank. */
#include "byte_access.h"
#include "sequence_core.h"
#include "sequence_math.h"

#define STAR_TUNNEL_CODE __attribute__((target("arm"), always_inline)) static inline

/* The random byte for a star drawn anew, with the 65816's A, carry and X. */
typedef uint8_t (*StarTunnelRandom)(uint8_t *w, uint8_t a, int *carry, unsigned x,
                                    const CtRaceIo *io);

/* 57DB-580C: the coordinate's distance from the middle over the depth, halved, plus the
   middle and the carry. */
STAR_TUNNEL_CODE unsigned star_tunnel_axis(unsigned v, unsigned depth, unsigned middle, int carry)
{
    unsigned magnitude = (v & 0x80) ? (0x100 - v) << 8 : v << 8;
    unsigned q = 0xFFFF;
    if (depth) {
        q = (magnitude * ct_sequence_reciprocal[depth]) >> 16;
        q += magnitude - q * depth >= depth;
    }
    q = (q & 0xFF) >> 1;
    if (v & 0x80) {
        q = (0 - q) & 0xFF;
    }
    return q + middle + (unsigned)carry;
}

STAR_TUNNEL_CODE void star_tunnel_step(uint8_t *w, unsigned slot, int c, const CtRaceIo *io,
                                       StarTunnelRandom random)
{
    enum {
        STARS_END = 0x200,
        FIRST_TILE = 0x60,
        FAR_TILES = 0x68,
        NEAR_ATTRIBUTE = 0x02,
        FAR_ATTRIBUTE = 0x32,
        BRANCH_IF_FAR = 0x30 /* 582E: BMI, or BRA when a script patched it */
    };

    const unsigned speed = w[0x0B00], drift_x = w[0x0B02], drift_y = w[0x0B04];
    const int far_dimmed = w[0x582E] == BRANCH_IF_FAR;
    unsigned depth = 0;
    for (unsigned y = load16(w + 0x0011); y < STARS_END; y += 4) {
        uint8_t *place = w + 0x0C00 + y, *sprite = w + 0x0700 + y;
        unsigned sum = speed + w[0x0E00 + y] + (unsigned)c, a = sum & 0xFF;
        int passed;
        if (speed & 0x80) { /* 57B0 */
            c = sum > 0xFF;
            passed = (a & 0x80) != 0;
        } else { /* 57A7 */
            c = a >= 0x7F;
            passed = !((a - 0x7F) & 0x80);
        }
        if (passed) {
            uint8_t r = random(w, (uint8_t)a, &c, slot, io);
            place[0] = r;
            place[1] = random(w, r, &c, slot, io);
        }
        a &= 0x7F;
        w[0x0E00 + y] = (uint8_t)a;
        sum = a + 0x80 + (unsigned)c; /* 57C5 */
        depth = sum & 0xFF;
        sum = drift_x + place[0] + (sum >> 8); /* 57C9 */
        unsigned x = sum & 0xFF;
        place[0] = (uint8_t)x;
        sum = drift_y + place[1] + (sum >> 8); /* 57D2 */
        unsigned down = sum & 0xFF;
        place[1] = (uint8_t)down;
        unsigned tile = FIRST_TILE + (depth >> 3 & 0x0F);
        /* The first axis adds the carry of the vertical drift. */
        sum = star_tunnel_axis(x, depth, 0x80, (int)(sum >> 8));
        sprite[0] = (uint8_t)sum;
        sprite[2] = (uint8_t)tile;
        sprite[3] = far_dimmed && ((tile - FAR_TILES) & 0x80) ? FAR_ATTRIBUTE : NEAR_ATTRIBUTE;
        sprite[1] = (uint8_t)star_tunnel_axis(down, depth, 0x70, (int)(sum >> 8));
        c = 0; /* 584C CPY #0200 */
    }
    w[0x0044] = (uint8_t)depth;
}
#endif
