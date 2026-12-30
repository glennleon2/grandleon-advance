#include <string.h>

#include "lavos_stage.h"
#include "lavos_stage_assets.h"
#include "story_state.h"

/* ------------------------------------------------------------ the rooms -- */
int lavos_stage_room(unsigned scene, const uint8_t *global)
{
    switch (scene) {
    case LAVOS_SHELL_SCENE:
        return global[STORY_LAVOS_ARRIVAL] == STORY_LAVOS_ARRIVAL_OCEAN_PALACE
                   ? -1
                   : CT_STAGE_LAVOS_SHELL;
    case LAVOS_INNER_SCENE:
        return CT_STAGE_LAVOS_INNER;
    case LAVOS_CORE_SCENE:
        return CT_STAGE_LAVOS_CORE;
    default:
        return -1;
    }
}

/* ---------------------------------------------------------- the colours -- */
enum { BASE_PAGE = 0x2000, LIVE_PAGE = 0x2200, PAGE_MARKS = 0x3A00, ROW_COLOURS = 16 };

/* `count` colours from CGRAM word `first` on, in both palette pages, marked for upload. */
static void colours_place(uint8_t *system, unsigned first, const uint16_t *colours, unsigned count)
{
    memcpy(system + BASE_PAGE + first * 2, colours, count * 2);
    memcpy(system + LIVE_PAGE + first * 2, colours, count * 2);
    for (unsigned at = first; at < first + count; ++at) {
        system[PAGE_MARKS + at / 8] |= (uint8_t)(1u << (at & 7));
    }
}

/* Whether the live page shows the base colours: no fade or effect has changed them. */
static int colours_live(const uint8_t *system, unsigned first, unsigned count)
{
    const uint8_t *base = system + BASE_PAGE, *live = system + LIVE_PAGE;

    for (unsigned at = first * 2; at < (first + count) * 2; ++at) {
        if (base[at] != live[at]) {
            return 0;
        }
    }
    return 1;
}

/* One of the room's six palette records ($0520, FD:E39C) turns fourteen colours of a row. */
static void colours_turn(uint8_t *system, unsigned record, unsigned row, unsigned frames)
{
    enum { RECORDS = 0x0520, RECORD_BYTES = 12, TURN_UP = 0x30, LAST = 13 };

    uint8_t *entry = system + RECORDS + record * RECORD_BYTES;

    memset(entry, 0, RECORD_BYTES);
    entry[0] = TURN_UP;
    entry[1] = (uint8_t)(row * ROW_COLOURS + 1);
    entry[2] = LAST;
    entry[5] = (uint8_t)frames;
}

/* The storm's sky and the water take the rows of the room's sky and beams, which the stage
   does not show, and their two records turn the water. */
static void shell_colours(uint8_t *system)
{
    enum {
        SKY_ROW = 2,
        SKY_ROWS = 3,
        WATER_ROW = 5,
        SHELL_ROW = 7,
        TURN_FRAMES = 4,
        MIDDLE_LEVEL = CT_LAVOS_SKY_LEVELS / 2
    };

    for (unsigned row = 0; row < SKY_ROWS; ++row) {
        colours_place(system, (SKY_ROW + row) * ROW_COLOURS + 1,
                      ct_lavos_shell_sky_colours + MIDDLE_LEVEL * CT_LAVOS_SKY_SHADES,
                      CT_LAVOS_SKY_SHADES);
    }
    for (unsigned row = 0; row < CT_LAVOS_WATER_ROWS; ++row) {
        colours_place(system, (WATER_ROW + row) * ROW_COLOURS + 1,
                      ct_lavos_shell_water_colours + row * CT_LAVOS_WATER_COLOURS,
                      CT_LAVOS_WATER_COLOURS);
        colours_turn(system, row, WATER_ROW + row, TURN_FRAMES);
    }
    colours_place(system, SHELL_ROW * ROW_COLOURS + 1, ct_lavos_shell_colours + 1, ROW_COLOURS - 1);
}

void lavos_stage_sky(uint8_t *system, unsigned step)
{
    enum { SKY_ROW = 2, SKY_ROWS = 3, LEVELS_A_TURN = LAVOS_SKY_TURN / SKY_ROWS, APART = 4 };

    unsigned row = step % SKY_ROWS;
    unsigned at = (step / SKY_ROWS + row * APART) % LEVELS_A_TURN;
    unsigned level = at < CT_LAVOS_SKY_LEVELS ? at : LEVELS_A_TURN - at;
    unsigned first = (SKY_ROW + row) * ROW_COLOURS + 1;
    const uint16_t *colours = ct_lavos_shell_sky_colours + level * CT_LAVOS_SKY_SHADES;

    if (colours_live(system, first, CT_LAVOS_SKY_SHADES)) {
        colours_place(system, first, colours, CT_LAVOS_SKY_SHADES);
    } else {
        memcpy(system + BASE_PAGE + first * 2, colours, CT_LAVOS_SKY_SHADES * 2);
    }
}

void lavos_stage_colours(uint8_t *system, unsigned scene, const uint8_t *global)
{
    enum { SHADE_ROW = 3 };

    switch (lavos_stage_room(scene, global)) {
    case CT_STAGE_LAVOS_SHELL:
        shell_colours(system);
        break;
    case CT_STAGE_LAVOS_INNER:
        colours_place(system, SHADE_ROW * ROW_COLOURS + 1, ct_lavos_inner_shade_colours + 1,
                      ROW_COLOURS - 1);
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------- places on stage -- */
/* A division is a library call, and a moving camera places every fighter again each frame: so
   the constant ones are products by a rounded-up 1 / n in 0.20. They give the division's own
   result for every value below 256 * 80 over these rooms' spans. */
enum { SCREEN_MIDDLE = 120, WHOLE = 256, FRACTION_BITS = 20 };

#define PART_OF(n) (((1 << FRACTION_BITS) + (n) - 1) / (n))

/* value / 280, the fighters' focal length. */
static int over_focal(int value)
{
    enum { FOCAL = 280, EIGHTHS = 3, EXACT_BELOW = 1 << 18 };

    unsigned size = (unsigned)(value < 0 ? -value : value);

    if (size >= EXACT_BELOW) {
        return value / FOCAL;
    }
    int whole = (int)((size >> EIGHTHS) * PART_OF(FOCAL >> EIGHTHS) >> FRACTION_BITS);
    return value < 0 ? -whole : whole;
}

/* Where a room's fighters stand while its camera rests. A field row between `far_y`, where
   the enemies are, and `seat_y`, the side seats, lies between the screen rows given for the
   two; beyond the seats the same slope goes on. */
typedef struct Placing {
    int16_t far_y, seat_y;
    uint8_t far_row, seat_row;
    uint8_t far_middle, seat_middle;    /* the field columns shown in the screen's middle */
    uint16_t far_spread;                /* screen pixels to a field pixel across, 8.8 */
    uint16_t left_spread, right_spread; /* the same at the seats, on either side */
    int8_t forward;       /* rows the middle member stands nearer than his field row */
    uint8_t above;        /* a CtStageSize for the enemies' row and above it */
    uint16_t above_scale; /* field rows above it to screen rows, 8.8 */
    int32_t part_a_row;   /* a field row of the way to the seats, 0.20 */
} Placing;

static const Placing placings[] = {
    [CT_STAGE_LAVOS_SHELL -
     CT_STAGE_LAVOS_SHELL] = {LAVOS_SHELL_FIELD_FOOT, 192, LAVOS_SHELL_FOOT_ROW, 125,
                              LAVOS_PICTURE_MIDDLE, LAVOS_PICTURE_MIDDLE, LAVOS_SHELL_SCALE, 323,
                              260, 0, CT_STAGE_SIZE_SHELL, LAVOS_SHELL_SCALE,
                              PART_OF(192 - LAVOS_SHELL_FIELD_FOOT)},
    [CT_STAGE_LAVOS_INNER - CT_STAGE_LAVOS_SHELL] =
        {LAVOS_INNER_FIELD_ROWS, 175,
         LAVOS_INNER_TOP_ROW + (LAVOS_INNER_FIELD_ROWS * LAVOS_INNER_SCALE >> 8), 122,
         LAVOS_PICTURE_MIDDLE, 120, LAVOS_INNER_SCALE, 496, 366, 10, CT_STAGE_SIZE_NATURAL,
         LAVOS_INNER_SCALE, PART_OF(175 - LAVOS_INNER_FIELD_ROWS)},
    [CT_STAGE_LAVOS_CORE - CT_STAGE_LAVOS_SHELL] = {127, 160, 89, 122, LAVOS_PICTURE_MIDDLE, 120,
                                                    290, 270, 270, -6, CT_STAGE_SIZE_FAR,
                                                    STAGE_FAR_SCALE, PART_OF(160 - 127)},
};

static const Placing *placing(const CtStageCamera *c)
{
    return placings + c->room - CT_STAGE_LAVOS_SHELL;
}

/* The floor point under a place of the resting screen, seen by the camera as it is now. */
static void seen_now(const CtStageCamera *c, int *screen_x, int *screen_y)
{
    static const int16_t rest[][3] = {
        {LAVOS_SHELL_DISTANCE, LAVOS_SHELL_CENTRE, LAVOS_SHELL_HORIZON},
        {LAVOS_INNER_DISTANCE, LAVOS_INNER_CENTRE, LAVOS_INNER_HORIZON},
        {LAVOS_CORE_DISTANCE, LAVOS_CORE_CENTRE, LAVOS_CORE_HORIZON}};

    enum { NEAREST_ROWS = 8 };

    const int16_t *wide = rest[c->room - CT_STAGE_LAVOS_SHELL];
    int rows = *screen_y - wide[2];

    if (stage_camera_at_rest(c)) {
        return;
    }
    if (rows < NEAREST_ROWS) {
        rows = NEAREST_ROWS;
    }
    int above = *screen_y - wide[2] - rows;
    int depth = (wide[1] - wide[2]) * wide[0] / rows;

    int across = over_focal((*screen_x - SCREEN_MIDDLE) * depth);
    stage_project_floor(c, across, wide[0] - depth, screen_x, screen_y);
    *screen_y += above;
}

/* Everything on or above the enemies' row moves with the foot of what stands there. Many
   points share it, so it is kept until the camera moves: these rooms' shots change only the
   distance, the pan and the turn. */
static void front_foot(const CtStageCamera *c, int *screen_x, int *screen_y)
{
    static struct {
        int16_t dist, pan, yaw;
        uint8_t room;
        int x, y;
    } kept;

    if (kept.room != c->room || kept.dist != c->dist || kept.pan != c->pan || kept.yaw != c->yaw) {
        kept.room = c->room;
        kept.dist = c->dist;
        kept.pan = c->pan;
        kept.yaw = c->yaw;
        kept.x = SCREEN_MIDDLE;
        kept.y = placing(c)->far_row;
        seen_now(c, &kept.x, &kept.y);
    }
    *screen_x = kept.x;
    *screen_y = kept.y;
}

int lavos_stage_front_x(const CtStageCamera *c)
{
    int x, y;

    front_foot(c, &x, &y);
    return LAVOS_PICTURE_MIDDLE - x;
}

int lavos_stage_front_y(const CtStageCamera *c)
{
    int x, y;

    front_foot(c, &x, &y);
    switch (c->room) {
    case CT_STAGE_LAVOS_SHELL:
        return LAVOS_SHELL_ROWS - y;
    case CT_STAGE_LAVOS_INNER:
        return LAVOS_INNER_ROWS_ABOVE + placing(c)->far_row - y;
    default:
        return placing(c)->far_row - y;
    }
}

int lavos_stage_floor_under(const CtStageCamera *c, int world_y)
{
    int far_y = placing(c)->far_y;

    return world_y <= far_y ? far_y + 1 : world_y;
}

/* How far out of its place a point of the shell's room belongs to an enemy beside it: 0 to
   SIDE_FULL, by its column's distance from the middle and its rows before the shell's feet.
   The two enemies stand apart from the shell, over open water, and what strikes them goes
   with them; the middle and the party's seats keep their places. */
enum { SIDE_BITS = 4, SIDE_FULL = 1 << SIDE_BITS, SIDE_OUT = 26, SIDE_UP = 10, SIDE_ROWS = 16 };

static int beside_shell(const CtStageCamera *c, int from_middle, int down)
{
    enum { FROM = 52 };

    if (c->room != CT_STAGE_LAVOS_SHELL || from_middle <= FROM) {
        return 0;
    }
    int across = from_middle - FROM;
    int near = down > SIDE_ROWS ? SIDE_FULL - ((down - SIDE_ROWS) >> 1) : SIDE_FULL;

    across = across < SIDE_FULL ? across : SIDE_FULL;
    return near > 0 ? across * near >> SIDE_BITS : 0;
}

/* The pixels out that belongs to. The columns draw together toward the shell's row and above
   it; there more is added, so that an enemy's body stays over its feet. */
static int beside_out(int beside, int down)
{
    enum { DRAWN_IN = 7 };

    int above = down < SIDE_ROWS ? SIDE_ROWS - down : 0;
    return beside * (SIDE_OUT * SIDE_ROWS + DRAWN_IN * above) / (SIDE_FULL * SIDE_ROWS);
}

/* A pan takes the enemies beside the shell no further than the screen's edge. */
static int kept_whole(int beside, int screen_x)
{
    enum { HALF_WIDTH = 18, LAST = 2 * SCREEN_MIDDLE - HALF_WIDTH };

    if (!beside) {
        return screen_x;
    }
    return screen_x < HALF_WIDTH ? HALF_WIDTH : screen_x > LAST ? LAST : screen_x;
}

/* A point of the shell's or the body's picture, or above the last room's enemies. */
static void place_above(const CtStageCamera *c, const Placing *p, int world_x, int up,
                        int *screen_x, int *screen_y)
{
    int x, y;
    int across = (world_x - p->far_middle) * p->far_spread >> 8;
    int rows = up * p->above_scale >> 8;
    int beside = 0;

    if (c->room == CT_STAGE_LAVOS_SHELL) {
        /* Its picture leans away, as tools/lavos_stage_assets.py drew it. */
        int leaning = rows > 0 ? LAVOS_SHELL_LEAN + rows : LAVOS_SHELL_LEAN;
        across = across * LAVOS_SHELL_LEAN / leaning;
        rows = rows * LAVOS_SHELL_LEAN / leaning;

        int side = world_x < p->far_middle ? -1 : 1;
        beside = beside_shell(c, (world_x - p->far_middle) * side, 0);
        across += side * beside_out(beside, 0);
        rows += beside * SIDE_UP >> SIDE_BITS;
    }
    front_foot(c, &x, &y);
    *screen_x = kept_whole(beside, x + across);
    *screen_y = y - rows;
}

/* The size of whoever stands at a row of the resting screen: natural halfway to the seats. */
static unsigned size_at(const Placing *p, int row)
{
    enum { FRONT_ROWS = 6, FAR_ROWS = 6, MIDDLE_ROWS = 14 };

    int past = row - p->far_row;

    if (row >= p->seat_row + FRONT_ROWS) {
        return CT_STAGE_SIZE_FRONT;
    }
    if (past >= MIDDLE_ROWS) {
        return CT_STAGE_SIZE_NATURAL + 1;
    }
    return past >= FAR_ROWS ? CT_STAGE_SIZE_NATURAL : CT_STAGE_SIZE_NATURAL - 1;
}

unsigned lavos_stage_project(const CtStageCamera *c, int world_x, int world_y, int *screen_x,
                             int *screen_y)
{
    enum { MIDDLE_WIDTH = 32 }; /* field columns within which a member counts as the middle one */

    const Placing *p = placing(c);
    int down = world_y - p->far_y, span = p->seat_y - p->far_y;

    if (down <= 0) {
        place_above(c, p, world_x, -down, screen_x, screen_y);
        return p->above;
    }
    int part = down < span ? down * WHOLE * p->part_a_row >> FRACTION_BITS : WHOLE;
    int middle = p->far_middle * WHOLE + (p->seat_middle - p->far_middle) * part;
    int across = world_x * WHOLE - middle;
    int seat_spread = across < 0 ? p->left_spread : p->right_spread;
    int spread = p->far_spread + ((seat_spread - (int)p->far_spread) * part >> 8);
    int from_middle = across < 0 ? -across >> 8 : across >> 8;
    int row = p->far_row + (down * (p->seat_row - p->far_row) * p->part_a_row >> FRACTION_BITS);

    if (from_middle < MIDDLE_WIDTH) {
        row += p->forward * part * (MIDDLE_WIDTH - from_middle) / (MIDDLE_WIDTH * WHOLE);
    }
    int beside = beside_shell(c, from_middle, down);
    int out = beside_out(beside, down);

    *screen_x = SCREEN_MIDDLE + (across * spread >> 16) + (across < 0 ? -out : out);
    *screen_y = row - (beside * SIDE_UP >> SIDE_BITS);
    seen_now(c, screen_x, screen_y);
    *screen_x = kept_whole(beside, *screen_x);
    return beside > SIDE_FULL / 2 ? CT_STAGE_SIZE_FAR : size_at(p, row);
}
