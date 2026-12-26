#ifndef CHRONO_ADVANCE_COLLISION_H
#define CHRONO_ADVANCE_COLLISION_H

#include <stdint.h>

/* Packed fields emitted by maps.scene_props. Coordinates passed to the shape
   evaluator are the low byte of the SNES 12.4 position: pixel low nibble * 16.
   The foot origin is bottom-centre, and the collision body extends 7 px left,
   7 px right, and 7 px upward (the source feeler distance is $70). */
typedef struct CollisionTile {
    uint8_t shape;
    uint8_t zplane;
    uint8_t zflags;
    uint8_t mover;
} CollisionTile;

enum { COLLISION_MOVER_SOLID = 1, COLLISION_SOLID_PLANE_HIGH = 2, COLLISION_BATTLE_WALL = 4 };

/* Mover bits 3..6 hold the source prop1 conveyor nibble ($7E7000 bits 0..3):
   bits 0..1 the direction (up, down, left, right), bits 2..3 the speed. */
enum {
    COLLISION_CONVEYOR_SHIFT = 3,
    COLLISION_CONVEYOR_MASK = 0x0F << COLLISION_CONVEYOR_SHIFT,
    /* Bits a tile copy takes from the prop1 layer rather than prop2. */
    COLLISION_PROP1_MOVER_BITS = COLLISION_BATTLE_WALL | COLLISION_CONVEYOR_MASK
};

typedef struct CollisionResult {
    uint8_t blocked;
    uint8_t shape_solid; /* Tail choice, not the final plane verdict. */
    uint8_t plane;
    uint8_t ignore_plane;
    uint8_t front_top;
    uint8_t front_bottom;
    uint8_t door;
    uint8_t climb_face; /* Shape 30, the climbing face (C0:9E20 sets $1D34 bit 2). */
} CollisionResult;

/* C0:9AD3..9BF4 slope/half/quadrant tail selection. */
int collision_shape_solid(uint8_t shape, uint8_t sub_x, uint8_t sub_y);

/* C0:9C37..9C5B plane gate. The ignore bit means pass unless plane == 3. */
int collision_z_solid(uint8_t tile_plane, uint8_t ignore_plane, uint8_t player_plane);

/* Decode the packed tile and then apply the plane gate. A caller commits plane
   and sprite priorities only on a successful step with ignore_plane == 0.
   In particular, a shape's solid half CAN be passable on the same plane. */
int collision_probe(const CollisionTile *tile, uint8_t sub_x, uint8_t sub_y, uint8_t player_plane,
                    CollisionResult *result);

#endif
