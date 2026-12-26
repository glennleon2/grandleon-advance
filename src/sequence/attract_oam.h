#ifndef CTA_ATTRACT_OAM_H
#define CTA_ATTRACT_OAM_H

#include <stdint.h>

enum {
    OP_OAM_FIELDS = 8,
    OP_OAM_XOR = 16,
    OAM_ATTR_0 = 1 << 0,
    OAM_ATTR_1 = 1 << 1,
    OAM_ATTR_2 = 1 << 2,
    OAM_PARTIAL_FIRST = 1,
    OAM_PARTIAL_LAST = 6,
    OAM_FULL_MASK = OAM_ATTR_0 | OAM_ATTR_1 | OAM_ATTR_2,
    OP_OAM_MOTION = 24,
};

/* Apply one masked update to the sprite shadow and return the next opcode. */
const uint8_t *attract_apply_oam_fields(uint16_t *oam, const uint8_t *command, unsigned mask);
/* XOR the selected attribute low bytes and return the next opcode. */
const uint8_t *attract_apply_oam_xor(uint16_t *oam, const uint8_t *command, unsigned mask);
/* Fill a run of slots by moving the previous frame's sprites, in place
   (tools/stream_oam_motion.py), and return the next opcode. */
const uint8_t *attract_apply_oam_motion(uint16_t *oam, const uint8_t *command);

#endif
