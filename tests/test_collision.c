#include "collision.h"

uint32_t collision_test_count;
uint32_t collision_test_fail_line;
#define CHECK(c)                                 \
    do {                                         \
        ++collision_test_count;                  \
        if (!(c)) {                              \
            collision_test_fail_line = __LINE__; \
            return __LINE__;                     \
        }                                        \
    } while (0)

/* FNVs produced by executing the original C0:9AD3 routine's actual ROM
   instructions in a bounded 8-bit 65816 leaf interpreter, 16x16 pixel points
   per shape (y-major, subcoords = pixels*16). These independently catch slope
   sign, quadrant ordering, and uint8 wrap errors in the native implementation. */
static const uint32_t original_shape_hash[32] = {
    0xe6a1d1c5u, 0x78d762c5u, 0x6de00da5u, 0xdf8abed5u, 0x74693825u, 0x134af275u, 0x538eda3du,
    0x56a06885u, 0xbdd40f45u, 0xec73c68du, 0x10b8430du, 0x008a3ebau, 0xd41a058du, 0x38bce30du,
    0x4627397du, 0xc26ae0c5u, 0x2e6a7785u, 0x54dc35cdu, 0x4e4b9b8du, 0x82d6efedu, 0xe911173au,
    0xf93f1b8du, 0x6de00da5u, 0xdf8abed5u, 0x1fc46245u, 0x71b91a45u, 0xabb0da05u, 0x28b11205u,
    0xfda59205u, 0x5ab55a05u, 0xe6a1d1c5u, 0xe6a1d1c5u};

int collision_run_tests(void)
{
    unsigned shape, x, y, plane;
    CollisionResult result;
    /* Real bedroom staircase, scene 2 tile (23,13): its slope's nominal
       open half is plane 0 (blocked), solid half is plane 1 (walkable). */
    CollisionTile bedroom_stair = {23, 0, 2, 1};
    /* Shared house map tile (14,29): solid-half plane 2 comes from the
       otherwise easily-lost prop2 bit4 (mover bit1). */
    CollisionTile other_stair = {22, 2, 0, 2};
    CollisionTile flags_tile = {0, 1, 0x38, 0};
    collision_test_count = 0;
    collision_test_fail_line = 0;
    for (shape = 0; shape < 32; ++shape) {
        uint32_t hash = 2166136261u;
        for (y = 0; y < 16; ++y) {
            for (x = 0; x < 16; ++x) {
                hash = (hash ^ (uint32_t)collision_shape_solid((uint8_t)shape, (uint8_t)(x * 16),
                                                               (uint8_t)(y * 16))) *
                       16777619u;
            }
        }
        CHECK(hash == original_shape_hash[shape]);
    }
    for (plane = 1; plane <= 3; ++plane) {
        CHECK(collision_z_solid(0, 0, (uint8_t)plane));
        CHECK(!collision_z_solid(3, 0, (uint8_t)plane));
        CHECK(!collision_z_solid((uint8_t)plane, 0, (uint8_t)plane));
        CHECK(collision_z_solid(0, 1, (uint8_t)plane) == (plane == 3));
    }
    CHECK(collision_z_solid(1, 0, 2));
    CHECK(collision_z_solid(2, 0, 1));
    CHECK(!collision_z_solid(1, 0, 3));
    /* On this authentic stair tile crossing the mathematical slope reverses
       passability because the two halves use different planes. */
    CHECK(!collision_probe(&bedroom_stair, 0, 240, 1, &result));
    CHECK(result.shape_solid && result.plane == 1 && !result.ignore_plane);
    CHECK(collision_probe(&bedroom_stair, 240, 0, 1, &result));
    CHECK(!result.shape_solid && result.plane == 0);
    CHECK(!collision_probe(&other_stair, 240, 240, 2, &result));
    CHECK(result.plane == 2);
    CHECK(!collision_probe(&flags_tile, 128, 128, 1, &result));
    CHECK(result.front_top && result.front_bottom && result.door);
    flags_tile.zflags = 1;
    CHECK(!collision_probe(&flags_tile, 0, 0, 2, &result));
    CHECK(result.ignore_plane);
    CHECK(collision_probe(&flags_tile, 0, 0, 3, &result));
    flags_tile.shape = 30;
    CHECK(!collision_probe(&flags_tile, 0, 0, 1, &result));
    CHECK(result.climb_face);
    return 0;
}
