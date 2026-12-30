#ifndef CTA_LAVOS_STAGE_H
#define CTA_LAVOS_STAGE_H
#include <stdint.h>
#include "battle_stage.h"

/* The three rooms of the fight in 1999 A.D. on the boss stage: how tools/lavos_stage_assets.py
   draws their pictures and how src/battle/battle_stage.c places fighters on them. */
enum {
    LAVOS_SHELL_SCENE = 467,
    LAVOS_INNER_SCENE = 475,
    LAVOS_CORE_SCENE = 479,

    /* How the camera moves from a room's wide shot: closer, across, and turned (1/256 radian). */
    LAVOS_NEARER = 12,
    LAVOS_PAN = 6,
    LAVOS_TURN = 8,

    /* A picture's middle column, and its middle in the field. */
    LAVOS_PICTURE_MIDDLE = 128,

    /* The shell. The camera: distance and row of the floor's middle, vanishing row, and the
       first row of water. */
    LAVOS_SHELL_DISTANCE = 250,
    LAVOS_SHELL_CENTRE = 124,
    LAVOS_SHELL_HORIZON = 52,
    LAVOS_SHELL_WATER_ROW = 56,
    /* Its picture: 1/256 of the field's size, the pixels above its feet at which it is half
       as large, the field rows it spans, the screen row under its feet, and the rows of its
       shadow past them. */
    LAVOS_SHELL_SCALE = 205,
    LAVOS_SHELL_LEAN = 800,
    LAVOS_SHELL_ROWS = 80,
    LAVOS_SHELL_FIELD_TOP = 32,
    LAVOS_SHELL_FIELD_FOOT = 144,
    LAVOS_SHELL_FOOT_ROW = 97,
    LAVOS_SHELL_SHADOW_ROWS = 16,
    /* The water repeats every LAVOS_WATER_SIDE pixels, each 256 / LAVOS_WATER_TEXEL floor
       units. The sky is a map wide; its rows of cells. */
    LAVOS_WATER_SIDE = 128,
    LAVOS_WATER_TEXEL = 151,
    /* The texture's row at the floor's middle: the rings' centre is under the feet. */
    LAVOS_WATER_NEARER = 4,
    LAVOS_SKY_CELL_ROWS = 7,
    LAVOS_SKY_SLACK = 12,
    /* The sky's rows that stand still behind the shell: its upper spines and its top edge are
       painted there. Below them, beside the shell, the clouds drift. */
    LAVOS_SKY_STILL_ROWS = 40,

    /* The inner body. The body is not set back: its field row 16 is the screen's top. */
    LAVOS_INNER_DISTANCE = 187,
    LAVOS_INNER_CENTRE = 100,
    LAVOS_INNER_HORIZON = 24,
    LAVOS_INNER_FLOOR_ROW = 64,
    LAVOS_INNER_SCALE = 236,
    LAVOS_INNER_TOP_ROW = -16,
    LAVOS_INNER_FIELD_ROWS = 144,
    /* The rows of its picture, and how many of them are above the screen. */
    LAVOS_INNER_ROWS = 128,
    LAVOS_INNER_ROWS_ABOVE = 8,
    LAVOS_INNER_TEXEL = 190,

    /* The last room: the row and column of its vortex's middle in the room's map, and the
       screen row it is shown at. */
    LAVOS_CORE_DISTANCE = 220,
    LAVOS_CORE_CENTRE = 112,
    LAVOS_CORE_HORIZON = 40,
    LAVOS_VORTEX_FIELD_ROW = 112,
    LAVOS_VORTEX_ROW = 88
};

/* The room of the boss stage a scene of this fight is shown on, or -1. Scene 467 is also the
   Ocean Palace, whose fight keeps its flat room; `global` is the story's $7F0000 page. */
int lavos_stage_room(unsigned scene, const uint8_t *global);
/* The stage's own colours take their places in the room's palette pages, so the scene's fades
   and palette records work on them like on the room's. Called once the scene is entered. */
void lavos_stage_colours(uint8_t *system, unsigned scene, const uint8_t *global);

/* The storm's light at a step of its turn, 0 to LAVOS_SKY_TURN - 1: each step colours a third
   of the sky. A fade or an effect that has the live colours keeps them. */
enum { LAVOS_SKY_TURN = 42 };

void lavos_stage_sky(uint8_t *system, unsigned step);
/* Place a point of the field on the stage and return its size class (stage_project). */
unsigned lavos_stage_project(const CtStageCamera *c, int world_x, int world_y, int *screen_x,
                             int *screen_y);
/* The field row whose floor lies under this one: under the front layer, the row before it. */
int lavos_stage_floor_under(const CtStageCamera *c, int world_y);
/* The scroll of a room's front layer, or of the last room's era pictures, without a shake. */
int lavos_stage_front_x(const CtStageCamera *c);
int lavos_stage_front_y(const CtStageCamera *c);

#endif
