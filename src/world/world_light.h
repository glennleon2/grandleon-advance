#ifndef CTA_WORLD_LIGHT_H
#define CTA_WORLD_LIGHT_H
#include <stdint.h>
#include "field_iris.h"

/* The shaped lights of the overworld's story scenes. The original draws each
   as a colour window: a table of one left and right edge per scanline, built
   by C3:0077's circle and reshaped by the routine that asked for it. Here a
   light is only its measurements, and the renderer builds the edges. */
typedef enum WorldLightShape {
    WORLD_LIGHT_NONE,
    WORLD_LIGHT_DISC, /* C2:7911: a circle */
    WORLD_LIGHT_DOME, /* C2:7981: its lower half is half as tall */
    WORLD_LIGHT_OVAL, /* C6:E368/E391: both halves are half as tall */
    WORLD_LIGHT_BEAM  /* C6:E498/E4BE: an upright bar with round ends */
} WorldLightShape;

/* The original builds two window tables, on HDMA channels 1 and 2. */
enum { WORLD_LIGHTS = 2, WORLD_LIGHT_EMPTY = 0x0001 };

typedef struct WorldLight {
    uint8_t shape;
    uint8_t radius;
    int16_t x; /* centre, SNES screen pixels */
    int16_t y;
    uint16_t length; /* a beam's lines below its centre */
} WorldLight;

/* Per-line strengths of the fixed colour (HDMA to COLDATA). */
typedef enum WorldLevels {
    WORLD_LEVELS_NONE,
    WORLD_LEVELS_FOOT, /* C6:E170/E1FF: full, fading out below a line */
    WORLD_LEVELS_SHADE /* C6:E072/E568: darkness drawn up off the screen */
} WorldLevels;

/* The light's edges on each SNES line: left | right << 8, both inclusive;
   left > right on a line it does not reach. `circle` is its circle. */
void world_light_rows(const WorldLight *light, uint16_t rows[FIELD_IRIS_LINES],
                      const uint16_t circle[FIELD_IRIS_LINES]);
/* C3:0077's circle around column x, as world_light_rows cuts shapes from. */
void world_light_circle(uint8_t x, uint8_t radius, uint16_t circle[FIELD_IRIS_LINES]);
/* The fixed colour's strength, 0-31, on an SNES line. */
unsigned world_light_level(WorldLevels levels, unsigned position, unsigned line);
/* Half the width of a circle `offset` lines from its centre. */
unsigned world_light_half_width(unsigned radius, unsigned offset);
#endif
