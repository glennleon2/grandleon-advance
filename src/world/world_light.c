/* The overworld story scenes' shaped lights. See docs/world-ambient.md. */
#include "world_light.h"

/* A scene can shape two lights every frame; at -Os they cost twice as much. */
#pragma GCC optimize("O2")

static void put_row(uint16_t rows[FIELD_IRIS_LINES], int line, uint16_t edges)
{
    if (line >= 0 && line < FIELD_IRIS_LINES) {
        rows[line] = edges;
    }
}

/* The upper half of a circle on the screen's last line, where no row of it is
   cut off: `offset` lines above its centre is row CIRCLE_CENTRE - 1 - offset. */
enum { CIRCLE_CENTRE = FIELD_IRIS_LINES - 1 };

/* C3:0142-0175: the circle's upper half, then the same rows below its centre.
   A dome (C3:0153) keeps only every second one of those. */
static void build_disc(const WorldLight *light, uint16_t rows[FIELD_IRIS_LINES],
                       const uint16_t circle[FIELD_IRIS_LINES])
{
    int dome = light->shape == WORLD_LIGHT_DOME;
    int i;

    for (i = 0; i < light->radius && i < CIRCLE_CENTRE; i++) {
        put_row(rows, light->y - 1 - i, circle[CIRCLE_CENTRE - 1 - i]);
        if (!dome) {
            put_row(rows, light->y + i, circle[CIRCLE_CENTRE - 1 - i]);
        } else if (i < light->radius / 2) {
            put_row(rows, light->y + i, circle[CIRCLE_CENTRE - 2 - 2 * i]);
        }
    }
}

/* C6:E3DD-E445: rows of a circle are thinned to every second one, towards
   its centre line, above it and below it alike. */
static void build_oval(const WorldLight *light, uint16_t rows[FIELD_IRIS_LINES],
                       const uint16_t circle[FIELD_IRIS_LINES])
{
    int half = light->radius / 2;
    int i;

    for (i = 0; i < half && 2 * i + 1 < CIRCLE_CENTRE; i++) {
        uint16_t edges = circle[CIRCLE_CENTRE - 2 - 2 * i];

        put_row(rows, light->y - 1 - i, edges);
        put_row(rows, light->y + i, edges);
    }
}

/* C6:E4FF-E566: the circle's upper half stays above the centre, its lower half
   moves down by the beam's length, and the centre's edges fill the lines
   between. A beam of radius 0 is one pixel wide and has no ends. */
static void build_beam(const WorldLight *light, uint16_t rows[FIELD_IRIS_LINES],
                       const uint16_t circle[FIELD_IRIS_LINES])
{
    uint16_t middle =
        light->radius ? circle[CIRCLE_CENTRE - 1] : (uint16_t)((light->x & 0xFF) * 0x101);
    int end = light->y + light->length;
    int line;
    int i;

    for (line = light->y < 0 ? 0 : light->y; line < end && line < FIELD_IRIS_LINES; line++) {
        rows[line] = middle;
    }
    for (i = 0; i < light->radius && i < CIRCLE_CENTRE; i++) {
        put_row(rows, light->y - 1 - i, circle[CIRCLE_CENTRE - 1 - i]);
        put_row(rows, end - 1 + i, circle[CIRCLE_CENTRE - 1 - i]);
    }
}

void world_light_circle(uint8_t x, uint8_t radius, uint16_t circle[FIELD_IRIS_LINES])
{
    enum { KEEP_OTHER_ROWS = 0x80 };

    field_iris_build_mode(circle, x, CIRCLE_CENTRE, radius, KEEP_OTHER_ROWS);
}

void world_light_rows(const WorldLight *light, uint16_t rows[FIELD_IRIS_LINES],
                      const uint16_t circle[FIELD_IRIS_LINES])
{
    unsigned i;

    for (i = 0; i < FIELD_IRIS_LINES; i++) {
        rows[i] = WORLD_LIGHT_EMPTY;
    }
    switch (light->shape) {
    case WORLD_LIGHT_DISC:
    case WORLD_LIGHT_DOME:
        build_disc(light, rows, circle);
        break;
    case WORLD_LIGHT_OVAL:
        build_oval(light, rows, circle);
        break;
    case WORLD_LIGHT_BEAM:
        build_beam(light, rows, circle);
        break;
    default:
        break;
    }
}

unsigned world_light_level(WorldLevels levels, unsigned position, unsigned line)
{
    enum { FULL = 31, SCREEN = 224, SHADE_STEP = 8 };

    enum { FOOT_TOP = 16, FOOT_HALF = 16, FOOT_END = 48, FOOT_REST = 160 };

    if (levels == WORLD_LEVELS_SHADE) {
        unsigned at = line + position;
        unsigned steps;

        if (at < SCREEN) {
            return FULL;
        }
        steps = (at - SCREEN) / SHADE_STEP;
        return steps < FULL - 1 ? FULL - 1 - steps : 0;
    }
    if (line < position) {
        return FULL;
    }
    line -= position;
    if (line < FOOT_HALF) {
        return FOOT_TOP - line / 2;
    }
    if (line < FOOT_END) {
        return FOOT_TOP / 2 - (line - FOOT_HALF) / 4;
    }
    /* C6:E1FF leaves its last row behind it as it climbs. */
    return line + position < FOOT_REST ? 1 : 0;
}

unsigned world_light_half_width(unsigned radius, unsigned offset)
{
    unsigned width = radius;

    if (offset >= radius) {
        return 0;
    }
    while (width * width + offset * offset > radius * radius) {
        width--;
    }
    return width;
}
