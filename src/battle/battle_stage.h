#ifndef CTA_BATTLE_STAGE_H
#define CTA_BATTLE_STAGE_H
#include <stdint.h>

/* A boss room shown as a 2.5D stage: its floor disc in perspective, its walls
   leaning away above the floor line, the statue hazed behind them, actors as upright billboards at
   their projected feet. Only the picture changes: every battle rule keeps using field coordinates
   (see docs/battle-stage.md for the Magus fight's exception to matching the ROM).

   Two fights have a stage. The constants here are Magus's room. The Dream Devourer's arena
   (scene 592) is an open floor of rays under a night sky, with the Devourer's shell
   leaning back on it.

   Floor space is the room's flattened disc, in texture pixels from its centre.
   A row y of the screen sees the depth z=k/(y-horizon); a point at depth z is
   drawn at STAGE_FOCAL/z times its size. */
enum {
    STAGE_DISC = 136,       /* texture diameter, 17 cells */
    STAGE_TEX_CENTRE = 124, /* of the 256x256 affine map (cells 7..23) */
    STAGE_FOCAL = 220,
    STAGE_ROOM_X = 120,
    STAGE_ROOM_Y = 208, /* the disc's centre in the field */
    STAGE_ROOM_W = 96,
    STAGE_ROOM_H = 80,     /* its flattened size in the field */
    STAGE_WALL_CELLS = 13, /* rows in the wall's map: arches (6-10), then 16-23 to the bases */
    /* The wall's map row just below the inner pillars' feet: the lines below it stand
       STAGE_WALL_LONGER lower, so the middle pairs' bases and the low wall end nearer
       the disc while the inner pillars keep their length. */
    STAGE_WALL_JOIN = 88,
    STAGE_WALL_LONGER = 2,
    /* One HBlank row, from BG2CNT: BG2CNT|BG3CNT, four scroll words, BG2PA|PB,
       BG2PC|PD, BG2X, BG2Y. */
    STAGE_ROW_CNT = 0,
    STAGE_ROW_BG0 = 1,
    STAGE_ROW_BG1 = 2,
    STAGE_ROW_AFFINE = 5,
    STAGE_ROW_X = 7,
    STAGE_ROW_Y = 8,
    STAGE_ROW_WORDS = 9,
    /* The Devourer's rows change nothing above BG2PA, so they are its four words alone. */
    STAGE_ECLIPSE_ROW_WORDS = 4
};

/* BG2X and BG2Y of a floor row past the map: transparent, and no shake moves it. */
#define STAGE_ROW_PAST 0x0F000000u

/* The last three are the fight in 1999 A.D. (src/lavos_stage.h): Lavos's shell on the water,
   the body inside it, and the last room's vortex, which has no floor to draw. */
enum CtStageRoom {
    CT_STAGE_MAGUS,
    CT_STAGE_ECLIPSE,
    CT_STAGE_LAVOS_SHELL,
    CT_STAGE_LAVOS_INNER,
    CT_STAGE_LAVOS_CORE,
    CT_STAGE_ROOMS
};

/* The Devourer's arena. tools/eclipse_stage_assets.py draws its tiles to these numbers. */
enum {
    /* The wide shot, and how the other shots move from it. */
    STAGE_ECLIPSE_DISTANCE = 200,
    STAGE_ECLIPSE_CENTRE = 107,
    STAGE_ECLIPSE_HORIZON = 15,
    STAGE_ECLIPSE_NEARER = 188,
    STAGE_ECLIPSE_PAN = 6,
    STAGE_ECLIPSE_TURN = 10,
    /* Floor units past the room's centre: the shell's feet, the rays' centre under it, and
       the disc's far rim. The rim is an arc of radius STAGE_ECLIPSE_BEND. */
    STAGE_ECLIPSE_FOOT = 30,
    STAGE_RAYS_DEPTH = 76,
    STAGE_ECLIPSE_RIM = 300,
    STAGE_ECLIPSE_BEND = 330,
    /* The texture: 1/256 pixels a floor unit, and the pixel of the room's centre. */
    STAGE_ECLIPSE_TEXEL = 104,
    STAGE_RAYS_X = 128,
    STAGE_RAYS_Y = 125,
    /* The sky in the same map: its rows of cells. */
    STAGE_SKY_FIRST = 24,
    STAGE_SKY_ROWS = 7,
    /* The shell's picture: rows high, the top few above the screen in every shot, and the
       source rows above its feet at which it is half as large. */
    STAGE_SHELL_ROWS = 99,
    STAGE_SHELL_LEAN = 320
};

#define STAGE_SKY_BOTTOM ((STAGE_SKY_FIRST + STAGE_SKY_ROWS) * 8)

/* dist: camera to disc centre. centre: screen row of the disc centre.
   horizon: screen row of the vanishing line. pan, along: where the camera looks
   across and into the floor. yaw: 1/256 radian, small. */
typedef struct CtStageShot {
    int16_t dist, centre, horizon, pan, along, yaw;
} CtStageShot;

typedef struct CtStageCamera {
    CtStageShot at; /* 12.4 fixed */
    int32_t k, sine, cosine;
    int16_t dist, centre, horizon, pan, along, yaw;
    int16_t floor_line; /* first screen row of floor; far end above it */
    uint16_t frame;
    int8_t bob;              /* the hovering boss's rise and fall */
    int8_t shake_x, shake_y; /* an effect's shake moves the whole room */
    uint8_t moved;           /* the raster needs a rebuild */
    uint8_t shot, side;
    uint8_t room;    /* enum CtStageRoom */
    uint8_t intro;   /* frames of the opening hold run */
    int8_t speed[6]; /* of each part of `at`, a frame */
    uint8_t rest;    /* frames since the last action, up to its hold */
    int16_t actor_x; /* the seat the shot follows */
    int16_t aim_x;   /* field x the boss shot's pan was worked out for */
    int16_t aim_pan; /* that pan, with the whole party in view */
    int8_t drift;    /* how far the storm's sky has moved across, in pixels */
    uint8_t drifted; /* the sky's rows need a rebuild, though no point moved */
    uint8_t scene;   /* how far the Devourer's arena is placed for a scene, not its fight */
} CtStageCamera;

/* CtStageCamera.scene when no fight runs; it changes by one a frame. */
enum { STAGE_SCENE_FULL = 32 };

enum CtStageShotId { CT_STAGE_WIDE, CT_STAGE_PARTY, CT_STAGE_BOSS, CT_STAGE_PARTY_ATTACK };

/* The opening: the room's wide shot, straight on, held still a while. */
void stage_camera_begin(CtStageCamera *c, enum CtStageRoom room);

/* The party's seats in the field. */
typedef struct CtStageSeats {
    int16_t x[3], y[3];
    uint8_t count;
} CtStageSeats;

/* Advance the shot by one frame. actor_x is the seat of the member who acts or is struck;
   the boss shot keeps every one of `seats` whole on screen. */
void stage_camera_tick(CtStageCamera *c, unsigned shot, int actor_x, const CtStageSeats *seats);
/* Ease the Devourer's arena between its scenes' placement and its fight's. Returns whether
   the projected points moved. */
int stage_camera_scene(CtStageCamera *c, int fighting);
/* A point on the disc, in texture pixels from its centre. Returns its OBJ affine
   scale: 256/size, 8.8. */
int stage_project_disc(const CtStageCamera *c, int disc_x, int disc_y, int *screen_x,
                       int *screen_y);
/* Project a combatant or effect and return its size class for that depth. */
unsigned stage_project(const CtStageCamera *c, int world_x, int world_y, int *screen_x,
                       int *screen_y);
/* Magus's own placement (this fight's exception): hovering at his post, and when his
   attack brings him down, settled just in front of the 12 o'clock flame. */
void stage_project_boss(const CtStageCamera *c, int world_x, int world_y, int *screen_x,
                        int *screen_y);
/* How far stage_project lifts a point of this field row off the floor: the hover given to
   everything aimed at Magus. The Devourer's arena has none. */
int stage_hover(const CtStageCamera *c, int world_y);
/* The field row whose floor lies under this one: under the Devourer's shell, the row before
   its claws. */
int stage_floor_under(const CtStageCamera *c, int world_y);

/* A combatant's size for its depth: CT_STAGE_SIZE_FAR smallest .. CT_STAGE_SIZE_FRONT largest,
   CT_STAGE_SIZE_NATURAL exactly 1:1. stage_size_scale is its size, 8.8. After those five
   comes the size of the parts on Lavos's shell, as its picture is drawn. */
enum {
    CT_STAGE_SIZE_FAR,
    CT_STAGE_SIZE_NATURAL = 2,
    CT_STAGE_SIZE_FRONT = 4,
    CT_STAGE_SIZE_SHELL,
    CT_STAGE_SIZES
};

/* Sizes in eighths: a side of 16, 32 or 64 pixels becomes an even number of pixels, so a
   combatant's pieces are drawn at their exact size (stage_piece_side). */
enum {
    STAGE_FAR_SCALE = 7 * 32,
    STAGE_NATURAL_SCALE = 8 * 32,
    STAGE_NEAR_SCALE = 9 * 32,
    STAGE_FRONT_SCALE = 10 * 32
};

int stage_size_scale(unsigned size);
int stage_far_x(const CtStageCamera *c);
/* The statue's scroll: at the very top of the screen, none of it ever cut off. */
int stage_statue_y(const CtStageCamera *c);
/* The Devourer's shell: the scroll of its layer, without an effect's shake. */
int stage_shell_x(const CtStageCamera *c);
int stage_shell_y(const CtStageCamera *c);

/* The picture upright above a Lavos room's floor starts at this row of its map. */
enum { STAGE_BACK_MAP_ROW = 64 };

/* A room's rows hold only the affine words, not Magus's nine. */
int stage_rows_short(const CtStageCamera *c);
/* The camera's place for a floor point in the room's own floor units, across and toward the
   camera from its middle, at one focal length for the floor and all that stands on it. */
void stage_project_floor(const CtStageCamera *c, int across, int nearer, int *screen_x,
                         int *screen_y);
/* Whether the camera is on its room's wide shot, where every rest place is exact. */
int stage_camera_at_rest(const CtStageCamera *c);
/* 161 rows: Magus's of STAGE_ROW_WORDS, their scroll words left for the caller, or the
   Devourer's of STAGE_ECLIPSE_ROW_WORDS. */
void stage_build_rows(const CtStageCamera *c, uint32_t *rows, unsigned wall_cnt,
                      unsigned floor_cnt);
/* Screen lines first..first+count-1, built for this camera with the shake (from_x,
   from_y), become the lines of its present shake: the same words stage_build_rows would
   write. `affine` is the first line's BG2PA|PB word; lines are `stride` words apart. */
void stage_shake_lines(const CtStageCamera *c, uint32_t *affine, unsigned stride, int first,
                       int count, int from_x, int from_y);
#endif
