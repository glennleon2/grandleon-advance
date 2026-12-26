#include "attract_oam.h"
#include "platform.h"

enum { OAM_SLOT_MASK = 127, OAM_ENTRY_WORDS = 4 };

/* Sprite motion codes, as tools/stream_oam_motion.py writes them. */
enum {
    MOTION_RANGE = 5,
    MOTION_SPAN = 2 * MOTION_RANGE + 1,
    MOTION_TILE = MOTION_SPAN * MOTION_SPAN,
    MOTION_SKIP_FIRST = 2 * MOTION_TILE,
    MOTION_WHOLE = MOTION_SKIP_FIRST + 4,
    MOTION_DESCENDING = 0x80,
    /* move / MOTION_SPAN as (move * 373) >> 12, exact for every move code. */
    MOTION_DIVIDE = 373,
    MOTION_DIVIDE_SHIFT = 12,
};

static inline __attribute__((always_inline)) const uint8_t *
apply_attr(uint16_t *attribute, const uint8_t *command, int byte_xor)
{
    if (byte_xor) {
        *attribute ^= *command;
        return command + 1;
    }
    *attribute = (uint16_t)(command[0] | (unsigned)command[1] << 8);
    return command + 2;
}

/* The group mask is constant throughout the loop. Each specialization
   reads the unaligned command without branching on each sprite's fields. */
static inline __attribute__((always_inline)) const uint8_t *
apply_fields(uint16_t *oam, const uint8_t *command, unsigned mask, int byte_xor)
{
    unsigned count = *command++;
    while (count--) {
        uint16_t *entry = oam + (*command++ & OAM_SLOT_MASK) * OAM_ENTRY_WORDS;
        if (mask & OAM_ATTR_0) {
            command = apply_attr(entry, command, byte_xor);
        }
        if (mask & OAM_ATTR_1) {
            command = apply_attr(entry + 1, command, byte_xor);
        }
        if (mask & OAM_ATTR_2) {
            command = apply_attr(entry + 2, command, byte_xor);
        }
    }
    return command;
}

static inline __attribute__((always_inline)) const uint8_t *
apply_group(uint16_t *oam, const uint8_t *command, unsigned mask, int byte_xor)
{
    switch (mask) {
    case OAM_ATTR_0:
        return apply_fields(oam, command, OAM_ATTR_0, byte_xor);
    case OAM_ATTR_1:
        return apply_fields(oam, command, OAM_ATTR_1, byte_xor);
    case OAM_ATTR_0 | OAM_ATTR_1:
        return apply_fields(oam, command, OAM_ATTR_0 | OAM_ATTR_1, byte_xor);
    case OAM_ATTR_2:
        return apply_fields(oam, command, OAM_ATTR_2, byte_xor);
    case OAM_ATTR_0 | OAM_ATTR_2:
        return apply_fields(oam, command, OAM_ATTR_0 | OAM_ATTR_2, byte_xor);
    case OAM_ATTR_1 | OAM_ATTR_2:
        return apply_fields(oam, command, OAM_ATTR_1 | OAM_ATTR_2, byte_xor);
    case OAM_FULL_MASK:
        return apply_fields(oam, command, OAM_FULL_MASK, byte_xor);
    default:
        return command;
    }
}

RECORDED_HOT const uint8_t *attract_apply_oam_fields(uint16_t *oam, const uint8_t *command,
                                                     unsigned mask)
{
    return apply_group(oam, command, mask, 0);
}

RECORDED_HOT const uint8_t *attract_apply_oam_xor(uint16_t *oam, const uint8_t *command,
                                                  unsigned mask)
{
    return apply_group(oam, command, mask, 1);
}

/* Each slot reads its source sprite before writing, and the packer orders
   the source slots so none is overwritten before it is read. */
RECORDED_HOT const uint8_t *attract_apply_oam_motion(uint16_t *oam, const uint8_t *command)
{
    unsigned first = command[0];
    unsigned count = command[1];
    unsigned source = command[2];
    int step = (source & MOTION_DESCENDING) ? -1 : 1;
    unsigned slot = step < 0 ? first + count - 1 : first;

    source &= OAM_SLOT_MASK;
    command += 3;
    while (count) {
        unsigned code = *command++;
        uint16_t *entry = oam + slot * OAM_ENTRY_WORDS;

        if (code >= MOTION_SKIP_FIRST) {
            if (code < MOTION_WHOLE) {
                source += step * (int)(code - MOTION_SKIP_FIRST + 1);
                continue;
            }
            entry[0] = (uint16_t)(command[0] | (unsigned)command[1] << 8);
            entry[1] = (uint16_t)(command[2] | (unsigned)command[3] << 8);
            entry[2] = (uint16_t)(command[4] | (unsigned)command[5] << 8);
            command += 6;
        } else {
            const uint16_t *from = oam + source * OAM_ENTRY_WORDS;
            unsigned move = code >= MOTION_TILE ? code - MOTION_TILE : code;
            unsigned row = (move * MOTION_DIVIDE) >> MOTION_DIVIDE_SHIFT;
            int dy = (int)row - MOTION_RANGE;
            int dx = (int)(move - row * MOTION_SPAN) - MOTION_RANGE;
            unsigned y = from[0];
            unsigned x = from[1];
            unsigned tile = from[2];

            if (code >= MOTION_TILE) {
                tile ^= *command++;
            }
            entry[0] = (uint16_t)((y & 0xFF00) | ((y + (unsigned)dy) & 0xFF));
            entry[1] = (uint16_t)((x & 0xFE00) | ((x + (unsigned)dx) & 0x1FF));
            entry[2] = (uint16_t)tile;
            source += step;
        }
        slot += step;
        --count;
    }
    return command;
}
