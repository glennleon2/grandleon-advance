#pragma GCC optimize("O2")
#include "battle_stage.h"
#include "lavos_stage.h"

/* The room's field pixels to texture pixels: the SNES drew the disc squashed. */
enum {
    WIDE_FLOOR_LINE = 91, /* floor_line in the wide shot */
    SCALE_X = STAGE_DISC * 256 / STAGE_ROOM_W,
    SCALE_Y = STAGE_DISC * 256 / STAGE_ROOM_H,
    /* The floor is seen wider than it is deep: a flatter ellipse. */
    FLOOR_FOCAL = 280,
    FLOOR_STEP = 234, /* 65536/FLOOR_FOCAL */
    FAR_X = 0,
    FAR_Y = 50,
    FAR_Z = 1400,
    FORWARD_FROM = 150,
    FORWARD_OVER = 50,
    FORWARD_MOST = 14,
    /* Staging by hand: the centre of the party stands at the top of the HUD, the
       sides near 3 and 9 o'clock on the disc. */
    CENTRE_FORWARD = 51,
    CENTRE_WIDTH = 40,
    /* Magus's zone (above field y 172): his helmet centred on the 12 o'clock flame
       and the chandelier (measured: x 120). In disc units: BOSS_FORWARD toward the camera,
       BOSS_RIGHT across; HOVER screen pixels up. */
    HOVER_FROM = 172,
    HOVER_OVER = 8,
    HOVER = 10,
    BOSS_FORWARD = 9,
    BOSS_RIGHT = 3,
    BOSS_POST_Y = 160,
    BOSS_LAND_Y = 176,
    BOSS_POST_DEPTH = (160 - STAGE_ROOM_Y) * SCALE_Y / 256 + BOSS_FORWARD - 1,
    BOSS_LAND_DEPTH = -56,
    /* The wall reads further up with each row above the floor line, the map fitted
       to the height. Its verticals stay vertical: the floor's camera is level with
       a shifted horizon, and a level camera does not converge them. */
    WALL_BOTTOM = STAGE_WALL_CELLS * 8,
    WALL_RISE = WALL_BOTTOM * 256 / WIDE_FLOOR_LINE,
    WALL_PAN_10 = 9,
    WALL_YAW_10 = 3,
    PAN_EDGE = 40,
    STATUE_TOP = 56,
    STATUE_RAISE = 6,
    /* Idle drift, one way and back. Slow enough to rebuild the rows rarely. */
    DRIFT_PERIOD = 1024,
    DRIFT_PAN = 7,
    DRIFT_YAW = 6,
    /* No bob: Magus holds still as on the SNES, and a moving foot shifts his scaled
       pieces' rounding apart. */
    BOB = 0
};

typedef struct StageRoom {
    CtStageShot wide;
    int16_t rim;         /* floor units from the room's centre to the farthest row shown */
    uint16_t texel;      /* texture pixels per floor unit, 8.8 */
    uint16_t floor_step; /* texel * 256 / FLOOR_FOCAL */
    int32_t texture_x;   /* the room's centre in the texture, 24.8 */
    int32_t texture_y;
    int16_t far;    /* floor units: rows that see past them are blank */
    int16_t nearer; /* the distance of the closer shots */
    int8_t pan_most, turn;
    uint8_t middle; /* field column a member's pan is measured from */
} StageRoom;

/* The Devourer's arena. Its field pixels are floor units across and, into the floor, each
   is ECLIPSE_DEPTH/256 of one. In the wide shot the middle member's feet are just above the
   HUD strip. */
enum {
    ECLIPSE_X = 128,
    ECLIPSE_Y = 167,
    ECLIPSE_DEPTH = 452,
    SHELL_X = 8,        /* the shell layer's scroll in the wide shot */
    SHELL_FOOT = 152,   /* field row the shell stands on */
    SHELL_CLAWS = 160,  /* field row under its claws, its picture's last */
    SHELL_GROUND = 168, /* first field row wholly on the floor */
    SHELL_PAN_64 = 77,
    SHELL_YAW_10 = 3 /* how far a pan and a turn move its feet */
};

/* Floor units past the middle that a room of Lavos shows in the first row of its floor. */
#define LAVOS_ROOM_RIM(room, floor)                                               \
    ((LAVOS_##room##_CENTRE - LAVOS_##room##_HORIZON) * LAVOS_##room##_DISTANCE / \
         (LAVOS_##room##_##floor##_ROW - LAVOS_##room##_HORIZON) -                \
     LAVOS_##room##_DISTANCE)

/* The pit's floor stops this many units, one row there, before its texture does. */
enum { INNER_FLOOR_SPARE = 9 };

static const StageRoom rooms[CT_STAGE_ROOMS] = {
    /* Wide keeps the disc's near edge just above the HUD strip (row 134). */
    [CT_STAGE_MAGUS] = {{220, 108, 50, 0, 0, 0},
                        STAGE_DISC / 2 + 16,
                        256,
                        FLOOR_STEP,
                        STAGE_TEX_CENTRE << 8,
                        STAGE_TEX_CENTRE << 8,
                        FAR_Z,
                        0,
                        0,
                        0,
                        0},
    [CT_STAGE_ECLIPSE] = {{STAGE_ECLIPSE_DISTANCE, STAGE_ECLIPSE_CENTRE, STAGE_ECLIPSE_HORIZON, 0,
                           0, 0},
                          STAGE_ECLIPSE_RIM - 12,
                          STAGE_ECLIPSE_TEXEL,
                          FLOOR_STEP * STAGE_ECLIPSE_TEXEL / 256,
                          STAGE_RAYS_X << 8,
                          STAGE_RAYS_Y << 8,
                          FAR_Z,
                          STAGE_ECLIPSE_NEARER,
                          STAGE_ECLIPSE_PAN,
                          STAGE_ECLIPSE_TURN,
                          ECLIPSE_X},
    /* The water's rings lie about the shell's feet; it has no edge before the horizon. */
    [CT_STAGE_LAVOS_SHELL] = {{LAVOS_SHELL_DISTANCE, LAVOS_SHELL_CENTRE, LAVOS_SHELL_HORIZON, 0, 0,
                               0},
                              LAVOS_ROOM_RIM(SHELL, WATER),
                              LAVOS_WATER_TEXEL,
                              LAVOS_WATER_TEXEL * 256 / FLOOR_FOCAL,
                              (LAVOS_WATER_SIDE / 2) << 8,
                              LAVOS_WATER_NEARER << 8,
                              INT16_MAX,
                              LAVOS_SHELL_DISTANCE - LAVOS_NEARER,
                              LAVOS_PAN,
                              LAVOS_TURN,
                              LAVOS_PICTURE_MIDDLE},
    [CT_STAGE_LAVOS_INNER] = {{LAVOS_INNER_DISTANCE, LAVOS_INNER_CENTRE, LAVOS_INNER_HORIZON, 0, 0,
                               0},
                              LAVOS_ROOM_RIM(INNER, FLOOR) - INNER_FLOOR_SPARE,
                              LAVOS_INNER_TEXEL,
                              LAVOS_INNER_TEXEL * 256 / FLOOR_FOCAL,
                              LAVOS_PICTURE_MIDDLE << 8,
                              LAVOS_PICTURE_MIDDLE << 8,
                              FAR_Z,
                              LAVOS_INNER_DISTANCE - LAVOS_NEARER,
                              LAVOS_PAN,
                              LAVOS_TURN,
                              LAVOS_PICTURE_MIDDLE},
    /* The vortex is a flat picture with no floor to turn about: the camera only pans. */
    [CT_STAGE_LAVOS_CORE] = {{LAVOS_CORE_DISTANCE, LAVOS_CORE_CENTRE, LAVOS_CORE_HORIZON, 0, 0, 0},
                             0,
                             0,
                             0,
                             0,
                             0,
                             FAR_Z,
                             LAVOS_CORE_DISTANCE - LAVOS_NEARER,
                             LAVOS_PAN,
                             0,
                             LAVOS_PICTURE_MIDDLE},
};

/* The opening (it replaces the overhead tilt): the stage loads on the
   wide shot, straight on (12 and 6 o'clock one vertical line), and holds it for HOLD
   frames whatever the fight does, so the camera neither pans nor turns at once. */
enum { HOLD = 72 };

/* 65536/n, so the floor's rows need no division. */
static uint16_t reciprocal[161];

static void settle(CtStageCamera *c)
{
    int16_t dist = (int16_t)(c->at.dist >> 4), centre = (int16_t)(c->at.centre >> 4),
            horizon = (int16_t)(c->at.horizon >> 4);
    int16_t pan = (int16_t)(c->at.pan >> 4), along = (int16_t)(c->at.along >> 4),
            yaw = (int16_t)(c->at.yaw >> 4);
    if (dist != c->dist || centre != c->centre || horizon != c->horizon || pan != c->pan ||
        along != c->along || yaw != c->yaw) {
        c->moved = 1;
    }
    c->dist = dist;
    c->centre = centre;
    c->horizon = horizon;
    c->pan = pan;
    c->along = along;
    c->yaw = yaw;
    c->k = (int32_t)(centre - horizon) * dist;
    c->sine = yaw;
    c->cosine = 256 - (int32_t)yaw * yaw / 512;
    /* The far rim of the floor. */
    c->floor_line = (int16_t)(horizon + c->k / (dist - along + rooms[c->room].rim));
}

/* One part of the shot, a frame nearer its target. It gathers speed a sixteenth of a unit a
   frame, cruises at half a unit, which the camera's settling every second frame shows as
   even steps of one, and slows as it arrives. */
static void ease(int16_t *at, int8_t *speed, int target)
{
    enum { UNIT = 16, SLOWING = 10, CRUISE = UNIT / 2 };

    int left = target * UNIT - *at;
    int sign = left < 0 ? -1 : 1;
    int distance = left * sign;
    int gathered = *speed * sign > 0 ? *speed * sign + 1 : 1;
    int step = distance / SLOWING;

    if (!distance) {
        *speed = 0;
        return;
    }
    if (step > CRUISE) {
        step = CRUISE;
    }
    if (step > gathered) {
        step = gathered;
    }
    if (!step) {
        step = 1;
    }
    *speed = (int8_t)(step * sign);
    *at = (int16_t)(*at + *speed);
}

void stage_camera_begin(CtStageCamera *c, enum CtStageRoom room)
{
    const CtStageShot wide = rooms[room].wide;
    c->room = (uint8_t)room;
    c->at.dist = (int16_t)(wide.dist * 16);
    c->at.centre = (int16_t)(wide.centre * 16);
    c->at.horizon = (int16_t)(wide.horizon * 16);
    c->at.pan = (int16_t)(wide.pan * 16);
    c->at.along = (int16_t)(wide.along * 16);
    c->at.yaw = (int16_t)(wide.yaw * 16);
    c->intro = 0;
    c->scene = 0;
    c->drift = 0;
    c->drifted = 0;
    c->shot = CT_STAGE_WIDE;
    c->side = 0;
    c->frame = 0;
    c->bob = 0;
    c->dist = 0;
    c->rest = 0;
    for (unsigned part = 0; part < sizeof(c->speed); ++part) {
        c->speed[part] = 0;
    }
    if (!reciprocal[1]) {
        unsigned n;
        for (n = 2; n < 161; n++) {
            reciprocal[n] = (uint16_t)(65536u / n);
        }
        reciprocal[1] = 0xFFFF;
    }
    settle(c);
    c->moved = 1;
}

/* -128..127 once per `period` (a power of two) frames. */
static int triangle(unsigned frame, unsigned period)
{
    unsigned t = (frame & (period - 1)) * 512 / period;
    return (int)(t < 256 ? t : 511 - t) - 128;
}

/* The shots move closer and lean the way of the acting or struck member. The floors'
   textures have only the cells these shots can show. */
static void lean_shot(const CtStageCamera *c, unsigned shot, int actor_x, CtStageShot *t)
{
    enum { PAN_DIVISOR = 8 };

    const StageRoom *room = rooms + c->room;
    int across = actor_x - room->middle;
    int pan = across / PAN_DIVISOR, most = room->pan_most;

    if (shot == CT_STAGE_WIDE) {
        return;
    }
    t->dist = room->nearer;
    t->pan = (int16_t)(pan > most ? most : pan < -most ? -most : pan);
    if (shot == CT_STAGE_BOSS) {
        t->yaw = c->side ? room->turn : -room->turn;
    } else if (pan) {
        t->yaw = across < 0 ? room->turn : -room->turn;
    }
}

/* The storm's lower clouds move across and back, a pixel at a time. */
static void drift_tick(CtStageCamera *c)
{
    enum { PERIOD = 1024, MOST = 10, SPAN = 128 };

    int drift = triangle(c->frame, PERIOD) * MOST / SPAN;

    if (c->room == CT_STAGE_LAVOS_SHELL && drift != c->drift) {
        c->drift = (int8_t)drift;
        c->drifted = 1;
    }
}

static int32_t staged(const CtStageCamera *c, int world_x, int world_y, int *screen_x,
                      int *screen_y);

/* The pan nearest shot->pan that shows every seated member whole once the camera has reached
   the shot. Worked out before the camera moves, so that it goes straight there. */
static int boss_pan(const CtStageCamera *c, const CtStageShot *shot, const CtStageSeats *seats)
{
    enum { MARGIN = 24, SCREEN = 240 }; /* feet nearer the edge lose part of their sprite */

    CtStageCamera there = *c;
    int least = -0x7fff, most = 0x7fff;

    there.at = (CtStageShot){(int16_t)(shot->dist * 16),    (int16_t)(shot->centre * 16),
                             (int16_t)(shot->horizon * 16), 0,
                             (int16_t)(shot->along * 16),   (int16_t)(shot->yaw * 16)};
    settle(&there);
    for (unsigned seat = 0; seat < seats->count; ++seat) {
        int x, y;
        int depth = (int)staged(&there, seats->x[seat], seats->y[seat], &x, &y);
        int past_right = (x - (SCREEN - MARGIN)) * depth / FLOOR_FOCAL;
        int past_left = (x - MARGIN) * depth / FLOOR_FOCAL;

        least = past_right > least ? past_right : least;
        most = past_left < most ? past_left : most;
    }
    if (least > most) {
        return (least + most) / 2;
    }
    return shot->pan < least ? least : shot->pan > most ? most : shot->pan;
}

void stage_camera_tick(CtStageCamera *c, unsigned shot, int actor_x, const CtStageSeats *seats)
{
    enum { REST = 16, AIM_AGAIN = 0x7fff };

    CtStageShot t = rooms[c->room].wide;
    ++c->frame;
    drift_tick(c);
    if (c->intro < HOLD) {
        /* The opening holds the wide shot whatever the fight does meanwhile. */
        ++c->intro;
        c->bob = (int8_t)(triangle(c->frame, 128) * BOB / 128);
        return;
    }
    /* Actions follow one another a few frames apart: the camera sets off home only once
       none has begun for a while. */
    if (shot != CT_STAGE_WIDE) {
        c->rest = 0;
    } else if (c->shot != CT_STAGE_WIDE && c->rest < REST) {
        ++c->rest;
        shot = c->shot;
        actor_x = c->actor_x;
    }
    c->actor_x = (int16_t)actor_x;
    /* An action's first frame also loads its graphics, so the camera moves off two frames
       later. */
    int hold = shot != c->shot;
    if (hold) {
        c->frame &= ~1u;
    }
    if (shot != c->shot) {
        if (shot == CT_STAGE_BOSS) {
            c->side ^= 1;
        }
        c->shot = (uint8_t)shot;
        c->aim_x = AIM_AGAIN;
    }
    if (c->room != CT_STAGE_MAGUS) {
        lean_shot(c, shot, actor_x, &t);
    } else if (shot == CT_STAGE_PARTY || shot == CT_STAGE_PARTY_ATTACK) {
        enum { PARTY_DISTANCE = 204, PARTY_CENTRE = 106, PARTY_YAW = 10, ATTACK_PAN_DIVISOR = 10 };

        int across = (actor_x - STAGE_ROOM_X) * SCALE_X >> 8;
        t.dist = PARTY_DISTANCE;
        t.centre = PARTY_CENTRE;
        t.yaw = (int16_t)(across < 0 ? PARTY_YAW : across > 0 ? -PARTY_YAW : 0);
        if (shot == CT_STAGE_PARTY_ATTACK) {
            t.pan = (int16_t)(across / ATTACK_PAN_DIVISOR);
        }
    } else if (shot == CT_STAGE_BOSS) {
        /* Its spells land on the party, who must stay in view too. */
        int fx = (actor_x - STAGE_ROOM_X) * SCALE_X >> 8;
        t.dist = 206;
        t.centre = 106;
        t.along = -2;
        t.yaw = c->side ? 10 : -10;
        /* Toward the member it strikes, only as far as the edge needs: a target in the
           middle of the view leaves the camera alone. */
        t.pan = (int16_t)(fx > PAN_EDGE    ? (fx - PAN_EDGE) / 2
                          : fx < -PAN_EDGE ? (fx + PAN_EDGE) / 2
                                           : 0);
        /* Closer and turned, it can push a member at 3 or 9 o'clock past the edge. */
        if (c->aim_x != actor_x) {
            c->aim_x = (int16_t)actor_x;
            c->aim_pan = (int16_t)boss_pan(c, &t, seats);
        }
        t.pan = c->aim_pan;
    } else {
        /* Idle: the camera holds still, straight on. A still camera rebuilds nothing. */
    }
    ease(&c->at.dist, c->speed + 0, t.dist);
    ease(&c->at.centre, c->speed + 1, t.centre);
    ease(&c->at.horizon, c->speed + 2, t.horizon);
    ease(&c->at.pan, c->speed + 3, t.pan);
    ease(&c->at.along, c->speed + 4, t.along);
    ease(&c->at.yaw, c->speed + 5, t.yaw);
    /* The eased place every frame, the camera itself every other: a moving camera
       rebuilds the room's 161 rows (about 30,000 cycles) at most every second frame. */
    if (!(c->frame & 1) && !hold) {
        settle(c);
    }
    c->bob = (int8_t)(triangle(c->frame, 128) * BOB / 128);
}

static int32_t project(const CtStageCamera *c, int32_t fx, int32_t fy, int focal, int *screen_x,
                       int *screen_y)
{
    int32_t rx = (fx * c->cosine - fy * c->sine) >> 8,
            ry = ((fx * c->sine + fy * c->cosine) >> 8) - c->along;
    int32_t z = c->dist - ry;
    if (z < 48) {
        z = 48;
    }
    /* A pan moves everything at a depth alike, whatever its own width: the same
       shift the floor's rows get. */
    *screen_x = 120 + (rx * focal - c->pan * FLOOR_FOCAL) / z;
    *screen_y = c->horizon + c->k / z;
    return z;
}

int stage_project_disc(const CtStageCamera *c, int disc_x, int disc_y, int *screen_x, int *screen_y)
{
    return (int)(project(c, disc_x, disc_y, FLOOR_FOCAL, screen_x, screen_y) * 298 >> 8);
}

void stage_project_floor(const CtStageCamera *c, int across, int nearer, int *screen_x,
                         int *screen_y)
{
    project(c, across, nearer, FLOOR_FOCAL, screen_x, screen_y);
}

int stage_camera_at_rest(const CtStageCamera *c)
{
    const CtStageShot *wide = &rooms[c->room].wide;

    return c->dist == wide->dist && !c->pan && !c->yaw;
}

int stage_hover(const CtStageCamera *c, int world_y)
{
    if (c->room != CT_STAGE_MAGUS || world_y >= HOVER_FROM) {
        return 0;
    }
    int hover = (HOVER_FROM - world_y) * HOVER / HOVER_OVER;
    return (hover > HOVER ? HOVER : hover) + c->bob;
}

/* Combatants stand where the staging puts them; returns their depth. */
static int32_t staged(const CtStageCamera *c, int world_x, int world_y, int *screen_x,
                      int *screen_y)
{
    int32_t fx = (world_x - STAGE_ROOM_X) * SCALE_X >> 8;
    int forward = FORWARD_MOST, hover = stage_hover(c, world_y);

    /* A division here is a library call, so each is made only where its result is used. */
    if (world_y >= HOVER_FROM) {
        int32_t across = fx < 0 ? -fx : fx;
        if (world_y < FORWARD_FROM + FORWARD_OVER) {
            forward = (world_y - FORWARD_FROM) * FORWARD_MOST / FORWARD_OVER;
        }
        if (across < CENTRE_WIDTH) {
            forward +=
                forward * CENTRE_FORWARD * (CENTRE_WIDTH - across) / (CENTRE_WIDTH * FORWARD_MOST);
        }
    } else {
        /* The boss and everything aimed at him share one place, over the far flame. */
        int rise = hover - c->bob;
        forward = rise == HOVER ? BOSS_FORWARD : BOSS_FORWARD * rise / HOVER;
        fx += rise == HOVER ? BOSS_RIGHT : BOSS_RIGHT * rise / HOVER;
    }
    int32_t z = project(c, fx, ((world_y - STAGE_ROOM_Y) * SCALE_Y >> 8) + forward, STAGE_FOCAL,
                        screen_x, screen_y);
    *screen_y -= hover;
    return z;
}

int stage_floor_under(const CtStageCamera *c, int world_y)
{
    if (c->room >= CT_STAGE_LAVOS_SHELL) {
        return lavos_stage_floor_under(c, world_y);
    }
    return c->room == CT_STAGE_ECLIPSE && world_y < SHELL_GROUND ? SHELL_GROUND : world_y;
}

void stage_project_boss(const CtStageCamera *c, int world_x, int world_y, int *screen_x,
                        int *screen_y)
{
    /* From his post (field y 160) to where his attack lands (176): over the far flame,
       hovering, down to the floor just in front of that flame. Elsewhere (a strike on
       someone) he is staged like any combatant. */
    int t = (world_y - BOSS_POST_Y) * 256 / (BOSS_LAND_Y - BOSS_POST_Y),
        across = world_x - STAGE_ROOM_X;
    if (across < -24 || across > 24 || t < 0 || t > 256) {
        (void)staged(c, world_x, world_y, screen_x, screen_y);
        return;
    }
    project(c, BOSS_RIGHT, BOSS_POST_DEPTH + (BOSS_LAND_DEPTH - BOSS_POST_DEPTH) * t / 256,
            STAGE_FOCAL, screen_x, screen_y);
    *screen_y -= HOVER * (256 - t) / 256 + c->bob;
}

int stage_shell_x(const CtStageCamera *c)
{
    return SHELL_X + (c->pan * SHELL_PAN_64 >> 6) - c->yaw * SHELL_YAW_10 / 10;
}

/* The screen row under the shell's claws. */
static int shell_bottom(const CtStageCamera *c)
{
    return c->horizon + c->k / (c->dist - c->along + STAGE_ECLIPSE_FOOT);
}

int stage_shell_y(const CtStageCamera *c)
{
    return STAGE_SHELL_ROWS - shell_bottom(c);
}

/* Where the scenes around the fight place a point on the floor: field distances unchanged from
   a point of the seats' row, as the flat arena drew them. The floor's perspective would
   widen a step to the side by half and a step near the view's edge threefold, bending the
   straight runs of a scene and pushing the Gate off the screen. Whoever stands past the
   middle member's row nears the view's lower edge at half the pace. */
static void eclipse_scene_place(const CtStageCamera *c, int world_x, int world_y, int *screen_x,
                                int *screen_y)
{
    enum { SEATS_Y = 190, EDGE_Y = 208, EDGE_DIVISOR = 2 };

    int past = world_y - EDGE_Y;

    project(c, 0, (SEATS_Y - ECLIPSE_Y) * ECLIPSE_DEPTH >> 8, STAGE_FOCAL, screen_x, screen_y);
    *screen_x += world_x - ECLIPSE_X;
    *screen_y += world_y - SEATS_Y;
    if (past > 0) {
        *screen_y -= past - past / EDGE_DIVISOR;
    }
}

int stage_camera_scene(CtStageCamera *c, int fighting)
{
    int wanted = fighting ? 0 : STAGE_SCENE_FULL;

    if (!c->frame) {
        c->scene = (uint8_t)wanted;
        return 1;
    }
    if (c->scene == wanted) {
        return 0;
    }
    c->scene = (uint8_t)(c->scene + (fighting ? -1 : 1));
    return 1;
}

/* A point of the Devourer's arena. Down to the shell's feet it is a point of the shell,
   which leans away as tools/eclipse_stage_assets.py drew it; the floor's perspective takes
   over in the few rows before the shell, so whoever walks or leaps to the Devourer meets it. */
static void eclipse_shell_place(const CtStageCamera *c, int world_x, int world_y, int *screen_x,
                                int *screen_y)
{
    enum { SCREEN_CENTRE = 120 };

    int up = world_y < SHELL_FOOT ? SHELL_CLAWS - world_y : SHELL_CLAWS - SHELL_FOOT;
    /* Above the shell's top no perspective is left to follow. */
    int high = up > 255 ? 255 : up;
    uint32_t shrink = STAGE_SHELL_LEAN * 256u / (uint32_t)(STAGE_SHELL_LEAN + high);

    *screen_x =
        SCREEN_CENTRE + SHELL_X - stage_shell_x(c) + ((world_x - ECLIPSE_X) * (int)shrink >> 8);
    *screen_y = shell_bottom(c) - (high * (int)shrink >> 8);
}

static unsigned eclipse_project(const CtStageCamera *c, int world_x, int world_y, int *screen_x,
                                int *screen_y)
{
    /* In every shot the front seat lies 146 to 157 deep and the side seats, which stand
       level with the shell and share its natural size, 174 to 185. */
    enum {
        SPAN = SHELL_GROUND - SHELL_FOOT,
        FRONT_SEATS_Y = 208,
        FAR_DEPTH = 190,
        NATURAL_DEPTH = 168,
        FRONT_DEPTH = 160
    };

    int down = world_y - SHELL_FOOT;
    int32_t depth;

    if (down <= 0) {
        eclipse_shell_place(c, world_x, world_y, screen_x, screen_y);
        return CT_STAGE_SIZE_NATURAL;
    }
    /* The perspective grows without bound toward the viewer: whoever leaps past the front
       seats, or falls off the view, goes on at natural size. */
    int past = world_y > FRONT_SEATS_Y ? world_y - FRONT_SEATS_Y : 0;
    depth = project(c, world_x - ECLIPSE_X, (world_y - past - ECLIPSE_Y) * ECLIPSE_DEPTH >> 8,
                    STAGE_FOCAL, screen_x, screen_y);
    *screen_y += past;
    if (c->scene) {
        int scene_x, scene_y;

        eclipse_scene_place(c, world_x, world_y, &scene_x, &scene_y);
        *screen_x += (scene_x - *screen_x) * c->scene / STAGE_SCENE_FULL;
        *screen_y += (scene_y - *screen_y) * c->scene / STAGE_SCENE_FULL;
        /* A scene draws everyone at natural size; the fight's sizes come with its view. */
        depth = NATURAL_DEPTH +
                (depth - NATURAL_DEPTH) * (STAGE_SCENE_FULL - c->scene) / STAGE_SCENE_FULL;
    }
    if (down < SPAN) {
        int shell_x, shell_y;

        eclipse_shell_place(c, world_x, world_y, &shell_x, &shell_y);
        shell_y += down;
        *screen_x = shell_x + (*screen_x - shell_x) * down / SPAN;
        *screen_y = shell_y + (*screen_y - shell_y) * down / SPAN;
        return CT_STAGE_SIZE_NATURAL;
    }
    return depth >= FAR_DEPTH       ? CT_STAGE_SIZE_NATURAL - 1
           : depth >= NATURAL_DEPTH ? CT_STAGE_SIZE_NATURAL
           : depth >= FRONT_DEPTH   ? CT_STAGE_SIZE_NATURAL + 1
                                    : CT_STAGE_SIZE_NATURAL + 2;
}

unsigned stage_project(const CtStageCamera *c, int world_x, int world_y, int *screen_x,
                       int *screen_y)
{
    if (c->room == CT_STAGE_ECLIPSE) {
        return eclipse_project(c, world_x, world_y, screen_x, screen_y);
    }
    if (c->room >= CT_STAGE_LAVOS_SHELL) {
        return lavos_stage_project(c, world_x, world_y, screen_x, screen_y);
    }
    int32_t z = staged(c, world_x, world_y, screen_x, screen_y);
    return z >= 290 ? 0 : z >= 190 ? 1 : z >= 170 ? CT_STAGE_SIZE_NATURAL : z >= 160 ? 3 : 4;
}

int stage_size_scale(unsigned size)
{
    /* The farthest is Magus's and the core's. No eighth lies between it and natural size. */
    static const int16_t scale[CT_STAGE_SIZES] = {STAGE_FAR_SCALE,     STAGE_NATURAL_SCALE,
                                                  STAGE_NATURAL_SCALE, STAGE_NEAR_SCALE,
                                                  STAGE_FRONT_SCALE,   LAVOS_SHELL_SCALE};
    return scale[size];
}

/* The statue is fixed to the wall: it moves as the wall's rows do. */
/* Sideways, the wall moves as the floor's far edge does: it stands there. So a small
   turn of the camera about the disc shifts it rather than turning it; a flat wall has
   no other way, and for the small angles used the verticals stay upright anyway. */
static int wall_across(const CtStageCamera *c)
{
    return (c->pan * WALL_PAN_10 - c->yaw * WALL_YAW_10) / 10;
}

int stage_far_x(const CtStageCamera *c)
{
    return FAR_X + wall_across(c) + c->shake_x;
}

static int far_y_still(const CtStageCamera *c)
{
    return FAR_Y + WIDE_FLOOR_LINE - c->floor_line;
}

int stage_statue_y(const CtStageCamera *c)
{
    /* The limit is for the camera; a shake moves this layer like every other. */
    int y = far_y_still(c) + STATUE_RAISE;
    return (y > STATUE_TOP ? STATUE_TOP : y) + c->shake_y;
}

/* A shake adds the same amount to every row's reference point: whole pixels on the wall,
   and on the floor the shake turned by the camera's angle (floor_rows: rx and ry take it
   before the turn, in units the shift divides exactly in Magus's room). So rows built for
   one shake become another's by two additions a row, with no rebuild. */
__attribute__((optimize("O2"))) void stage_shake_lines(const CtStageCamera *c, uint32_t *affine,
                                                       unsigned stride, int first, int count,
                                                       int from_x, int from_y)
{
    int dx = c->shake_x - from_x, dy = c->shake_y - from_y, y, line = c->floor_line;
    const int32_t texel = rooms[c->room].texel;
    uint32_t wall_x = (uint32_t)(dx << 8), wall_y = (uint32_t)(dy << 8);
    uint32_t floor_x = (uint32_t)((dx * c->cosine - dy * c->sine) * texel >> 8),
             floor_y = (uint32_t)((-dy * c->cosine - dx * c->sine) * texel >> 8);
    for (y = first; y < first + count; y++, affine += stride) {
        if (y < line) {
            affine[2] = (affine[2] + wall_x) & 0x0FFFFFFFu;
            affine[3] = (affine[3] + wall_y) & 0x0FFFFFFFu;
        } else if (affine[0] || affine[1] || affine[2] != STAGE_ROW_PAST ||
                   affine[3] != STAGE_ROW_PAST) {
            affine[2] = (affine[2] + floor_x) & 0x0FFFFFFFu;
            affine[3] = (affine[3] + floor_y) & 0x0FFFFFFFu;
        }
    }
}

/* Magus's wall: rows 0 to line-1, the map fitted to the height. */
static void wall_rows(const CtStageCamera *c, uint32_t *rows, unsigned wall_cnt)
{
    const int line = c->floor_line;
    const uint32_t shake_y = (uint32_t)c->shake_y << 8;
    const uint32_t wall_x =
        (uint32_t)(((STAGE_ROOM_X + wall_across(c) + c->shake_x) << 8) - 120 * 256) & 0x0FFFFFFFu;

    for (int y = 0; y < line; ++y, rows += STAGE_ROW_WORDS) {
        int32_t at = (WALL_BOTTOM << 8) - (line - y) * WALL_RISE;
        if (at >= STAGE_WALL_JOIN << 8) {
            at -= STAGE_WALL_LONGER * WALL_RISE;
            if (at < (STAGE_WALL_JOIN - 1) << 8) {
                at = (STAGE_WALL_JOIN - 1) << 8; /* the row above, again */
            }
        }
        rows[STAGE_ROW_CNT] = wall_cnt;
        rows[3] = rows[4] = 0;
        rows[5] = 256;
        rows[6] = 0;
        rows[STAGE_ROW_X] = wall_x;
        rows[STAGE_ROW_Y] = ((uint32_t)at + shake_y) & 0x0FFFFFFFu;
    }
}

/* The arena's sky: upright, unscaled and too far off for a turn to show. */
static void sky_rows(const CtStageCamera *c, uint32_t *rows)
{
    enum { SKY_X = 8, SKY_PAN_DIVISOR = 2 };

    const int line = c->floor_line;
    const uint32_t x = (uint32_t)(SKY_X + c->pan / SKY_PAN_DIVISOR + c->shake_x) << 8;
    uint32_t y = (uint32_t)(STAGE_SKY_BOTTOM - line + c->shake_y) << 8;

    for (int left = line; left > 0; --left, rows += STAGE_ECLIPSE_ROW_WORDS, y += 256) {
        rows[0] = 256;
        rows[1] = 0;
        rows[2] = x & 0x0FFFFFFFu;
        rows[3] = y & 0x0FFFFFFFu;
    }
}

/* The registers of an upright, unscaled picture's row. */
static void upright_row(uint32_t *row, unsigned cnt, int x, int y)
{
    enum { UNSCALED = 256, REFERENCE = 0x0FFFFFFF };

    row[STAGE_ROW_CNT] = cnt;
    row[3] = row[4] = 0;
    row[STAGE_ROW_AFFINE] = UNSCALED;
    row[STAGE_ROW_AFFINE + 1] = 0;
    row[STAGE_ROW_X] = (uint32_t)x & REFERENCE;
    row[STAGE_ROW_Y] = (uint32_t)(y << 8) & REFERENCE;
}

/* The storm's sky. The shell's upper spines are painted in it, so it goes wherever the
   shell's own layer goes; only the clouds below them, at the shell's sides, drift. */
static void storm_rows(const CtStageCamera *c, uint32_t *rows, unsigned back_cnt)
{
    enum { DRIFTING_ROWS = LAVOS_SHELL_WATER_ROW - LAVOS_SKY_STILL_ROWS };

    const int step = c->drift * 256 / DRIFTING_ROWS;
    const int from = lavos_stage_front_y(c) + LAVOS_SHELL_FOOT_ROW - LAVOS_SHELL_ROWS;
    int x = (lavos_stage_front_x(c) + c->shake_x) << 8;

    for (int y = 0; y < c->floor_line; ++y, rows += STAGE_ROW_WORDS) {
        if (from + y >= LAVOS_SKY_STILL_ROWS) {
            x += step;
        }
        upright_row(rows, back_cnt, x, STAGE_BACK_MAP_ROW + from + y + c->shake_y);
    }
}

/* The wall behind the inner body, which is flat. */
static void pit_rows(const CtStageCamera *c, uint32_t *rows, unsigned back_cnt)
{
    enum { LEFT = LAVOS_PICTURE_MIDDLE - 120, NEARER_HALVES = 2 };

    const int line = c->floor_line;
    const int from = STAGE_BACK_MAP_ROW + LAVOS_INNER_FLOOR_ROW - line + c->shake_y;
    const int x = ((LEFT + c->shake_x) << 8) + c->pan * 256 / NEARER_HALVES;

    for (int y = 0; y < line; ++y, rows += STAGE_ROW_WORDS) {
        upright_row(rows, back_cnt, x, from + y);
    }
}

int stage_rows_short(const CtStageCamera *c)
{
    return c->room == CT_STAGE_ECLIPSE;
}

/* The floor's rows, from the row at floor_line down. `affine` is where BG2PA|PB lies in a
   row: the words before it, when there are any, are BG2CNT and the scrolls. */
static inline __attribute__((always_inline)) void floor_rows(const CtStageCamera *c, uint32_t *rows,
                                                             unsigned stride, unsigned affine,
                                                             unsigned floor_cnt)
{
    /* The camera is read once into locals: every store to the rows may alias it, so read
       through c the compiler fetched about ten fields from EWRAM again on each row (that,
       not the arithmetic, was most of the 24,000 cycles this took). */
    const StageRoom *room = rooms + c->room;
    const int horizon = c->horizon;
    const int32_t k = c->k, cosine = c->cosine, sine = c->sine;
    const int32_t texel = room->texel, floor_step = room->floor_step;
    const int32_t texture_x = room->texture_x, texture_y = room->texture_y;
    const int32_t far = room->far;
    const int32_t floor_x = (int32_t)(c->pan + c->shake_x) * texel;
    const int32_t floor_y = (int32_t)c->along + c->dist - c->shake_y;

    rows += c->floor_line * stride;
    for (int y = c->floor_line; y < 161; ++y, rows += stride) {
        int32_t z =
            y <= horizon ? far + 1 : (int32_t)(((uint32_t)k * reciprocal[y - horizon]) >> 16);

        if (affine) {
            rows[STAGE_ROW_CNT] = floor_cnt;
            rows[3] = rows[4] = 0;
        }
        if (z > far) { /* past the map with wrapping off: transparent */
            rows[affine] = rows[affine + 1] = 0;
            rows[affine + 2] = rows[affine + 3] = STAGE_ROW_PAST;
            continue;
        }
        int32_t step = z * floor_step >> 8;
        int32_t rx = floor_x - 120 * step;
        int32_t ry = (floor_y - z) * texel;
        rows[affine] = (uint16_t)(step * cosine >> 8);
        rows[affine + 1] = (uint16_t)(-(step * sine >> 8));
        rows[affine + 2] = (uint32_t)(((rx * cosine + ry * sine) >> 8) + texture_x) & 0x0FFFFFFFu;
        rows[affine + 3] = (uint32_t)(((ry * cosine - rx * sine) >> 8) + texture_y) & 0x0FFFFFFFu;
    }
}

void stage_build_rows(const CtStageCamera *c, uint32_t *rows, unsigned wall_cnt, unsigned floor_cnt)
{
    if (c->room == CT_STAGE_ECLIPSE) {
        floor_rows(c, rows, STAGE_ECLIPSE_ROW_WORDS, 0, 0);
        sky_rows(c, rows);
    } else {
        floor_rows(c, rows, STAGE_ROW_WORDS, STAGE_ROW_AFFINE, floor_cnt);
        if (c->room == CT_STAGE_MAGUS) {
            wall_rows(c, rows, wall_cnt);
        } else if (c->room == CT_STAGE_LAVOS_SHELL) {
            storm_rows(c, rows, wall_cnt);
        } else {
            pit_rows(c, rows, wall_cnt);
        }
    }
}
