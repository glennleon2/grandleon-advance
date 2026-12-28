#ifndef CTA_BATTLE_SCRIPT_H
#define CTA_BATTLE_SCRIPT_H
#include <stdint.h>
#include "battle_program.h"

/* The original battle animation interpreter (C1/4BBE-C1/75BB), native.
   Every attack, tech, combo and item of every PC and enemy is a cartridge
   script of up to sixteen tracks (C1/4562); this runs them from the ROM
   banks unchanged. Coordinates are the original 8-bit arena feet. Laws and
   addresses follow BelthasarProject 9dcdf626 src/battle/battle.c (MIT,
   third_party/belthasar/LICENSE), checked against the cartridge; the op
   lengths and frame costs are read from the C1:7A6B handlers at extraction. */
extern const uint8_t ct_battle_bank_cd[65536], ct_battle_bank_ce[65536];
extern const uint8_t ct_battle_bank_cf[65536];
extern const uint8_t ct_battle_bank_d1[65536];

/* The byte at D1:at; the bank wraps. */
static inline uint8_t d1(unsigned at)
{
    return ct_battle_bank_d1[at & 0xFFFF];
}

/* One bit per effect: either D1 program can enable its BG3 sheet. */
extern const uint8_t ct_battle_fx_bg3_sheets[32];
extern const uint8_t ct_battle_fx_fixed_bands[32];
/* Per op: bits 0-3 length, bit 4 the handler sets $A00F (no frame cost),
   bits 5-6 1 track end (C1/4CF0), 2 action end (C1/4CF7). */
extern const uint8_t ct_battle_script_ops[256];

enum { CT_SCRIPT_TRACKS = 16, CT_SCRIPT_UNITS = 11, CT_SCRIPT_OBJECTS = 8, CT_SCRIPT_SOUNDS = 4 };

/* What a script is for: the dispatch tables C1/432C, C1/45BB, C1/476F,
   C1/4497 and C1/4682 choose from. An added action's id is its record in
   ct_dream_animations: the DS-only attacks and techs have no SNES entry. */
enum {
    CT_SCRIPT_PC_ATTACK,
    CT_SCRIPT_PC_TECH,
    CT_SCRIPT_PC_ITEM,
    CT_SCRIPT_ENEMY_ATTACK,
    CT_SCRIPT_ENEMY_TECH,
    CT_SCRIPT_ADDED
};

/* Tick results. SHOW: op 50-55's second visit (C1/5B2D) puts up record set
   `show_set`'s numbers. END: op 01 ran (C1/4D00 INC $9876). FAULT: an op
   the census never met; the script stops rather than guessing. */
enum { CT_SCRIPT_SHOW = 1, CT_SCRIPT_END = 2, CT_SCRIPT_FAULT = 4, CT_SCRIPT_PALETTE_SWAP = 8 };

/* $7BFD: the arena's 16x16 cells of 16 px (bit 6 blocked, C0 walls), from battle.c. */
extern volatile uint8_t g_battle_grid[256];

typedef struct CtScriptTrack {
    uint32_t ip, ret;    /* $5DBD / $A569: flat ROM offsets (bank<<16|addr) */
    int16_t mv_n, fwd_n; /* slide steps $ABEB, forward count $A639 */
    uint16_t step_x, step_y, acc_x, acc_y;
    uint16_t hop_dec, hop_vel, hop_init;
    uint32_t hop_h;
    uint8_t live, pause, speed, rate, div, base_x, base_y, head;
    uint8_t hop_on, hop_mm, hop_down, hop_fall;
    uint8_t fwd_acc, fwd_done, fwd_op, fwd_x, fwd_y, fwd_on;
    uint8_t walk_slot; /* op 18's walker (1 + CtBattleScript.walk index), 0 none */
    uint8_t mv_on, mv_done, mv_ticked, park_len, walk_on, scr_x, scr_y;
    int8_t mv90;
} CtScriptTrack;

/* Set in a unit's priority once op D9 or DA named one: OBJ priority 0 is a choice too. */
enum { CT_SCRIPT_PRIORITY_SET = 1 };

typedef struct CtScriptUnit {
    uint16_t sprite;                   /* EventActor sprite: E4 window tables */
    uint8_t present, x, y, facing;     /* $1D0C / $1D23 / $96DB */
    int8_t ox, oy, cursor_x, cursor_y; /* draw offsets $A4A4/$A4AF; $9708/$9713 */
    uint8_t head, forward_head;        /* $A5AA, $A34A */
    /* Pose engine C1/423A: $A10E anim, $A124 mode, $A12F dwell, $A13A cursor,
       $A150 hold, $A145 latch; pose = the published assembly or -1. */
    uint8_t pm_anim, pm_mode, pm_dwell, pm_cur, pm_hold, pm_latch;
    int16_t pose;
    uint8_t front, hidden, shadow, priority, flash, blink_left, blink_on;
    uint8_t lit; /* $993C bit 3: its OBJ palette is one of 4-7, which colour math reaches */
    /* The CF/EFAF mover: $A337 moving, $A2EB/$A2FE rate, $A324 speed,
       $A86D mode, $A19D done. */
    uint8_t moving, divider, rate, speed, mode, done;
    uint8_t angle, angle_step, radius; /* orbit/ellipse $AA9A $AAD3 $AAE6 */
    uint16_t count;                    /* $AAAD */
    uint8_t m4_base_x, m4_base_y, goal_x, goal_y, m4_near, m4_fall, m4_once;
    uint16_t m4_sx, m4_sy, m4_ax, m4_ay, m4_dec, m4_reset; /* $A888 $A8AE $A8D4 $A8FA $A9B8 $AA3D */
    uint32_t m4_vel, m4_h;                                 /* $A920, $A96C */
    uint8_t shake_left, shake_radius, shake_period, shake_tick,
        shake_rest;                   /* $AB13 $AB1E $AB34 $AB29 $AB3F */
    uint8_t m7_head, m7_lock, m7_dir; /* $AC11 $AC24 $AC37 */
    uint8_t trail_on, trail_rec, trail_draw, trail_rec_left,
        trail_draw_left; /* $A192 $AB67 $AB7D $AB72 $AB88 */
    uint8_t trail_x[4], trail_y[4];
} CtScriptUnit;

typedef struct CtScriptObject {
    int16_t x, y, dx, dy; /* $A240 / $A250 and the record offsets $A260 / $A270 */
    uint16_t base;        /* $A220: the animation's records in bank CE */
    uint8_t facing, head, bearing, group, mode, dwell, cursor, latch3, latch4, visible, frame;
    uint8_t link, attr, attach, place; /* $A437, $AB5F (OAM attribute bits), $AB4F the combatant
                                          it is drawn with, $A3DF 0x80 in front / 0x40 behind */
    uint8_t moving, divider, rate, speed, mover, done;     /* $A342 $A2F6 $A309 $A32F $A878 $A1E0 */
    uint8_t centre_x, centre_y, angle, angle_step, radius; /* orbit $AA7F $AA92 $AAA5 $AADE $AAF1 */
    uint16_t count;                                        /* $AAC3 */
    uint8_t m0_left, base_x, base_y, goal_x, goal_y, m4_fall, m4_near,
        m4_hop;                                /* $ABF6 $A368 $A37B $A38E $A3A1 $A9F4 $AB0B $AA1A */
    uint16_t sx, sy, ax, ay, m4_dec, m4_reset; /* $A89E $A8C4 $A8EA $A910 $A9CE $AA53 */
    uint32_t m4_vel, m4_h;                     /* $A94C, $A998 */
    uint8_t m7_head, m7_lock, m7_dir;          /* $AC1C $AC2F $AC42 */
} CtScriptObject;

typedef struct CtScriptSound {
    uint8_t command, id, pan;
} CtScriptSound;

/* An op 18 walker (C1/4A71, C1/54C1): the route's inputs as they were when
   it began ($7CFD's copy), its cell $A53D, the way it came from $A548, and
   the step it takes ($A517) with the frame into it. */
enum { CT_SCRIPT_WALKERS = 4 };

typedef struct CtScriptWalk {
    uint8_t on, start, goal, cell, from, code, frame;
    uint8_t unit_cell[CT_SCRIPT_UNITS]; /* each unit's foot cell, FF absent */
} CtScriptWalk;

enum { CT_SCRIPT_OWNERS_VALID = 0x8000 };

typedef struct CtBattleScript {
    CtScriptTrack track[CT_SCRIPT_TRACKS];
    CtScriptWalk walk[CT_SCRIPT_WALKERS];
    CtScriptUnit unit[CT_SCRIPT_UNITS];
    CtScriptObject object[CT_SCRIPT_OBJECTS];
    CtScriptSound sound[CT_SCRIPT_SOUNDS];
    int8_t role[CT_SCRIPT_TRACKS];     /* $A014: actor, co-actors, primary, the rest */
    uint8_t list[CT_SCRIPT_UNITS + 1]; /* $A018.., closed by FF */
    uint8_t store[64];                 /* the $5D80 file: $5D9C/$5D9D counters, $5D9E/$5D9F point */
    uint8_t home_x[3], home_y[3];      /* $99AF / $99B2 */
    uint8_t point_x, point_y;          /* $A2B0 / $A2B2 */
    uint8_t mid_x, mid_y;              /* $AAF9 / $AAFA */
    uint16_t timer_c, timer_e;         /* $AAFC / $AAFE */
    uint8_t bound[6];                  /* $A4E8: points that follow resolve(b-1) */
    uint8_t show, show_set, popup;     /* $A3D1, $A3D3, $AC5A's 57 frames */
    uint8_t pose_rr, pose_block;       /* $A21F, $A012 */
    uint8_t weapon, sound_count, on, faulted, fault_op, events, cfff, hop90;
    uint8_t palette_word_lo, palette_word_hi, anim_word_lo, anim_word_hi; /* $9882 / $9885 */
    uint8_t sheets[2], frames_id, program_fx; /* $987A $987B $987E $987C */
    /* $A5E3 (CF/FBAE: 0x20 | $2989 & 0x10): every object's OAM attribute at the
       action's start (CC/E3FC into $AB5F and $AB57) and what op DA restores. */
    uint8_t object_attr;
    CtBattleProgram program; /* its effect programs and colour records */
    uint8_t cycle_on[4], cycle_period[4], cycle_left[4], cycle_first[4], cycle_last[4], cycle_at[4];
    /* Op 6B (CF/E602): the flashing units' twelve colours turn by one every glow_period
       frames; glow_turn is how far they are, 0-11,
       or CT_TINT_FLASH_RAMP on while a program fades the row. */
    uint8_t glow_on, glow_period, glow_left, glow_turn;
    uint8_t body_turn; /* the same steps for a body drawn on the arena, modulo its two rows */
    uint8_t anim_len[16]; /* $A2A0 */
    /* SNES OBJ palettes 0-1 as the effect's records leave them (op 60, the
       cycles; $2302..): what the effect objects draw with. */
    uint16_t fx_palette[32];
    uint8_t fx_palette_rev, fx_packet, fx_table; /* battle_fx packet index (0xFF none), D1 table */
    uint16_t anim_base[16];                      /* $A280 */
    uint16_t frames;                             /* frames since begin */
    /* C1/4310's staging before the first op (frame waits from C1/4850, and
       CD/0018's program load), and op 01's two frames before C1/41BA
       closes the action; both measured on the SNES (tools/checks/snes_tech_timing.py). */
    uint8_t lead, tail;
    uint8_t selector, kind;
    uint16_t owned_units; /* fixed roles and target list for this action */
} CtBattleScript;

/* Why a unit is not drawn: any of these bits in CtScriptUnit.hidden. */
enum {
    CT_SCRIPT_BLANKED = 0x01, /* ops 29 and 2A */
    CT_SCRIPT_FALLEN = 0x40,  /* $96F5 is 0 until op 2C */
    CT_SCRIPT_RESERVE = 0x80, /* $9FF7 bit 7: ops 5E and 5D */
};

/* One combatant as the action finds it. */
typedef struct CtScriptCombatant {
    uint16_t sprite;
    uint8_t present, x, y, facing;
    int8_t cursor_x, cursor_y;
} CtScriptCombatant;

typedef struct CtScriptAction {
    uint8_t kind, id, actor, critical, melee, weapon, char_id;
    uint8_t arena_effect_flags; /* CD:0EFD: bit 0 is special backdrop, bit 2 is arena BG3. */
    uint8_t alternate;          /* $A0B3 (C1/4093): the header's second track set */
    uint8_t battle_flags;       /* $2989, op D8's first operand: bit 4 raises the effect objects */
    uint8_t retain_miss_effect; /* The redesigned Magus stage retains its effect setup on a miss. */
    uint8_t co_actor[2];        /* seats or 0xFF ($AE97/$AE98) */
    uint8_t targets[CT_SCRIPT_UNITS]; /* primary first, closed by 0xFF */
    uint16_t arena_kind;
} CtScriptAction;

/* The script C1/432C.. would dispatch, or -1 (selector into *selector). */
long battle_script_header(const CtScriptAction *action, uint8_t *selector);
/* Loads every track (C1/4562) and the roles (CC/F156). Zero when the action
   has no script. */
int battle_script_begin(CtBattleScript *s, const CtScriptAction *action,
                        const CtScriptCombatant units[CT_SCRIPT_UNITS]);
/* One real frame: the movers (CF/EFAF), the pose engine (C1/423A), the
   effect objects (CC/F278, CC/F1E7), then every live track. Returns
   CT_SCRIPT_* bits; sounds queue in s->sound until the host drains them. */
unsigned battle_script_tick(CtBattleScript *s);
/* When set, the effect program draws from a copy of the script's six points passed
   through this map (the Magus fight's stage puts each where it draws its combatant);
   the script's own points are left as they are. Null everywhere else. */
typedef CtProgramPointMap CtScriptPointMap;
extern CtScriptPointMap *battle_script_point_map;
/* Queues a sound command (18/19, id, pan) for this frame's audio requests. */
/* Queue the sound the effect program asked for this frame. */
void battle_script_program_sound(CtBattleScript *s);
void battle_script_sound(CtBattleScript *s, unsigned command, unsigned id, unsigned pan);
/* Whether combatant c's pose or position is the script's while it runs. */
int battle_script_owns(const CtBattleScript *s, unsigned c);
#endif
