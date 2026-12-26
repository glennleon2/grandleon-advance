/* Streaming LZ4 decode, with a 256-byte circular history bound established by
   the asset generator. The compressed data is generated from the SNES ROM. */
#pragma GCC optimize("O2")
#include "battle_dissolve_delta_stream.h"
#include <string.h>

void ct_dissolve_delta_begin(CtDissolveDeltaStream *s, const CtDissolveDeltaFrame *frame)
{
    memset(s, 0, sizeof(*s));
    s->frame = frame;
    s->cursor = frame->data;
    s->end = frame->data ? frame->data + frame->stored_size : frame->data;
}

static inline unsigned take(CtDissolveDeltaStream *s)
{
    if (s->cursor == s->end) {
        s->error = 1;
        return 0;
    }
    return *s->cursor++;
}

static inline unsigned length(CtDissolveDeltaStream *s, unsigned n)
{
    if (n == 15) {
        unsigned v;
        do {
            v = take(s);
            n += v;
        } while (v == 255 && !s->error);
    }
    return n;
}

static unsigned next_byte(CtDissolveDeltaStream *s)
{
    unsigned result;
    for (;;) {
        if (s->phase == 0) {
            unsigned token = take(s);
            if (s->error) {
                return 0;
            }
            s->literals = length(s, token >> 4);
            s->match_code = token & 15;
            s->phase = 1;
        }
        if (s->phase == 1) {
            if (s->literals) {
                --s->literals;
                result = take(s);
                break;
            }
            if (s->cursor == s->end) {
                s->error = 1;
                return 0;
            }
            s->distance = take(s);
            s->distance |= take(s) << 8;
            if (!s->distance || s->distance > 256 || s->distance > s->produced) {
                s->error = 1;
                return 0;
            }
            s->match = length(s, s->match_code) + 4;
            s->phase = 2;
        }
        if (s->phase == 2) {
            if (s->match) {
                --s->match;
                result = s->history[(s->head - s->distance) & 255];
                break;
            }
            s->phase = 0;
        }
    }
    s->history[s->head] = result;
    s->head = (s->head + 1) & 255;
    ++s->produced;
    if (s->produced > s->frame->raw_size) {
        s->error = 1;
    }
    return result;
}

/* A phase tile loses the two pixels of this level's chip positions, seen
   through its offset; clearing a transparent pixel changes nothing. */
static void clear_phase_tiles(const CtDissolveDeltaFrame *f, uint32_t *tiles, unsigned tile_count,
                              unsigned level)
{
    const uint8_t *q = ct_dissolve_level_positions[level];
    unsigned t, k;
    if (!f->phases) {
        return;
    }
    for (t = 0; t < tile_count && t < f->tile_count; t++) {
        unsigned phase = f->phases[t];
        if (phase == 255) {
            continue;
        }
        for (k = 0; k < 2; k++) {
            unsigned y = ((q[k] >> 3) - (phase >> 3)) & 7, x = ((q[k] & 7) - (phase & 7)) & 7;
            tiles[t * 8 + y] &= ~(15u << (x * 4));
        }
    }
}

int ct_dissolve_delta_advance(CtDissolveDeltaStream *s, uint32_t *tiles, unsigned tile_count,
                              unsigned step)
{
    if (!s->frame || step > 32 || step < s->step) {
        return 1;
    }
    while (s->step < step) {
        unsigned i, pos = 0, count = s->frame->count[s->step];
        clear_phase_tiles(s->frame, tiles, tile_count, s->step);
        for (i = 0; i < count; i++) {
            unsigned b, v = 0, shift = 0, color = 0;
            do {
                b = next_byte(s);
                v |= (b & 127) << shift;
                shift += 7;
                if (shift > 21) {
                    return 1;
                }
            } while ((b & 128) && !s->error);
            pos += v >> 1;
            if (v & 1) {
                color = next_byte(s);
            }
            if (s->error || pos >= tile_count * 64 || color > 15) {
                return 1;
            }
            {
                unsigned word = pos >> 3, sh = (pos & 7) * 4;
                tiles[word] = (tiles[word] & ~(15u << sh)) | (color << sh);
            }
        }
        ++s->step;
    }
    return s->error ? 1 : 0;
}
