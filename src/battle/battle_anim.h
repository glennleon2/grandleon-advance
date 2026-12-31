#ifndef CTA_BATTLE_ANIM_H
#define CTA_BATTLE_ANIM_H
#include "event_vm.h"

enum { CT_POSE_OFF, CT_POSE_ONCE, CT_POSE_LOOP, CT_POSE_HOLD };

enum { CT_ANIM_PC_ATTACK, CT_ANIM_ENEMY_ATTACK, CT_ANIM_ENEMY_TECH, CT_ANIM_ITEM, CT_ANIM_PC_TECH };

/* TARGET_BLINK: the victims' op 6C white blink turns on (four frames). */
enum {
    CT_ANIM_STRIKE = 1,
    CT_ANIM_COMPLETE = 2,
    CT_ANIM_BEAT = 4,
    CT_ANIM_TARGET_FLINCH = 8,
    CT_ANIM_TARGET_IDLE = 16,
    CT_ANIM_TARGET_BLINK = 32
};

enum {
    CT_BATTLE_STAND = 0,
    CT_BATTLE_FALLEN_POSE = 8,
    CT_BATTLE_IDLE = 0x0C,
    CT_BATTLE_RUN = 0x18,
    CT_BATTLE_HURT = 0x14,
    CT_BATTLE_FALLEN = 0x20,
    CT_BATTLE_VICTORY_POSE = 0x28,
    CT_BATTLE_FLINCH = 0x24,
    CT_BATTLE_RECOVER = 0x38,
    CT_BATTLE_LOW_HP = 0x48,
    CT_BATTLE_SLASH1 = 0xC4,
    CT_BATTLE_SLASH2 = 0xC8
};

typedef struct CtBattlePose {
    uint16_t window;
    uint8_t cursor, dwell, mode, gap;
} CtBattlePose;

/* Action pose commands use RAW E4 ptrB dwells (C1:42EE). Enemy idle,
   serviced outside an action, uses the CC:FBCE remap instead. */
int battle_anim_entry(uint16_t sprite, uint16_t window, uint8_t entry, uint8_t facing,
                      uint8_t *dwell, int idle);
void battle_anim_pose_begin(CtBattlePose *p, EventActor *a, uint16_t window, uint8_t mode);
/* A completed once/hold leaves the last published assembly frame visible. */
int battle_anim_pose_tick(CtBattlePose *p, EventActor *a);
int battle_anim_idle_tick(CtBattlePose *p, EventActor *a);
/* C1:0222's quantized atan followed by C0:F700's cardinal table. */
uint8_t battle_anim_facing(int dx, int dy);
uint8_t battle_anim_bearing(int sx, int sy, int tx, int ty);
int battle_anim_trig(unsigned angle, unsigned scale);

typedef struct CtBattleAnim {
    CtBattlePose pose;
    int16_t home_x, home_y, goal_x, goal_y, base_x, base_y;
    int16_t step_x, step_y;
    uint16_t accum_x, accum_y, frame, arrival, return_end;
    uint16_t hop_velocity, hop_initial, hop_decrement;
    uint32_t hop_height;
    uint16_t limit;
    uint8_t stage, kind, argument, critical, steps, speed;
    uint8_t hop_falling, hop_mode, active, marker, home_facing, strike_facing;
    int8_t draw_y;
    uint8_t crossbow;
    /* Cyclone's spin leg, and the slide's hop: 0 up, 1 down (9B), 2 none (11). */
    uint8_t leg, hop_down;
} CtBattleAnim;

/* Returns zero for choreography not yet ported. Callers retain their existing
   unsupported/fallback policy. Supported: Crono/Marle physical (including crit),
   Blue Imp physical variants/tech7, Gato song tech10hex and Crono's
   Cyclone (CT_ANIM_PC_TECH, tech1).
   No RNG is consumed here. */
int battle_anim_begin(CtBattleAnim *s, EventActor *actor, const EventActor *victim, uint8_t kind,
                      uint8_t argument, uint8_t critical);
/* One REAL render frame, not an ATB logic tick. Marker bits are edge events:
   STRIKE once, BEAT once for crit's second slash, COMPLETE once. */
unsigned battle_anim_tick(CtBattleAnim *s, EventActor *actor);
/* Source projectile/impact cell index0..4, or-1 when hidden. Coordinates are
   the16x16 OBJ's top-left world pixels; no direction flip is required. */
int battle_anim_crossbow_effect(const CtBattleAnim *s, int *x, int *y);
/* GBA OBJ attr1 flip bits for the original four-facing projectile group. */
unsigned battle_anim_crossbow_flip(const CtBattleAnim *s, unsigned frame);
/* Original Gato song's five independent note objects. Returns atlas cell
   0..2 or -1 when hidden; coordinates are the16x16 OBJ top-left in world
   pixels. Effects are computed from source motion data without extra RAM. */
/* Whether Gato's song is the running tech: only then can one of its notes be shown. */
int battle_anim_gato_song_playing(const CtBattleAnim *s);
int battle_anim_gato_song_effect(const CtBattleAnim *s, unsigned note, int *x, int *y);
/* Cyclone's whirl object (track 8): frame 0..3 or -1 when hidden; x/y the
   32x32 frame's top-left in world pixels, from the caster's live foot. */
int battle_anim_cyclone_effect(const CtBattleAnim *s, const EventActor *caster, int *x, int *y);

enum {
    CT_ENEMY_MOVED = 1,
    CT_ENEMY_ARRIVED = 2,
    CT_ENEMY_BLOCKED = 4,
    CT_ENEMY_MOVE_UNSUPPORTED = 8
};

typedef struct CtBattleEnemyMove {
    int16_t base_x, base_y, reference_x, reference_y, target_x, target_y;
    uint8_t mode, phase, period, step, divider, cadence, reload;
    uint8_t active, arrived, deflected, angle, clock;
    uint8_t saved_mode, orbit_angle, orbit_direction, formation;
    uint8_t deferred;          /* $974A still FF: the cadence runs, the handler bails (C1/374D) */
    uint8_t ellipse_direction; /* $A61D; target-orbit direction is $A5F4. */
} CtBattleEnemyMove;

typedef int (*CtBattleMoveBlocked)(void *context, const EventActor *actor, int projected_x,
                                   int projected_y);

/* Terrain callback bits: ordinary solids always block; source modes 03/0C/0F waive walls. */
enum { CT_BATTLE_MOVE_SOLID = 1, CT_BATTLE_MOVE_WALL = 2 };

/* Init once at battle boot, arm at AI entry changes; neither arm nor action
   close resets the source mover's phase or its free-running handler cadence. */
int battle_anim_enemy_init(CtBattleEnemyMove *s, const EventActor *actor, uint8_t slot);
int battle_anim_enemy_arm(CtBattleEnemyMove *s, uint8_t mode);
/* Ends the walk where the enemy stands: it has reached `target`. Returns CT_ENEMY_ARRIVED. */
unsigned battle_anim_enemy_arrive(CtBattleEnemyMove *s, const EventActor *target);
/* CF:F978 runs the active segment even when Wait stops the handler. */
unsigned battle_anim_enemy_step(CtBattleEnemyMove *s, EventActor *actor);
/* Call once per unpaused idle frame, outside the action span. Callback checks
   the projected eight-pixel segment against arena grid and other bodies. */
unsigned battle_anim_enemy_tick(CtBattleEnemyMove *s, EventActor *actor, const EventActor *target,
                                CtBattleMoveBlocked blocked, void *context);
#endif
