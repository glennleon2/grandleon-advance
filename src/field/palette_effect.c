#include "palette_effect.h"
#include <string.h>

int palette_effect_step(uint8_t r[12], int white)
{
    int a;
    if (r[5] & 0x80) {
        a = r[5];
    } else {
        int acc = r[7], lim = r[8], step = r[3];
        if (acc >= lim) {
            a = acc - step;
            if (a < 0) {
                r[0] = 0;
                if (white) {
                    r[9] = 0;
                    return 0;
                }
                a = lim;
            } else if (a < lim) {
                r[0] = 0;
                a = lim;
            }
        } else {
            a = acc + step;
            if (a > 255) {
                r[0] = 0;
                if (!white) {
                    r[9] = 0;
                    return 0;
                }
                a = lim;
            } else if (a >= lim) {
                r[0] = 0;
                a = lim;
            }
        }
    }
    r[7] = (uint8_t)a;
    r[9] = 1;
    r[10] = (uint8_t)(white ? (r[6] ? 0x20 | (r[6] > 6 ? 6 : r[6]) : 1)
                            : (r[6] ? 0x10 | (7 - (r[6] > 6 ? 6 : r[6])) : 0));
    return 1;
}

uint16_t palette_effect_color(uint16_t base, uint16_t live, unsigned k, unsigned kind)
{
    unsigned r = base & 31, g = (base >> 5) & 31, b = (base >> 10) & 31;
    if (kind == 1 || kind & 0x20) {
        unsigned rw = r + ((k * (31 - r)) >> 8), gw = g + ((k * (31 - g)) >> 8),
                 bw = b + ((k * (31 - b)) >> 8);
        switch (kind == 1 ? 0 : kind & 7) {
        case 0:
            return (uint16_t)(rw | gw << 5 | bw << 10);
        case 1:
            return (uint16_t)((live & 0xff00) | (base & 0xe0) | rw);
        case 2:
            return (uint16_t)((base & 0x7c1f) | gw << 5);
        case 3:
            return (uint16_t)(rw | gw << 5);
        case 4:
            return (uint16_t)((live & 255) | (base & 0x300) | bw << 10);
        case 5:
            return (uint16_t)((base & 0x3e0) | rw | bw << 10);
        default:
            return (uint16_t)(gw << 5 | bw << 10);
        }
    }
    unsigned mask = kind & 0x10 ? kind & 7 : 7;
    if (mask & 1) {
        r = k * r >> 8;
    }
    if (mask & 2) {
        g = k * g >> 8;
    }
    if (mask & 4) {
        b = k * b >> 8;
    }
    return (uint16_t)(r | g << 5 | b << 10);
}

static const uint8_t identity_ramp[32] = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10,
                                          11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21,
                                          22, 23, 24, 25, 26, 27, 28, 29, 30, 31};

/* The white kinds' channel selections (FD/E64F): 1 brightens the channel, 0 keeps
   base's, 2 clears it. Kinds 1 and 4 take live's other byte instead. */
static const uint8_t white_channels[8][3] = {{1, 1, 1}, {1, 0, 0}, {0, 1, 0}, {1, 1, 2},
                                             {0, 0, 1}, {1, 0, 1}, {2, 1, 1}, {2, 1, 1}};

int palette_effect_curves_exact(unsigned kind)
{
    unsigned white = kind == 1 ? 0 : kind & 7;
    return !(kind & 0x20) || (white != 1 && white != 4);
}

void palette_effect_curves(unsigned k, unsigned kind, uint8_t out[3][32])
{
    unsigned x, ch, keep[3];
    uint8_t scaled[32];
    if (kind == 1 || kind & 0x20) {
        const uint8_t *white = white_channels[kind == 1 ? 0 : kind & 7];
        for (ch = 0; ch < 3; ch++) {
            keep[ch] = white[ch];
        }
        for (x = 0; x < 32; x++) {
            scaled[x] = (uint8_t)(x + ((k * (31 - x)) >> 8));
        }
    } else {
        /* A darkening kind scales the channels its mask names (all when bit 4 is clear). */
        unsigned mask = kind & 0x10 ? kind & 7 : 7;
        for (ch = 0; ch < 3; ch++) {
            keep[ch] = mask >> ch & 1;
        }
        for (x = 0; x < 32; x++) {
            scaled[x] = (uint8_t)(k * x >> 8);
        }
    }
    /* Whole channels are copied: a select per entry from the cartridge had cost 4,700
       cycles a fade. */
    for (ch = 0; ch < 3; ch++) {
        if (keep[ch] == 1) {
            memcpy(out[ch], scaled, 32);
        } else if (keep[ch] == 2) {
            memset(out[ch], 0, 32);
        } else {
            memcpy(out[ch], identity_ramp, 32);
        }
    }
}
