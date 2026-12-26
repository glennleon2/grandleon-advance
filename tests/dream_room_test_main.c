/* Graphics admission cartridge: source room only, not a playable encounter. */
#include "platform.h"
#include "dream_room.h"

int main(void)
{
    const CtDreamRoomGraphics *r = &ct_dream_room_graphics;
    unsigned y = 0;
    platform_init();
    platform_copy32(r->tiles, (void *)0x06000000, r->tile_count * 8);
    platform_copy16(r->palette, (void *)0x05000000, 256);
    platform_copy16(r->maps[0], (void *)0x0600E000, 1024);
    platform_copy16(r->maps[1], (void *)0x0600E800, 1024);
    REG16(0x04000008) = (28 << 8) | 2;
    REG16(0x0400000A) = (29 << 8) | 3;
    REG16(0x04000010) = REG16(0x04000014) = 8;
    REG_DISPCNT = 0x0300;
    for (;;) {
        while (REG_VCOUNT >= 160) {}
        while (REG_VCOUNT < 160) {}
        if (!(REG_KEYINPUT & 0x80)) {
            y = 96;
        }
        if (!(REG_KEYINPUT & 0x40)) {
            y = 0;
        }
        REG16(0x04000012) = REG16(0x04000016) = (uint16_t)y;
        debug_frame();
    }
}
