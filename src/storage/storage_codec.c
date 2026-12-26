#pragma GCC optimize("O2")
#include "storage_codec.h"
#include "platform.h"
#include <string.h>

void ct_storage_match_copy(uint8_t *to, unsigned distance, unsigned count)
{
    const uint8_t *from = to - distance;
    if (distance == 1) {
        memset(to, *from, count);
        return;
    }
    if (!(((uintptr_t)to | (uintptr_t)from) & 3)) {
        while (count >= 4) {
            *(uint32_t *)(void *)to = *(const uint32_t *)(const void *)from;
            to += 4;
            from += 4;
            count -= 4;
        }
    } else if (!(((uintptr_t)to | (uintptr_t)from) & 1)) {
        while (count >= 2) {
            *(uint16_t *)(void *)to = *(const uint16_t *)(const void *)from;
            to += 2;
            from += 2;
            count -= 2;
        }
    }
    while (count >= 4) {
        to[0] = from[0];
        to[1] = from[1];
        to[2] = from[2];
        to[3] = from[3];
        to += 4;
        from += 4;
        count -= 4;
    }
    while (count--) {
        *to++ = *from++;
    }
}

int ct_storage_decode(uint8_t *output, unsigned size, const uint8_t *source, unsigned stored,
                      const uint8_t *history, unsigned head, unsigned used)
{
    unsigned at = 0, out = 0;
    if (!output || !source || used > CT_STORAGE_HISTORY || head >= CT_STORAGE_HISTORY) {
        return 0;
    }
    while (at < stored) {
        unsigned token = source[at++], count = token >> 4, part, distance;
        if (count == 15) {
            do {
                if (at >= stored) {
                    return 0;
                }
                part = source[at++];
                if (part > size || count > size - part) {
                    return 0;
                }
                count += part;
            } while (part == 255);
        }
        if (count > stored - at || count > size - out) {
            return 0;
        }
        memmove(output + out, source + at, count);
        out += count;
        at += count;
        if (at == stored) {
            return out == size;
        }
        if (stored - at < 2) {
            return 0;
        }
        distance = source[at] | ((unsigned)source[at + 1] << 8);
        at += 2;
        count = token & 15;
        if (count == 15) {
            do {
                if (at >= stored) {
                    return 0;
                }
                part = source[at++];
                if (part > size || count > size - part) {
                    return 0;
                }
                count += part;
            } while (part == 255);
        }
        if (size - out < 4 || count > size - out - 4) {
            return 0;
        }
        count += 4;
        if (!distance || distance > out + used) {
            return 0;
        }
        while (count && distance > out) {
            unsigned back = distance - out, index = (head - back) & (CT_STORAGE_HISTORY - 1),
                     span = count;
            if (!history) {
                return 0;
            }
            if (span > back) {
                span = back;
            }
            if (span > CT_STORAGE_HISTORY - index) {
                span = CT_STORAGE_HISTORY - index;
            }
            memcpy(output + out, history + index, span);
            out += span;
            count -= span;
        }
        if (count) {
            ct_storage_match_copy(output + out, distance, count);
            out += count;
        }
    }
    return 0;
}

enum {
    WORD_HISTORY = CT_STORAGE_HISTORY / sizeof(uint32_t),
    WORD_HISTORY_MASK = WORD_HISTORY - 1,
    WORD_MATCH_SHIFT = 12,
    WORD_FLAG_COUNT = 16,
};

RECORDED_HOT int ct_storage_word_decode(uint32_t *output, unsigned count, const uint16_t *source,
                                        unsigned stored, const uint32_t *history, unsigned head,
                                        unsigned used)
{
    if (!output || !source || used > WORD_HISTORY || head >= WORD_HISTORY || (used && !history)) {
        return 0;
    }
    const uint16_t *end = source + stored;
    uint32_t *dest = output;
    uint32_t *limit = output + count;
    while (dest < limit) {
        if (source == end) {
            return 0;
        }
        unsigned flags = *source++;
        for (unsigned bit = 0; bit < WORD_FLAG_COUNT && dest < limit; ++bit, flags >>= 1) {
            if (flags & 1) {
                if (source == end) {
                    return 0;
                }
                unsigned token = *source++;
                unsigned length = (token >> WORD_MATCH_SHIFT) + 1;
                unsigned distance = (token & WORD_HISTORY_MASK) + 1;
                unsigned written = (unsigned)(dest - output);
                if (distance > written + used || length > (unsigned)(limit - dest)) {
                    return 0;
                }
                unsigned back = distance > written ? distance - written : 0;
                /* Only the prefix of a match is in the preceding frame ring.
                   Read the rest forward so overlapping matches can repeat. */
                if (back) {
                    unsigned prefix = back < length ? back : length;
                    unsigned index = (head - back) & WORD_HISTORY_MASK;
                    length -= prefix;
                    while (prefix--) {
                        *dest++ = history[index];
                        index = (index + 1) & WORD_HISTORY_MASK;
                    }
                    if (!length) {
                        continue;
                    }
                }
                const uint32_t *match = dest - distance;
                while (length--) {
                    *dest++ = *match++;
                }
            } else {
                if (end - source < 2) {
                    return 0;
                }
                *dest++ = source[0] | (uint32_t)source[1] << 16;
                source += 2;
            }
        }
    }
    return source == end;
}
