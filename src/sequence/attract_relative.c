#include "attract_relative.h"
#include "platform.h"
#include "sequence_math.h"

/* Mirrors decode_raster in src/sequence/attract.c; a run whose head lacks
   RELATIVE_RUN_ABSOLUTE adds its words to the previous lines. */
RECORDED_HOT unsigned attract_relative_raster(const uint32_t *w, const uint32_t *previous,
                                              uint32_t *row, uint32_t *dst)
{
    unsigned header = *w++, first = header & 255, width = (header >> 8) & 0x3f,
             segments = header >> 16, s, i;
    uint32_t part[VIDEO_RASTER_WORDS];
    for (i = 0; i < VIDEO_RASTER_WORDS; i++) {
        row[i] = *w++;
    }
    for (i = 0; i < width; i++) {
        part[i] = row[first + i];
    }
    for (s = 0; s < segments; s++) {
        uint32_t head = *w++, mask = head >> 8;
        unsigned count = head & RELATIVE_RUN_LINES;
        for (i = 0; i < width; i++) {
            if (mask >> i & 1) {
                part[i] = *w++;
            }
        }
        if (head & RELATIVE_RUN_ABSOLUTE) {
            while (count--) {
                for (i = 0; i < width; i++) {
                    dst[i] = part[i];
                }
                dst += width;
                previous += width;
            }
        } else {
            while (count--) {
                for (i = 0; i < width; i++) {
                    dst[i] = part[i] + previous[i];
                }
                dst += width;
                previous += width;
            }
        }
    }
    return first | width << 8;
}

/* One perspective span on line y (decode_perspective in src/sequence/attract.c):
   registers 8 and 9 from the divider when it has one, 10 and 11 always. */
static inline __attribute__((always_inline)) void apply_span(const uint32_t *span, unsigned line,
                                                             uint32_t *out, unsigned first)
{
    unsigned h = span[1];
    unsigned divisor = (h >> 16) & 0x3FFF;
    uint32_t x = span[5], v = span[6];
    if (divisor) {
        int pa = (int32_t)span[2], pb = (int32_t)span[3];
        unsigned distance = line << ((h >> 30) & 1);
        divisor = (h & 0x80000000u) ? divisor - distance : divisor + distance;
        int a = (int)sequence_div16x8((unsigned)(pa < 0 ? -pa : pa), divisor);
        int b = (int)sequence_div16x8((unsigned)(pb < 0 ? -pb : pb), divisor);
        if (pa < 0) {
            a = -a;
        }
        if (pb < 0) {
            b = -b;
        }
        int dx = (int16_t)span[4], dy = (int16_t)(span[4] >> 16) + (int)line;
        out[8 - first] = (uint16_t)a | ((uint32_t)(uint16_t)b << 16);
        out[9 - first] = (uint16_t)-b | ((uint32_t)(uint16_t)a << 16);
        x += (uint32_t)(a * dx) + (uint32_t)(b * dy);
        v -= (uint32_t)(b * dx);
        v += (uint32_t)(a * dy);
    } else {
        x += span[3] * line;
        v += span[4] * line;
    }
    out[10 - first] = x & 0x0FFFFFFFu;
    out[11 - first] = v & 0x0FFFFFFFu;
}

RECORDED_HOT __attribute__((optimize("O2"))) unsigned
attract_relative_perspective(const uint32_t *w, const uint32_t *previous, uint32_t *row,
                             uint32_t *dst)
{
    unsigned header = *w++, first = header & 255, width = (header >> 8) & 127, absolute = 1,
             count = 0;
    uint32_t part[VIDEO_RASTER_WORDS];
    for (unsigned i = 0; i < VIDEO_RASTER_WORDS; i++) {
        row[i] = part[i] = *w++;
    }
    const uint32_t *span = w;
    while (!(*w & 255)) {
        w += 7;
    }
    const uint32_t *span_end = w;
    for (unsigned y = 0; y <= 160; y++) {
        uint32_t *out = row + first;
        if (y) {
            if (!count) {
                uint32_t run = *w++;
                count = run & RELATIVE_RUN_LINES;
                absolute = (run & RELATIVE_RUN_ABSOLUTE) != 0;
                for (unsigned i = 0; i < width; i++) {
                    if (run >> (8 + i) & 1) {
                        part[first + i] = *w++;
                    }
                }
            }
            --count;
            out = dst;
            dst += width;
            if (absolute) {
                for (unsigned i = 0; i < width; i++) {
                    out[i] = part[first + i];
                }
            } else {
                for (unsigned i = 0; i < width; i++) {
                    out[i] = part[first + i] + previous[i];
                }
            }
            previous += width;
        }
        if (span == span_end) {
            continue;
        }
        unsigned h = span[1], line = y - (h & 255), length = (h >> 8) & 255;
        if (line >= length) {
            continue;
        }
        apply_span(span, line, out, first);
        if (line + 1 == length) {
            span += 7;
        }
    }
    return first | width << 8;
}
