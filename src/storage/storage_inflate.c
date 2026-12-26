/* Bounded raw DEFLATE (RFC1951). Nine-bit Huffman lookups handle common
   symbols; longer codes use canonical ranges. Workspace is shared EWRAM,
   never the small application stack. No allocation or audio work occurs. */
#pragma GCC optimize("O2")
#include "storage_codec.h"
#include <string.h>

typedef struct {
    uint16_t fast[512], symbols[288], count[16], first[16], offset[16];
} Huffman;

typedef struct {
    const uint8_t *p, *end;
    uint32_t bits;
    unsigned valid, error;
} Bits;

static Huffman lit_tree, dist_tree;
static uint8_t lengths[320];

static inline __attribute__((always_inline)) unsigned get(Bits *b, unsigned count)
{
    unsigned value;
    while (b->valid < count) {
        if (b->p == b->end) {
            b->error = 1;
            return 0;
        }
        b->bits |= (uint32_t)*b->p++ << b->valid;
        b->valid += 8;
    }
    value = b->bits & ((1u << count) - 1);
    b->bits >>= count;
    b->valid -= count;
    return value;
}

static int build(Huffman *tree, const uint8_t *lens, unsigned n)
{
    unsigned i, len, code = 0, offset = 0, next[16];
    int left = 1;
    memset(tree->count, 0, sizeof tree->count);
    memset(tree->fast, 0, sizeof tree->fast);
    for (i = 0; i < n; i++) {
        if (lens[i] > 15) {
            return 0;
        }
        ++tree->count[lens[i]];
    }
    tree->count[0] = 0;
    for (len = 1; len < 16; len++) {
        left = (left << 1) - tree->count[len];
        if (left < 0) {
            return 0;
        }
        code = (code + tree->count[len - 1]) << 1;
        tree->first[len] = (uint16_t)code;
        tree->offset[len] = (uint16_t)offset;
        next[len] = offset;
        offset += tree->count[len];
    }
    for (i = 0; i < n; i++) {
        if (lens[i]) {
            tree->symbols[next[lens[i]]++] = (uint16_t)i;
        }
    }
    for (len = 1; len <= 9; len++) {
        for (i = 0; i < tree->count[len]; i++) {
            unsigned canonical = tree->first[len] + i, reverse = 0, j, suffix;
            for (j = 0; j < len; j++) {
                reverse = (reverse << 1) | (canonical & 1);
                canonical >>= 1;
            }
            for (suffix = reverse; suffix < 512; suffix += 1u << len) {
                tree->fast[suffix] = (uint16_t)(tree->symbols[tree->offset[len] + i] | (len << 9));
            }
        }
    }
    return 1;
}

static inline __attribute__((always_inline)) unsigned symbol(Bits *b, const Huffman *tree)
{
    unsigned entry, code = 0, len;
    while (b->valid < 9 && b->p < b->end) {
        b->bits |= (uint32_t)*b->p++ << b->valid;
        b->valid += 8;
    }
    entry = tree->fast[b->bits & 511];
    len = entry >> 9;
    if (len && len <= b->valid) {
        b->bits >>= len;
        b->valid -= len;
        return entry & 511;
    }
    for (len = 1; len < 16; len++) {
        code = (code << 1) | get(b, 1);
        if (code >= tree->first[len] && code - tree->first[len] < tree->count[len]) {
            return tree->symbols[tree->offset[len] + code - tree->first[len]];
        }
    }
    b->error = 1;
    return 0;
}

int ct_storage_inflate(uint8_t *output, unsigned size, const uint8_t *source, unsigned stored)
{
    static const uint8_t order[19] = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                      11, 4,  12, 3, 13, 2, 14, 1, 15};
    static const uint16_t len_base[29] = {3,  4,  5,  6,   7,   8,   9,   10,  11, 13,
                                          15, 17, 19, 23,  27,  31,  35,  43,  51, 59,
                                          67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const uint8_t len_extra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                          2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const uint16_t dist_base[30] = {
        1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
        193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const uint8_t dist_extra[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                           6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    Bits b;
    unsigned out = 0, last;
    if (!output || !source) {
        return 0;
    }
    b.p = source;
    b.end = source + stored;
    b.bits = 0;
    b.valid = 0;
    b.error = 0;
    do {
        unsigned type, i, nlit, ndist;
        last = get(&b, 1);
        type = get(&b, 2);
        if (type == 0) {
            unsigned n, complement;
            get(&b, b.valid & 7);
            n = get(&b, 16);
            complement = get(&b, 16);
            if (b.error || (n ^ complement) != 65535 || n > size - out) {
                return 0;
            }
            while (n--) {
                output[out++] = (uint8_t)get(&b, 8);
            }
            if (b.error) {
                return 0;
            }
            continue;
        }
        if (type == 1) {
            for (i = 0; i < 288; i++) {
                lengths[i] = (uint8_t)(i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8);
            }
            if (!build(&lit_tree, lengths, 288)) {
                return 0;
            }
            memset(lengths, 5, 32);
            if (!build(&dist_tree, lengths, 32)) {
                return 0;
            }
        } else if (type == 2) {
            unsigned ncode, at = 0;
            nlit = 257 + get(&b, 5);
            ndist = 1 + get(&b, 5);
            ncode = 4 + get(&b, 4);
            if (nlit > 286 || b.error) {
                return 0;
            }
            memset(lengths, 0, 19);
            for (i = 0; i < ncode; i++) {
                lengths[order[i]] = (uint8_t)get(&b, 3);
            }
            if (!build(&dist_tree, lengths, 19)) {
                return 0;
            }
            while (at < nlit + ndist) {
                unsigned code = symbol(&b, &dist_tree), count = 1, value = code;
                if (code == 16) {
                    if (!at) {
                        return 0;
                    }
                    count = 3 + get(&b, 2);
                    value = lengths[at - 1];
                } else if (code == 17) {
                    count = 3 + get(&b, 3);
                    value = 0;
                } else if (code == 18) {
                    count = 11 + get(&b, 7);
                    value = 0;
                } else if (code > 15) {
                    return 0;
                }
                if (b.error || count > nlit + ndist - at) {
                    return 0;
                }
                while (count--) {
                    lengths[at++] = (uint8_t)value;
                }
            }
            if (!lengths[256] || !build(&lit_tree, lengths, nlit) ||
                !build(&dist_tree, lengths + nlit, ndist)) {
                return 0;
            }
        } else {
            return 0;
        }
        for (;;) {
            unsigned code = symbol(&b, &lit_tree), count, distance;
            if (b.error) {
                return 0;
            }
            if (code < 256) {
                if (out == size) {
                    return 0;
                }
                output[out++] = (uint8_t)code;
                continue;
            }
            if (code == 256) {
                break;
            }
            if (code > 285) {
                return 0;
            }
            code -= 257;
            count = len_base[code] + get(&b, len_extra[code]);
            code = symbol(&b, &dist_tree);
            if (code >= 30 || b.error) {
                return 0;
            }
            distance = dist_base[code] + get(&b, dist_extra[code]);
            if (b.error || distance > out || count > size - out) {
                return 0;
            }
            ct_storage_match_copy(output + out, distance, count);
            out += count;
        }
    } while (!last && !b.error);
    return !b.error && out == size && b.p == b.end && b.valid < 8;
}
