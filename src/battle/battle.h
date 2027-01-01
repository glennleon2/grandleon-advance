#ifndef CTA_BATTLE_H
#define CTA_BATTLE_H
#include "battle_math.h"
#include "event_vm.h"
#include "battle_ai.h"
#include "battle_escape.h"
#include "battle_anim.h"
#include "battle_script.h"
#include "lavos_stage.h"
#include "lavos_core.h"
#include "settings.h"

enum { BATTLE_UNITS = 11, BATTLE_NONE = 255 };

/* Screen rows above the HUD's party panels; the battle camera frames the
   formation in them. */
enum { BATTLE_FIELD_H = 134 };

/* The switches of Ozzie's fights (scenes 174 and 181): a target without a picture of its own,
   standing where the room's art has the switch. */
enum { CT_BATTLE_SWITCH_SPRITE = 497 };

/* The battle picks its status strip's side: op D8's first operand ($2989)
   bit 1, which CF/FB86 latches into $00EC for the HDMA band presets. Set
   is the bottom (Gato, $92), clear the top (the canyon Imps, $88); the
   one-line message window takes the other side. On Lavos's stages it is always the bottom,
   as the sky and the enemies are at the top. */
static inline int battle_hud_top(const EventVm *v)
{
    enum { AT_BOTTOM = 2 };

    return !(v->system[SAVED_BATTLE_FLAGS] & AT_BOTTOM) &&
           (!settings_bosses_3d(v->system) || lavos_stage_room(v->scene, v->global) < 0);
}

/* First screen row the formation is framed in: below a top strip. */
static inline int battle_field_top(const EventVm *v)
{
    return battle_hud_top(v) ? 160 - BATTLE_FIELD_H : 0;
}

/* Victory messages, measured on the original canyon fight: each stays
   47 + 32 x the Config battle message speed ($2991 bits 3-5; 175 frames at
   the default 5) unless A closes it, and the next opens 20 frames later. */
enum { BATTLE_RESULT_SHOW = 47, BATTLE_RESULT_STEP = 32, BATTLE_RESULT_GAP = 20 };

enum {
    BATTLE_RESULT_FX_OFF,
    BATTLE_RESULT_FX_FADE,
    BATTLE_RESULT_FX_SETTLE,
    BATTLE_RESULT_FX_HOLD,
    BATTLE_RESULT_FX_LOAD,
    BATTLE_RESULT_FX_PLAY,
    BATTLE_RESULT_FX_EXIT,
    BATTLE_RESULT_FX_DONE
};

enum { BATTLE_EVENT_RESULT_FADE = 64, BATTLE_EVENT_RESULT_SONG = 128 };

enum { BATTLE_FX_SCRIPTED_LOSS = 0x87, BATTLE_FX_BOSS_DEATH = 0x38 };

/* The Magus fight's scene (its stage, docs/battle-stage.md) and his fire barrier
   change's effect program, which that stage plays faster and sparser. */
enum { BATTLE_STAGE_SCENE = 172, BATTLE_FX_FIRE_BARRIER = 0x1C };

/* Whether Magus uses the redesigned stage and its battle presentation rules. */
static inline int battle_magus_stage(const EventVm *v)
{
    return v->scene == BATTLE_STAGE_SCENE && settings_bosses_3d(v->system);
}

/* Victory message kinds, in order; the first three follow
   CtBattleResultKind. A reward of zero gets no message. */
enum {
    BATTLE_RESULT_XP,
    BATTLE_RESULT_TP,
    BATTLE_RESULT_GOLD,
    BATTLE_RESULT_LEVEL,
    BATTLE_RESULT_LEARNED, /* one message for each tech */
    BATTLE_RESULT_ESCAPED
};

/* A fight's messages: four at most besides those for new techs. */
enum { BATTLE_LEARNED_TECHS = 12, BATTLE_RESULTS = 4 + BATTLE_LEARNED_TECHS };

enum {
    BATTLE_OFF,
    BATTLE_INTRO,
    BATTLE_RUNNING,
    BATTLE_VICTORY,
    BATTLE_DEFEAT,
    BATTLE_UNSUPPORTED
};

enum { BATTLE_COMMAND, BATTLE_TARGET, BATTLE_ITEMS, BATTLE_TECHS, BATTLE_COMBOS };

/* The action menu's commands (CtBattle.cursor): Attack and Tech on the top
   line, Item and Combo below them. The SNES relabels Tech "Comb" and appends
   its dual/triple records to the tech list (CC/FA6B, CC/FB4B); the DS and
   this port give them their own command. */
enum { BATTLE_ATTACK, BATTLE_TECH, BATTLE_ITEM, BATTLE_COMBO };

enum {
    BATTLE_ACTION_ATTACK = 1,
    BATTLE_ACTION_FORM_CHANGE = 7, /* AI command 07: hit_set holds the new form's seat. */
    BATTLE_ACTION_REVIVAL = 8,     /* AI commands 10 and 16: hit_set holds the revived seats. */
};

/* Tech, Item and Combo lists fill the status panels' 240x26 block: two
   lines, so two entries per line. The widest Chrono Trigger DS names in the
   HUD font (Antipode Bomb III, 74 pixels; Athenian Water, 62) plus a cursor
   and a two-digit MP cost or count leave room for two columns, not three. */
enum { BATTLE_LIST_COLUMNS = 2, BATTLE_LIST_ROWS = 2 };

/* Participants of a tech: seats (BATTLE_NONE when that character is not in
   the party) and the MP each pays, after their accessory's discount. */
typedef struct CtBattleTechMembers {
    uint8_t count, seat[3], cost[3];
} CtBattleTechMembers;

typedef struct CtBattleUnit {
    CtBattleStats stats;
    CtBattleAtb atb;
    CtBattleAi ai;
    EventActor saved;
    CtBattlePose pose;
    CtBattleEnemyMove movement;
    uint16_t weapon_colors[3], popup_value;
    int16_t popup_x, popup_y;
    uint8_t flash, flash_id, hurt, popup, popup_kind; /* flash_id: op 69's D1:4D90 row + 1 */
    uint8_t actor, id, present, queued, command, target, counter;
    uint8_t hidden, forwarding; /* Source AF15 bit7 / AE6D transformation seat. */
    uint8_t disarmed;           /* $A09B: a member without a weapon stands by and takes no part. */
    uint8_t planned, planned_op, planned_arg, planned_target, planned_message;
    uint8_t planned_co_target[2]; /* Original enemy-tech operands3/4. */
    uint8_t planned_stats[10];    /* Actor stat pairs of source11/12/14/15. */
    uint8_t tech_target;          /* Source B16E, retained by stat-tech12/15. */
    uint8_t loot_taken;           /* AE5A bits0/1: charm/drop taken; bit7: AF0D identity removed. */
    uint8_t queued_members, last_attacker;
    uint8_t visit_enemy; /* visit_enemy_find's row for an enemy with a name of its era, or 0. */
    uint8_t wall_wait;   /* Frames a wall has held its walk with the gauge full, or 0. */
} CtBattleUnit;

typedef struct CtBattle {
    CtBattleUnit units[BATTLE_UNITS];
    uint16_t enemy_ids[8]; /* $AF02: each live enemy seat's identity, or 255. */
    CtBattleRng rng;
    CtBattleEscape escape;
    CtBattleHit hit;
    CtBattleEffect effect;
    CtBattleHit pending_hits[BATTLE_UNITS];
    CtBattleAnim animation;
    /* The original animation script of an action no verified native
       choreography covers (choreographed == 2): every other attack, tech,
       combo and item of every PC and enemy. */
    CtBattleScript script;
    uint32_t animation_strikes, animation_completions;
    uint32_t frames, revision, attacks, enemy_attacks;
    uint32_t reward_gold;
    uint16_t reward_xp, reward_tp, present;
    uint16_t timer, action_frame, damage, previous_keys;
    uint16_t hit_set;
    uint16_t dying;
    int16_t action_x, action_y;
    int16_t arena_x, arena_y; /* Original battle viewport origin, before GBA crop. */
    uint8_t phase, paused, selected, menu, cursor, target, actor, victim;
    uint8_t action, action_kind, action_item, action_stage, logic_phase, idle_lost;
    uint8_t action_counter, message;
    uint8_t effect_recovery;   /* CD:0453 restores arena tiles and palettes before idle. */
    uint8_t enemy_co_actor[2]; /* Seats resolved at the enemy turn, before its box. */
    uint8_t action_members, member_facing[3];
    /* An enemy tech's message box (CT battle message id, 0 none) and the
       frames it stays; the named action waits `hold` frames first. */
    uint8_t box, hold, held_actor, held_victim, held_kind, held_arg, held_counter;
    uint16_t box_timer;
    /* A system message (CD/01B3, Charm's result): its id, the item it
       names and the frames left before the turn resumes. */
    uint8_t system_message, system_item;
    uint16_t system_timer, system_timer_total;
    uint8_t choreographed, action_landed, death_actor, death_age, animation_events;
    uint8_t last_actor, last_target, last_missed, last_critical;
    uint8_t unsupported_op, rewards_applied, learned, escaped, demo;
    uint8_t protection_off; /* $B1FC bit 0: Protect and Magic Wall no longer count. */
    CtLavosCore core;
    uint8_t result_index, result_count, result_visible, result_fx_stage;
    uint8_t result_kinds[BATTLE_RESULTS];
    uint8_t learned_techs[BATTLE_LEARNED_TECHS], learned_count;
    /* The ready member's action menu (drawn in its panel) is open; the
       column Item returns to with Up. */
    uint8_t menu_open, command_column;
    /* C1:2D9F's PC service: nominal group visits alternate 13/7 frames;
       the source's re-aim latch and deferred first seat survive actions. */
    uint8_t pc_idle_clock, pc_idle_aim, pc_idle_defer, action_facing;
    uint8_t choice_items[54], choice_count, choice_cursor;
    /* The list's first visible line; for combos the duals come first,
       combo_split of them, then the triple, each on its own tab. */
    uint8_t choice_top, combo_split, combo_tab;
    /* Targeting: every unit the action would reach (lit, as the SNES
       hands), and whether the group has no cursor (all of a side). A combo
       under the list cursor marks its partners' seats. */
    uint8_t target_all, combo_partners;
    uint8_t aim_slot; /* The cursor's place in the list of seats it walks ($9614). */
    uint16_t target_set;
    /* What the selected member's menu could choose last frame (Tech, Combo,
       both tabs, each list entry, each member ready); a change redraws. */
    uint16_t usable;
    /* Something the Item command can list (bit 15 of usable); refreshed only
       when the stock changes. */
    uint8_t has_items;
    CtBattleMoveBlocked movement_blocked;
    void *movement_context;
    /* C1/8010's random turn order ($B163, $AEC7 entries), the turn channel's
       position in it ($B185), the idle pass count ($27) and the unit the
       channel last offered a turn (C1/847E). */
    uint8_t turn_order[11], turn_count, turn_ptr, turn_pass, turn_unit;
    /* C1/8097's random permutation of the present enemy slots ($B23A). */
    uint8_t enemy_order[8];
    uint8_t idle_frames;       /* running frames, up to the movement modes' arming */
    uint8_t slot2_target_drop; /* $B170 falls by one once as the fight opens */
    /* C1/2F97's status effect of each unit ($A441), CF/E7D7's colour phase
       of each PC ($A499) and the sprite colours 1, 12, 3 and 4 that the
       colour cycle and effect 3 (C1/3102) replace. */
    uint8_t status_effect[BATTLE_UNITS], status_phase[3];
    uint16_t status_colours[3][4];
    /* C1/3216's status icon of each unit: its CC:F6D4 frame code ($A4D0, 0
       for none), CF/EE2C's frame ($A4DB) and frames to the next ($A4BA).
       CF/EDB8 draws icons only while no action is open ($A013). */
    uint8_t icon_code[BATTLE_UNITS], icon_frame[BATTLE_UNITS], icon_wait[BATTLE_UNITS];
    uint8_t icons_shown;
    uint8_t status_is_regen; /* the running status action restores MP, not poison */
    uint8_t revives;         /* seats whose GreenDream has yet to raise them (C1:B316) */
    /* $AE85: enemy seats (bit 0 = seat 3) defeated in this fight. C1/B7B3
       sets a seat's flag when it dies, the revive at C1/9ED5 clears it, and
       FD:AAB0 folds the flags into global $7F01EE as the battle exits. */
    uint8_t defeated;
    /* $B316: each PC's HP as the fight opened (C1:FD29). A lost fight
       restores it before the writeback (C1:8423). */
    uint16_t start_hp[3];
    uint16_t status_poison, status_regen;      /* seats with a status action waiting */
    uint8_t status_cursor[2], status_ready[2]; /* C1/82A2 poison / MP-regen channels */
    uint16_t status_amount[BATTLE_UNITS];
    /* CC:EB8D: the enemy unit that anchors a linked formation ($A002 + 3),
       0 when none ($AA63 clear), and each enemy seat's foot offset from
       it ($AA64/$AA6C). */
    uint8_t formation_anchor;
    int8_t formation_dx[8], formation_dy[8];
} CtBattle;

void battle_begin(CtBattle *battle, EventVm *vm);
int battle_scripted_loss_effect(const EventVm *vm);
/* Whether the last battle is won and its closing effect has begun. */
int battle_core_falls(const CtBattle *b);
/* Field service: the original 256x224 arena selects eligible objects and
   keeps their source formation seats; the LCD crop never selects enemies. */
void battle_begin_at(CtBattle *battle, EventVm *vm, int camera_x, int camera_y);
/* The arena grid's terrain: `blocked` is asked about one field tile at a
   time (x, y its top-left pixel) and answers the bit CC/E4A2 copies into
   $7BFD bit 6 from $2B23, the tile's prop2 bit 7. */
void battle_set_movement_collision(CtBattle *battle, CtBattleMoveBlocked blocked, void *context);
/* Returns true only after a real outcome's last result message closes. */
int battle_tick(CtBattle *battle, EventVm *vm, uint16_t keys);
/* Opens targeting for the selected member's command and list choice, if it reaches anyone. */
void battle_aim_open(CtBattle *battle, const EventVm *vm);
void battle_finish(CtBattle *battle, EventVm *vm);
/* The tech that the victory message on screen, a BATTLE_RESULT_LEARNED one, names. */
unsigned battle_result_tech(const CtBattle *battle);
/* The victory messages for the current rewards (or escape), from the first. */
void battle_results_plan(CtBattle *battle);
const char *battle_unit_name(const CtBattle *battle, const EventVm *vm, unsigned unit);
/* True for a nameless enemy that is part of the formation anchor's body. */
int battle_unit_is_body_part(const CtBattle *battle, unsigned unit);
/* True for an enemy whose HP the party's Sight Scope shows beside its name. */
int battle_unit_shows_hp(const CtBattle *battle, unsigned unit);
/* Original messages or source-bound DS announcements for the held action. */
const char *battle_message_text(const CtBattle *battle, const EventVm *vm);
/* The words an enemy speaks in the message window, without its name, and the enemy's
   sprite; 0 while the window shows anything else. */
const char *battle_spoken_words(const CtBattle *battle, unsigned *sprite);
/* Whether a system message (CD/01B3) is in its window this frame. */
int battle_system_message_shown(const CtBattle *battle);
/* What a tech of `cost` MP takes from the wearer of `accessory`. */
unsigned battle_tech_charge(unsigned cost, unsigned accessory);
void battle_tech_members(const CtBattle *battle, const EventVm *vm, unsigned tech,
                         CtBattleTechMembers *out);
/* C1/0EE1's grey pass for the selected member: 1 when it may choose the
   tech (everyone can pay, partners are ready). */
int battle_tech_usable(const CtBattle *battle, const EventVm *vm, unsigned tech);
/* The selected member's dual and triple records (C1/CA1A, C1/CCCB). */
unsigned battle_combo_count(const CtBattle *battle, const EventVm *vm);
/* Whether a command has anything the selected member could choose now:
   Tech or Combo dims while nothing can be paid for or partnered. */
int battle_command_usable(const CtBattle *battle, const EventVm *vm, unsigned command);
/* Whether the party has learned any dual or triple tech ($283E-$285B,
   set by C1/F258); the menu shows no Combo before that. */
int battle_combos_learned(const EventVm *vm);
/* Members in the battle party, downed ones included. */
unsigned battle_party_size(const CtBattle *battle);
/* Flash owner of a combatant, including unnamed visual parts sharing its palette and anchor. */
/* Whether the falling enemy plays the long boss death (program 38) now. */
int battle_boss_dying(const CtBattle *battle);
const CtBattleUnit *battle_flash_owner(const CtBattle *battle, unsigned seat);
/* The D1:4D90 row plus one that a body drawn on the arena flashes with, or 0. `first` is
   its first background colour ($99D3). */
unsigned battle_body_flash(const CtBattle *battle, unsigned *first);
/* Combo appears once a combo is learned and the party has two members;
   its Triple tab only with three. */
int battle_combo_shown(const CtBattle *battle, const EventVm *vm);
/* A combo tab (0 Double, 1 Triple) exists and has something choosable. */
int battle_combo_tab_usable(const CtBattle *battle, const EventVm *vm, unsigned tab);
extern volatile uint8_t g_battle_choice[8]; /* developer builds: see battle.c */
#ifdef CTA_DEVELOPER_MENU
extern volatile uint32_t g_battle_debug[32];
extern volatile uint32_t g_battle_anim_debug[16];
#endif
/* The party's weapon colours on their field palettes: field poses draw swords too. */
void battle_field_weapons(EventVm *v);
#endif
