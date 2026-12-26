#ifndef CTA_DREAM_ROOM_H
#define CTA_DREAM_ROOM_H
#include <stdint.h>

typedef struct CtDreamRoomGraphics {
    const uint32_t *tiles;
    const uint16_t *palette, *maps[2];
    uint16_t tile_count, width, height;
} CtDreamRoomGraphics;

extern const CtDreamRoomGraphics ct_dream_room_graphics;
#endif
