#include "collision.h"

/* Source: C0:9AD3..9C5B, checked against the verified USA ROM and the
   independently assembled dscotton/ct_disassembly bank_C0.asm. The 66 slope
   selector bytes below match ROM $9BF5..$9C36. Algorithm cross-reference:
   BelthasarProject 9dcdf6261fa1b85ad282bfa82222350008633032, src/field/collision.c,
   MIT notice retained in third_party/belthasar/LICENSE. This module requires no
   emulated SNES RAM and uses the asset decoder's packed property representation. */
static const uint8_t slope_shift[22] = {0x82, 0x02, 0x02, 0x82, 0x81, 0x01, 0x01, 0x81,
                                        0x83, 0x03, 0x03, 0x83, 0x81, 0x01, 0x01, 0x81,
                                        0x83, 0x03, 0x03, 0x83, 0x82, 0x02};
static const uint8_t slope_add[22] = {0x3d, 0x03, 0x03, 0x3d, 0x7d, 0x03, 0xc3, 0x3d,
                                      0x3e, 0x23, 0x03, 0x1d, 0x3d, 0xc3, 0x03, 0x7d,
                                      0x1e, 0x03, 0x23, 0x3d, 0x3d, 0x03};
static const uint8_t slope_eor[22] = {0,   0, 255, 255, 0,   0, 255, 255, 0,   0, 255,
                                      255, 0, 0,   255, 255, 0, 0,   255, 255, 0, 0};

int collision_shape_solid(uint8_t shape, uint8_t sub_x, uint8_t sub_y)
{
    uint8_t selector;
    uint8_t value;
    if (shape == 0 || shape >= 30) {
        return 0;
    }
    if (shape == 1) {
        return 1;
    }
    if (shape >= 24) {
        switch (shape) {
        case 24:
            return (sub_x & 128) == 0;
        case 25:
            return (sub_y & 128) == 0;
        case 26:
            return (sub_x & 128) == 0 && (sub_y & 128) != 0;
        case 27:
            return (sub_x & 128) != 0 && (sub_y & 128) != 0;
        case 28:
            return (sub_x & 128) != 0 && (sub_y & 128) == 0;
        default:
            return (sub_x & 128) == 0 && (sub_y & 128) == 0;
        }
    }
    shape = (uint8_t)(shape - 2);
    selector = slope_shift[shape];
    value = (uint8_t)(sub_x >> (selector & 127));
    if (selector & 128) {
        value ^= 255;
    }
    value = (uint8_t)(value + slope_add[shape]);
    value = (uint8_t)(value - (sub_y >> 2));
    value ^= slope_eor[shape];
    return (value & 128) != 0;
}

int collision_z_solid(uint8_t tile_plane, uint8_t ignore_plane, uint8_t player_plane)
{
    if (ignore_plane) {
        return player_plane == 3;
    }
    if (tile_plane == 0) {
        return 1;
    }
    return tile_plane != 3 && tile_plane != player_plane && player_plane != 3;
}

int collision_probe(const CollisionTile *tile, uint8_t sub_x, uint8_t sub_y, uint8_t player_plane,
                    CollisionResult *result)
{
    CollisionResult local;
    if (!result) {
        result = &local;
    }
    result->shape_solid = (uint8_t)collision_shape_solid(tile->shape, sub_x, sub_y);
    if (result->shape_solid) {
        /* Solid-tail plane is raw prop2 bits3..4. zflags stores bit3 as
           INVERTED, mover stores bit4 in its bit1. Both are needed on stairs. */
        result->plane = (uint8_t)(((tile->zflags >> 1) & 1) | (tile->mover & 2));
        result->ignore_plane = (uint8_t)((tile->zflags >> 2) & 1);
    } else {
        result->plane = tile->zplane & 3;
        result->ignore_plane = tile->zflags & 1;
    }
    result->front_top = (uint8_t)((tile->zflags >> 5) & 1);
    result->front_bottom = (uint8_t)((tile->zflags >> 4) & 1);
    result->door = (uint8_t)((tile->zflags >> 3) & 1);
    result->climb_face = (uint8_t)(tile->shape == 30);
    result->blocked = (uint8_t)collision_z_solid(result->plane, result->ignore_plane, player_plane);
    return result->blocked;
}
