/* Native, bounded combat host. Arithmetic/data are original-ROM driven;
   the desktop reference's emulated WRAM, SDL, and software PPU are absent. */
#include "battle.h"
#include "shop.h"
#include "byte_access.h"
#include "held_scroll.h"
#include "extras_viewer_assets.h"
#include "battle_data.h"
#include "battle_stats.h"
#include "battle_items.h"
#include "battle_animation_assets.h"
#include "game.h"
#include "name_letters.h"
#include "dream_routes.h"
#include "dream_battle.h"
#include "arena.h"
#include "sanctum.h"
#include "platform.h"
#include "battle_lab.h"
#include "confiscation.h"
#include "source_divergence.h"
#include "visit_rooms.h"
#include <string.h>

enum {
    SOURCE_BATTLE_PASS_COUNTER = 0x27,
    ENEMY_ROSTER_REMOVED = 0x80,
    ENEMY_CHARM_TAKEN = 1,
    ENEMY_DROP_TAKEN = 2
};

#ifdef CTA_DEVELOPER_MENU
/* Battle state for the tools in tools/checks; the game reads none of it. */
volatile uint32_t g_battle_debug[32];
volatile uint32_t g_battle_anim_debug[16];
/* The running animation script: on | kind<<8 | selector<<16 | fault op<<24, its frame count. */
volatile uint32_t g_battle_script_debug[4];
/* One frame of battle state for tools/checks/battle_trace.py, field for field with
   the SNES addresses it lists. */
volatile uint32_t g_battle_trace[8 + BATTLE_UNITS + 16];
volatile uint32_t
    g_battle_feet[BATTLE_UNITS]; /* each unit's arena foot ($1D0C/$1D23 on the SNES), for tools */
volatile uint32_t g_battle_script_ip[CT_SCRIPT_TRACKS + CT_SCRIPT_UNITS +
                                     CT_PROGRAM_SLOTS]; /* each track's $5DBD, each unit's
                                                           $1D0C/$1D23, each program's $CA35, for
                                                           tools/checks/port_tech_timing.py */
#endif
volatile uint16_t g_battle_enemy_override; /* tools/checks/battle_trace.py --enemy: id+1 for every
                                              enemy in the next fight */
volatile uint8_t
    g_battle_status_poke; /* tools/checks/battle_trace.py --status: seat+1 to poison now */
volatile uint8_t g_battle_grid[256]; /* $7BFD: bit6 mover solid, bit7 battle wall. */

/* The retained pass seed also identifies the first native idle pass. */
static uint8_t battle_pass_seed(const EventVm *events)
{
    return battle_magus_stage(events) ? 0 : events->system[SOURCE_BATTLE_PASS_COUNTER];
}

static int standing(const CtBattleUnit *u)
{
    return u->present && !u->hidden && u->stats.hp && !(u->stats.status & 0x80);
}

/* Standing and taking part: $AEFF lists no member the Blackbird disarmed. */
static int live(const CtBattleUnit *u)
{
    return standing(u) && !u->disarmed;
}

/* Whether no command given now could still be carried out: every enemy has fallen, or one of
   Ozzie's switches has been hit and its answer, which ends the fight, is still to come. */
static int fight_settled(const CtBattle *b)
{
    for (unsigned i = BATTLE_PARTY_SEATS; i < BATTLE_UNITS; i++) {
        const CtBattleUnit *u = b->units + i;

        if (u->saved.sprite == CT_BATTLE_SWITCH_SPRITE && u->present &&
            (!u->stats.hp || (u->stats.hp < u->stats.max_hp && (u->counter || b->action)))) {
            return 1;
        }
        if (live(u)) {
            return 0;
        }
    }
    return 1;
}

/* A member Life can reach. */
static int fallen(const CtBattleUnit *u)
{
    return u->present && !u->disarmed && !standing(u);
}

/* C1:B40C: bit 80 of +21 or +26, which the Berserker Ring holds set. */
static int berserk(const CtBattleStats *s)
{
    return ((s->buff21 | s->buff26) & 0x80) != 0;
}

/* Bits of the ailment byte, +1E of the battle block. */
enum { CONFUSED = 0x04, ASLEEP_OR_STOPPED = 0x82 };

/* An enemy the DS version adds keeps its identity in its field sprite: its
   byte-sized id is UNLISTED_ENEMY, so 296 never aliases original enemy 40. */
enum { UNLISTED_ENEMY = 255, ENEMY_SPRITE = 256 };

static const CtDreamEnemy *added_enemy(const CtBattleUnit *u)
{
    return dream_enemy(u->saved.sprite);
}

static int dream_devourer(const CtBattleUnit *u)
{
    return u->saved.sprite == ENEMY_SPRITE + CT_DREAM_DEVOURER;
}

static uint16_t enemy_identity(const CtBattleUnit *u)
{
    return added_enemy(u) ? (uint16_t)(u->saved.sprite - ENEMY_SPRITE) : u->id;
}

/* The enemy's row of 1999 A.D., or 0. */
static const CtVisitEnemy *visit_enemy(const CtBattleUnit *u)
{
    return u->visit_enemy ? ct_visit_enemies + u->visit_enemy - 1 : 0;
}

static const uint8_t *enemy_rewards(const CtBattleUnit *u)
{
    const CtDreamEnemy *added = added_enemy(u);

    if (visit_enemy(u)) {
        return visit_enemy(u)->rewards;
    }
    return added ? added->rewards : ct_battle_rewards[u->id];
}

/* The item an enemy leaves: its CC:5E00 row's, or a restored one. */
static unsigned enemy_drop(const CtBattleUnit *u)
{
    enum { DROP = 4 };

    for (unsigned i = 0; i < event_restored_drop_count && !added_enemy(u); ++i) {
        if (event_restored_drops[i][0] == u->id) {
            return event_restored_drops[i][1];
        }
    }
    return enemy_rewards(u)[DROP];
}

static const char *enemy_name(const CtBattleUnit *u)
{
    const CtDreamEnemy *added = added_enemy(u);

    if (visit_enemy(u) && visit_enemy(u)->name) {
        return visit_enemy(u)->name;
    }
    return added ? added->name : ct_battle_enemy_names[u->id];
}

/* The CC:88CA record of an enemy's ordinary or second attack. */
static unsigned enemy_attack_selector(const CtBattleUnit *u, unsigned second)
{
    enum { SECOND_ATTACK_SELECTOR = 22 };

    const CtDreamEnemy *added = added_enemy(u);

    if (!second) {
        return 0;
    }
    return added ? added->stats[SECOND_ATTACK_SELECTOR]
                 : ct_battle_enemy_stats[u->id][SECOND_ATTACK_SELECTOR];
}

/* The target group of an enemy's tech (CC:86C9). */
static unsigned enemy_tech_group(const CtBattleUnit *u, unsigned tech)
{
    const CtDreamAttack *added = added_enemy(u) ? dream_battle_attack(tech) : 0;

    return added ? added->target[0] : ct_battle_bank_cc[0x86C9 + tech * 2];
}

/* A fresh stat block, as at the battle's start. */
static void enemy_stats_reset(CtBattleUnit *u)
{
    const CtDreamEnemy *added = added_enemy(u);

    if (added) {
        dream_battle_stats(added, &u->stats);
    } else if (visit_enemy(u)) {
        battle_stats_enemy_row(visit_enemy(u)->stats, &u->stats);
        u->stats.identity = u->id;
    } else {
        battle_stats_enemy(u->id, &u->stats);
    }
}

static void enemy_ai_reset(CtBattleUnit *u)
{
    const CtDreamEnemy *added = added_enemy(u);

    if (added) {
        dream_battle_ai_init(added, &u->ai);
    } else {
        ct_battle_ai_init(&u->ai, u->id);
    }
}

static unsigned redirect(const CtBattle *b, unsigned seat)
{
    /* C1/C8F7: one forwarding hop only, and FF propagates. */
    return seat < 11 && b->units[seat].hidden ? b->units[seat].forwarding : seat;
}

/* $1D0C/$1D23 hold a combatant's whole-pixel feet: the 12.4 word's integer
   part. The field foot (fixed_y+1)/16 reads one pixel lower for a word whose
   fraction is 15, as a script-placed field object's is (y*16-1). */
#include "battle_foot.inc"

/* C1/C1DD's replacement for a tech target with nobody in its seat. A tech on
   a whole side lists its living seats again without a draw; a single-target
   one draws among the three PC seats (C1/C82D). A target of FF and the other
   groups pass through to the general redraw at C1/8DB1. */
static unsigned enemy_tech_replacement(CtBattle *b, unsigned group, unsigned target)
{
    enum {
        ALL_ALLIES = 1,
        ONE_OPPONENT = 7,
        ALL_OPPONENTS = 8,
        AREA_ON_OPPONENT = 0x0B,
        PC_SEATS = 3
    };

    unsigned seat;

    if (target < BATTLE_UNITS && live(b->units + target)) {
        return target;
    }
    if (group == ALL_ALLIES || group == ALL_OPPONENTS) {
        for (seat = group == ALL_ALLIES ? PC_SEATS : 0; seat < BATTLE_UNITS; ++seat) {
            if (live(b->units + seat)) {
                return seat;
            }
        }
        return target;
    }
    if (target >= BATTLE_UNITS || (group != ONE_OPPONENT && group != AREA_ON_OPPONENT)) {
        return target;
    }
    if (!live(b->units) && !live(b->units + 1) && !live(b->units + 2)) {
        return BATTLE_NONE;
    }
    do {
        target = battle_math_random(&b->rng, PC_SEATS, 0);
    } while (!live(b->units + target));
    return target;
}

/* A battle placement's word has integer part y: its foot reads y both as
   $1D23 (fixed_y>>4) and as a field foot ((fixed_y+1)/16). */
static void position(EventActor *a, int x, int y)
{
    a->x = (int16_t)x;
    a->y = (int16_t)y;
    a->fixed_x = x * 16;
    a->fixed_y = y * 16;
}

static unsigned distance(const EventActor *a, const EventActor *t)
{
    int x = a->x - t->x, y = a->y - t->y;
    return (unsigned)(x * x + y * y);
}

/* Linked formations. An enemy whose E4 record byte 4 has bit 3 set anchors
   the formation (CC:EB8D: Zombor's legs, the Dragon Tank's wheel, Son of the
   Sun). Battle setup keeps every enemy's foot offset from the anchor
   (CC:EC31), and each frame CF:E75C calls CF:F9D3, which places every
   present enemy back at the anchor's foot plus its offset. A boss built from
   several enemies therefore moves as one body when its anchor walks. */
enum { E4_FORMATION_ANCHOR = 0x08 };

/* $1D0C/$1D23 for unit i: the running script's copy while it owns the
   feet, otherwise the actor's. */
static void unit_foot(const CtBattle *b, const EventVm *v, unsigned i, int *x, int *y)
{
    const CtScriptUnit *s = b->script.unit + i;
    const EventActor *a = v->actors + b->units[i].actor;

    if (b->script.on && s->present) {
        *x = s->x;
        *y = s->y;
        return;
    }
    *x = (a->x - b->arena_x) & 255;
    *y = (script_foot_y(a) - b->arena_y) & 255;
}

static int formation_unit(const CtBattle *b, const EventVm *v, unsigned i)
{
    const CtBattleUnit *u = b->units + i;

    return u->present && u->actor < v->actor_count && u->actor < EVENT_MAX_ACTORS;
}

const CtBattleUnit *battle_flash_owner(const CtBattle *battle_state, unsigned seat)
{
    const CtBattleUnit *part = battle_state->units + seat;

    if (seat < 3 || part->flash || !part->present || part->saved.palette == 0xFF ||
        enemy_name(part)[0]) {
        return part;
    }
    /* Mother Brain's unnamed lower assembly shares the named actor's palette
       and original anchor. Independent targets keep their own flash even
       when the source art uses the same colours. */
    for (unsigned index = 3; index < BATTLE_UNITS; ++index) {
        const CtBattleUnit *owner = battle_state->units + index;
        if (owner->present && owner->flash && enemy_name(owner)[0] &&
            owner->saved.palette == part->saved.palette &&
            owner->saved.fixed_x == part->saved.fixed_x &&
            owner->saved.fixed_y == part->saved.fixed_y) {
            return owner;
        }
    }
    return part;
}

/* CC:EB70-EB95 and CC:EC31-EC61. The last flagged seat is the anchor. */
static void formation_link(CtBattle *b, const EventVm *v)
{
    unsigned i;
    int anchor_x, anchor_y, x, y;

    b->formation_anchor = 0;
    for (i = 3; i < BATTLE_UNITS; i++) {
        const EventActor *a = v->actors + b->units[i].actor;

        const uint8_t *record = battle_enemy_record(a->sprite);

        if (!formation_unit(b, v, i) || !record) {
            continue;
        }
        if (record[4] & E4_FORMATION_ANCHOR) {
            b->formation_anchor = (uint8_t)i;
        }
    }
    if (!b->formation_anchor) {
        return;
    }
    unit_foot(b, v, b->formation_anchor, &anchor_x, &anchor_y);
    for (i = 3; i < BATTLE_UNITS; i++) {
        if (!formation_unit(b, v, i)) {
            continue;
        }
        unit_foot(b, v, i, &x, &y);
        b->formation_dx[i - 3] = (int8_t)(x - anchor_x);
        b->formation_dy[i - 3] = (int8_t)(y - anchor_y);
    }
}

/* Moves unit i's feet by (dx, dy): the script's copy, if it owns them, and
   the actor, keeping its draw offset and its 12.4 fraction. */
static void formation_shift(CtBattle *b, EventVm *v, unsigned i, int dx, int dy)
{
    CtScriptUnit *s = b->script.unit + i;
    EventActor *a = v->actors + b->units[i].actor;

    if (b->script.on && s->present) {
        s->x = (uint8_t)(s->x + dx);
        s->y = (uint8_t)(s->y + dy);
    }
    a->x = (int16_t)(a->x + dx);
    a->y = (int16_t)(a->y + dy);
    a->fixed_x += dx * 16;
    a->fixed_y += dy * 16;
}

/* CF:F9D3, in byte arithmetic as the source keeps the feet. */
static void formation_follow(CtBattle *b, EventVm *v)
{
    unsigned i;
    int anchor_x, anchor_y, x, y, dx, dy;

    if (!b->formation_anchor) {
        return;
    }
    unit_foot(b, v, b->formation_anchor, &anchor_x, &anchor_y);
    for (i = 3; i < BATTLE_UNITS; i++) {
        if (i == b->formation_anchor || !formation_unit(b, v, i)) {
            continue;
        }
        unit_foot(b, v, i, &x, &y);
        dx = (int8_t)(anchor_x + b->formation_dx[i - 3] - x);
        dy = (int8_t)(anchor_y + b->formation_dy[i - 3] - y);
        if (dx || dy) {
            formation_shift(b, v, i, dx, dy);
        }
    }
}

#include "battle_status.inc"

/* This fight departs from the ROM (docs/battle-stage.md): Magus turns to face whom he attacks. */
static int turns_to_victim(const CtBattleUnit *u)
{
    return u->id == 0xF9;
}

static void pose(CtBattle *b, EventVm *v, unsigned i, unsigned action)
{
    CtBattleUnit *u = b->units + i;
    EventActor *a = v->actors + u->actor;
    if (i < 3 && action == 3) {
        pc_idle_begin(u, a);
        return;
    }
    battle_anim_pose_begin(&u->pose, a, (uint16_t)(action * 4),
                           action == 8    ? CT_POSE_HOLD
                           : action == 10 ? CT_POSE_ONCE
                                          : CT_POSE_LOOP);
    if (i >= 3 && action == 3) {
        battle_anim_idle_tick(&u->pose, a);
    } else {
        battle_anim_pose_tick(&u->pose, a);
    }
}

/* An enemy whose name record is blank (E4 torso B4 under Zombor's legs B3)
   is a part of the linked body led by the formation anchor (CC:EB70), and
   carries the anchor's name. */
int battle_unit_is_body_part(const CtBattle *b, unsigned i)
{
    unsigned anchor = b->formation_anchor;

    if (i < 3 || i >= BATTLE_UNITS || !anchor || i == anchor) {
        return 0;
    }
    return !enemy_name(b->units + i)[0] && enemy_name(b->units + anchor)[0];
}

/* CC:F033: a Sight Scope on any member, or the Relic, sets $9F34 for the battle. */
static int party_sees_hp(const CtBattle *b)
{
    enum { ACCESSORY = 3, SIGHT_SCOPE = 0xA4, RELIC = 0xB8 };

    for (unsigned seat = 0; seat < BATTLE_PARTY_SEATS; ++seat) {
        unsigned worn = b->units[seat].stats.equipment[ACCESSORY];

        if (b->units[seat].present && (worn == SIGHT_SCOPE || worn == RELIC)) {
            return 1;
        }
    }
    return 0;
}

/* C1:19F7 writes the HP of a single enemy under the cursor. FD:B105 leaves out those with
   bit 1 of the flag byte, the bosses among them. Gato and the Soul lack that bit, but
   E1:DE80 gives them no name window, so their HP never shows either. */
int battle_unit_shows_hp(const CtBattle *b, unsigned i)
{
    enum { HIDES_HP = 2, SOUL = 0x68 };

    const CtBattleUnit *u = b->units + i;

    if (i < BATTLE_PARTY_SEATS || i >= BATTLE_UNITS || !party_sees_hp(b)) {
        return 0;
    }
    if (!added_enemy(u) && (u->id == CT_BATTLE_ENEMY_GATO || u->id == SOUL)) {
        return 0;
    }
    return !(u->stats.enemy_flags & HIDES_HP);
}

static const char *display_enemy(const CtBattleUnit *u, const EventVm *v)
{
    if (settings_get(v->system, CT_SETTING_SCRIPT) && !added_enemy(u) && !visit_enemy(u) &&
        ct_snes_enemy_names[u->id]) {
        return ct_snes_enemy_names[u->id];
    }
    return enemy_name(u);
}

/* What an unnamed enemy that belongs to no linked body is called: its DS name, else that of
   the first named enemy beside it, whose part it is (the shell's borrowed limbs). */
static const char *part_name(const CtBattle *b, const EventVm *v, unsigned seat)
{
    for (unsigned part = 0; part < CT_BATTLE_PART_NAMES; ++part) {
        if (ct_battle_part_names[part].enemy == b->units[seat].id) {
            return ct_battle_part_names[part].name;
        }
    }
    for (unsigned other = 3; other < BATTLE_UNITS; ++other) {
        if (b->units[other].present && enemy_name(b->units + other)[0]) {
            return display_enemy(b->units + other, v);
        }
    }
    return "???";
}

/* A unit's name, whether or not it is still in the battle. */
static const char *unit_name(const CtBattle *b, const EventVm *v, unsigned i)
{
    if (i < 3) {
        return v->names[b->units[i].id];
    }
    if (battle_unit_is_body_part(b, i)) {
        i = b->formation_anchor;
    }
    const char *name = display_enemy(b->units + i, v);
    if (!name[0]) {
        return part_name(b, v, i);
    }
    unsigned slot = (unsigned)(unsigned char)name[0] - NAME_LETTER_FIRST;
    /* The enemy Magus bears the character's name: one name letter. */
    return slot < NAME_LETTER_COUNT ? name_letters_name(v->names, slot) : name;
}

const char *battle_unit_name(const CtBattle *b, const EventVm *v, unsigned i)
{
    return i < BATTLE_UNITS && b->units[i].present ? unit_name(b, v, i) : "";
}

/* CD/01B3's window: SYSTEM_OPEN frames after the call until it opens, then
   SYSTEM_SETTLE frames and the dwell; SYSTEM_SETTLE more after it closes. */
enum { SYSTEM_OPEN = 7, SYSTEM_SETTLE = 16 };

int battle_system_message_shown(const CtBattle *b)
{
    return b->system_message && b->system_timer > SYSTEM_SETTLE &&
           b->system_timer <= b->system_timer_total - SYSTEM_OPEN;
}

static void system_message_text(char *out, const CtBattle *b, const EventVm *v)
{
    const char *s = ct_battle_system_messages[b->system_message];
    unsigned n = 0;
    for (; *s && n < 47; ++s) {
        const char *name =
            *s == CT_BATTLE_TEXT_ITEM ? shop_item_name(v->system, b->system_item) : 0;
        if (!name) {
            out[n++] = *s;
            continue;
        }
        while (*name && n < 47) {
            out[n++] = *name++;
        }
    }
    out[n] = 0;
}

static unsigned message_dwell(const EventVm *v)
{
    return ct_battle_bank_cd[0x019D + ((v->system[SAVED_SCREEN_OPTIONS] >> 3) & 7)];
}

/* CD/01B3: a system message plays D1:EE99[id] (FF none) at once, opens its
   window, holds it for the dwell and lets the battle go on after the
   window closes; the turn waits throughout. */
static void system_message(CtBattle *b, const EventVm *v, unsigned id, unsigned item)
{
    unsigned sfx = ct_battle_bank_d1[0xEE99 + id];
    if (sfx != 0xFF) {
        battle_script_sound(&b->script, 0x18, sfx, 0x80);
    }
    b->system_message = (uint8_t)id;
    b->system_item = (uint8_t)item;
    b->system_timer_total =
        (uint16_t)(SYSTEM_OPEN + SYSTEM_SETTLE + message_dwell(v) + SYSTEM_SETTLE);
    b->system_timer = b->system_timer_total;
}

/* An enemy's own words are stored in quotes (tools/battle_text.py). A note may follow
   them: "Words" / Note. */
static int spoken_line(const char *text)
{
    unsigned end = 1;

    if (text[0] != '"') {
        return 0;
    }
    while (text[end] && text[end] != '"') {
        ++end;
    }
    if (end == 1 || !text[end]) {
        return 0;
    }
    return !text[end + 1] || (text[end + 1] == ' ' && text[end + 2] == '/');
}

/* Put the speaker's name before a spoken line: Name: "Words". */
static const char *with_speaker(const char *name, const char *text,
                                char line[NAME_LETTER_LINE_BYTES])
{
    unsigned n = 0;

    if (!name[0] || !spoken_line(text)) {
        return text;
    }
    while (*name && n < NAME_LETTER_LINE_BYTES - 3) {
        line[n++] = *name++;
    }
    line[n++] = ':';
    line[n++] = ' ';
    while (*text && n < NAME_LETTER_LINE_BYTES - 1) {
        line[n++] = *text++;
    }
    line[n] = 0;
    return line;
}

const char *battle_spoken_words(const CtBattle *b, unsigned *sprite)
{
    if (!b->box || battle_system_message_shown(b) || b->held_actor < 3 ||
        b->held_actor >= BATTLE_UNITS) {
        return 0;
    }
    const CtBattleUnit *u = b->units + b->held_actor;
    const char *text = added_enemy(u)                       ? dream_battle_message(b->box)
                       : b->box < CT_BATTLE_MESSAGE_COUNT ? ct_battle_messages[b->box]
                                                            : "";
    *sprite = u->saved.sprite;
    return spoken_line(text) ? text : 0;
}

const char *battle_message_text(const CtBattle *b, const EventVm *v)
{
    static char system_line[NAME_LETTER_LINE_BYTES];
    if (battle_system_message_shown(b)) {
        system_message_text(system_line, b, v);
        return system_line;
    }
    if (!b->box) {
        return "";
    }
    const char *speaker = b->held_actor < BATTLE_UNITS ? unit_name(b, v, b->held_actor) : "";
    if (b->held_actor < BATTLE_UNITS && added_enemy(b->units + b->held_actor)) {
        return with_speaker(speaker, dream_battle_message(b->box), system_line);
    }
    if (b->box >= CT_BATTLE_MESSAGE_COUNT) {
        return "";
    }
    /* CC:CBC9 messages mentioning the sword and its two spirits. */
    if (settings_get(v->system, CT_SETTING_SCRIPT)) {
        switch (b->box) {
        case 46:
            return name_letters_text(v->names, "Masamune decreases \031's magic defense.", system_line);
        case 76:
            return "Apart, Masa & Mune are powerless.";
        case 165:
            return "Masamune absorbs energy...";
        case 175:
            return "The Masamune drops Lavos's magic defense!";
        }
    }
    if (spoken_line(ct_battle_messages[b->box])) {
        return with_speaker(speaker, ct_battle_messages[b->box], system_line);
    }
    return name_letters_text(v->names, ct_battle_messages[b->box], system_line);
}
#ifdef CTA_BOSS_PROBE
volatile uint8_t g_battle_ids[8]; /* tools/checks/boss_solver.py: enemy id + 1 per seat */
volatile uint32_t
    g_battle_empty[3 + 16]; /* fights that found no enemy, arena x, y, then per enemy object */
#endif
#ifdef CTA_DEVELOPER_MENU
/* Each unit's arena foot for tools (g_battle_feet). */
static __attribute__((optimize("O2"))) void export_feet(const CtBattle *b, const EventVm *v)
{
    unsigned i;

    for (i = 0; i < BATTLE_UNITS; i++) {
        const EventActor *e = b->units[i].present && b->units[i].actor < v->actor_count
                                  ? v->actors + b->units[i].actor
                                  : 0;

        g_battle_feet[i] = e ? (uint32_t)(uint16_t)(e->x - b->arena_x) |
                                   (uint32_t)(uint16_t)(script_foot_y(e) - b->arena_y) << 16
                             : 0;
    }
}

static __attribute__((optimize("O2"))) void snapshot(const CtBattle *b, const EventVm *v)
{
    unsigned i;
    if (!platform_exports_due()) {
        return;
    }
#ifdef CTA_BOSS_PROBE
    for (i = 0; i < 8; i++) {
        g_battle_ids[i] = b->units[3 + i].present ? (uint8_t)(b->units[3 + i].id + 1) : 0;
    }
#endif
    g_battle_debug[0] = 0x4c544142;
    g_battle_debug[1] = b->phase;
    g_battle_debug[2] = b->frames;
    g_battle_debug[3] = b->attacks;
    g_battle_debug[4] = b->enemy_attacks;
    g_battle_debug[5] = b->selected;
    g_battle_debug[6] = b->menu;
    g_battle_debug[7] = b->target;
    g_battle_debug[8] = b->action;
    g_battle_debug[9] = b->damage;
    g_battle_debug[10] = b->present;
    g_battle_debug[11] = b->reward_xp;
    g_battle_debug[12] = b->reward_gold;
    g_battle_debug[13] = b->reward_tp;
    g_battle_debug[14] = b->unsupported_op;
    g_battle_debug[15] = b->rng.index;
    export_feet(b, v);
    for (i = 0; i < 11; i++) {
        g_battle_debug[16 + i] = b->units[i].stats.hp |
                                 ((uint32_t)b->units[i].atb.remaining << 16) |
                                 ((uint32_t)b->units[i].atb.phase << 24);
    }
    g_battle_debug[27] = b->paused;
    g_battle_debug[28] = b->revision;
    g_battle_debug[29] = sizeof(*b);
    g_battle_debug[30] = b->last_actor | ((uint32_t)b->last_target << 8) |
                         ((uint32_t)b->last_missed << 16) | ((uint32_t)b->last_critical << 24);
    g_battle_debug[31] = b->cursor | ((uint32_t)b->choice_count << 8) |
                         ((uint32_t)b->message << 16) | ((uint32_t)b->escaped << 24);
    g_battle_anim_debug[0] = 0x4d494e41;
    g_battle_anim_debug[1] = b->animation.kind;
    g_battle_anim_debug[2] = b->animation.stage;
    g_battle_anim_debug[3] = b->animation.frame;
    g_battle_anim_debug[4] = b->actor;
    g_battle_anim_debug[5] = b->victim;
    g_battle_anim_debug[6] = b->actor < 11 ? v->actors[b->units[b->actor].actor].animation : 0;
    g_battle_anim_debug[7] = b->actor < 11 ? v->actors[b->units[b->actor].actor].facing : 0;
    g_battle_anim_debug[8] = b->animation.pose.window;
    g_battle_anim_debug[9] = b->animation_strikes;
    g_battle_anim_debug[10] = b->animation_completions;
    g_battle_anim_debug[11] = b->dying;
    g_battle_anim_debug[12] = b->death_actor;
    g_battle_anim_debug[13] = b->death_age;
    g_battle_anim_debug[14] = 0;
    for (i = 0; i < 11; i++) {
        if (b->units[i].hurt) {
            g_battle_anim_debug[14] |= 1u << i;
        }
    }
    g_battle_anim_debug[15] = b->animation_events;
    g_battle_script_debug[0] = b->script.on | ((uint32_t)b->script.kind << 8) |
                               ((uint32_t)b->script.selector << 16) |
                               ((uint32_t)b->script.fault_op << 24);
    g_battle_script_debug[1] = b->script.frames | ((uint32_t)b->script.show << 16);
    g_battle_script_debug[2] = b->script.program.cgwsel | (uint32_t)b->script.program.cgadsub << 8 |
                               (uint32_t)b->script.program.ts << 16 |
                               (uint32_t)b->script.program.windows << 24;
    g_battle_script_debug[3] = b->script.program.fix[0] | (uint32_t)b->script.program.fix[1] << 8 |
                               (uint32_t)b->script.program.fix[2] << 16 |
                               (uint32_t)b->script.program.wobjsel << 24;
    g_battle_trace[0] = 0x43525442;
    g_battle_trace[6] = b->rng.index;
    g_battle_trace[7] = b->action_kind | (uint32_t)b->action_item
                                             << 8; /* the running action's command and id */
    g_battle_trace[1] = b->action | (uint32_t)b->actor << 8 | (uint32_t)b->script.show << 16 |
                        (uint32_t)b->turn_ptr << 24;
    g_battle_trace[2] = b->turn_pass | (uint32_t)b->idle_lost << 8 | (uint32_t)b->turn_unit << 16 |
                        (uint32_t)b->choreographed << 24;
    for (i = 0; i < 3; i++) {
        g_battle_trace[3 + i] =
            b->turn_order[i * 4] | (uint32_t)(i == 2 ? 255 : b->turn_order[i * 4 + 3]) << 24 |
            (uint32_t)b->turn_order[i * 4 + 1] << 8 | (uint32_t)b->turn_order[i * 4 + 2] << 16;
    }
    for (i = 0; i < BATTLE_UNITS; i++) {
        g_battle_trace[8 + i] = b->units[i].atb.remaining | (uint32_t)b->units[i].atb.phase << 8 |
                                (uint32_t)b->units[i].movement.arrived << 16 |
                                (uint32_t)b->units[i].planned_op << 24;
    }
    for (i = 0; i < 8; i++) {
        const CtBattleEnemyMove *m = &b->units[i + 3].movement;
        g_battle_trace[8 + BATTLE_UNITS + i * 2] = m->mode | (uint32_t)m->active << 8 |
                                                   (uint32_t)m->cadence << 16 |
                                                   (uint32_t)m->phase << 24;
        g_battle_trace[9 + BATTLE_UNITS + i * 2] =
            m->divider | (uint32_t)m->angle << 8 | (uint32_t)m->deflected << 16;
    }
    for (i = 0; i < CT_SCRIPT_TRACKS; i++) {
        g_battle_script_ip[i] = b->script.track[i].live ? b->script.track[i].ip : 0;
    }
    for (i = 0; i < CT_SCRIPT_UNITS; i++) {
        g_battle_script_ip[CT_SCRIPT_TRACKS + i] =
            b->script.unit[i].x | (uint32_t)b->script.unit[i].y << 8;
    }
    for (i = 0; i < CT_PROGRAM_SLOTS; i++) {
        g_battle_script_ip[CT_SCRIPT_TRACKS + CT_SCRIPT_UNITS + i] =
            b->script.program.slot[i].on ? b->script.program.slot[i].p : 0;
    }
}
#else
/* Only a build with the developer menu shows the tools its battle state. */
static inline void snapshot(const CtBattle *b, const EventVm *v)
{
    (void)b;
    (void)v;
}
#endif

static unsigned target(const CtBattle *b, const EventVm *v, unsigned from, unsigned lo, unsigned hi,
                       unsigned mode)
{
    unsigned i, best = BATTLE_NONE, dist = 0xffffffffu;
    for (i = lo; i < hi; i++) {
        if (live(b->units + i)) {
            unsigned d = distance(v->actors + b->units[from].actor, v->actors + b->units[i].actor);
            if (best == BATTLE_NONE || d <= dist) {
                best = i;
                dist = d;
            }
        }
    }
    (void)mode;
    return best;
}

static int pc_aim(const CtBattle *b, EventVm *v, unsigned i)
{
    EventActor *a = v->actors + b->units[i].actor;
    unsigned t = target(b, v, i, 3, 11, 6);
    uint8_t facing;
    if (t == BATTLE_NONE || !standing(b->units + i) || (b->units[i].stats.ailments & 2)) {
        return 0;
    }
    facing = battle_anim_facing(v->actors[b->units[t].actor].x - a->x,
                                (int)((v->actors[b->units[t].actor].fixed_y + 1) / 16) -
                                    (int)((a->fixed_y + 1) / 16));
    if (facing == a->facing) {
        return 0;
    }
    a->facing = facing;
    return 1;
}

static void pc_idle_tick(CtBattle *b, EventVm *v)
{
    unsigned k, first = 0, uploads = 0;
    /* C1:106E dispatches the group only between its two waits; CF:E477
       rotates four groups. Native uploads have no SNES DMA queue, so keep
       the nominal PC group's alternating 13/7-frame cadence. Actions and
       the corpse pass never enter this service. */
    if (++b->pc_idle_clock == 20) {
        b->pc_idle_clock = 0;
    } else if (b->pc_idle_clock != 7) {
        return;
    }
    for (k = 0; k < 3; k++) {
        if (b->pc_idle_defer & (1u << k)) {
            first = k;
            b->pc_idle_defer &= (uint8_t)~(1u << k);
            break;
        }
    }
    for (k = 0; k < 3; k++) {
        unsigned i = (first + k) % 3, win;
        CtBattleUnit *u = b->units + i;
        EventActor *a;
        int changed, aimed = 0, frame;
        uint8_t dwell;
        if (!standing(u) || u->hurt) {
            continue;
        }
        /* C1:2E11 defers a later PC while exactly one upload is queued,
           before touching that seat's timer. */
        if (uploads == 1) {
            b->pc_idle_defer |= (uint8_t)(1u << i);
            continue;
        }
        if (u->pose.dwell && --u->pose.dwell) {
            continue;
        }
        status_scan(b, v, i);
        a = v->actors + u->actor;
        win = pc_idle_window(u);
        changed = win != u->pose.window;
        if (changed || win == CT_BATTLE_LOW_HP) {
            u->pose.cursor = 255;
        }
        u->pose.window = (uint16_t)win;
        u->pose.mode = CT_POSE_LOOP;
        /* C1:2F22 arms one seat; only its next visit performs the scan. */
        if ((b->pc_idle_aim & 127) == i) {
            b->pc_idle_aim = (uint8_t)i;
            aimed = pc_aim(b, v, i);
        } else if (!(b->pc_idle_aim & 128)) {
            b->pc_idle_aim = (uint8_t)(i | 128);
        }
        ++u->pose.cursor;
        frame =
            battle_anim_entry(a->sprite, (uint16_t)win, u->pose.cursor, a->facing & 3, &dwell, 0);
        if (frame < 0 || !dwell) {
            u->pose.cursor = 0;
            frame = battle_anim_entry(a->sprite, (uint16_t)win, 0, a->facing & 3, &dwell, 0);
        }
        u->pose.dwell = (uint8_t)(dwell / 5 ? dwell / 5 : 1);
        /* C1:2EF2-2F10 advances every cursor, but a waiting member holds
           its published idle pose. The highlighted member alone bobs. */
        if (frame >= 0 && (changed || win != CT_BATTLE_IDLE || aimed || b->selected == i)) {
            if (a->animation != (uint8_t)frame) {
                ++uploads;
            }
            a->animation = (uint8_t)frame;
            a->animation_mode = 3;
            a->animation_tick = 0;
        }
    }
}

static void usable_forget(void);

static void fault(CtBattle *b, unsigned op)
{
    b->phase = BATTLE_UNSUPPORTED;
    b->unsupported_op = (uint8_t)op;
    ++b->revision;
}

/* CC:E71D: a seat's OBJ row carries its equipped weapon's colours from the load on.
   Each weapon is loaded once, so a script's later fade or upload keeps the row. */
void battle_field_weapons(EventVm *v)
{
    enum { SEATS = 3, RECORDS = 0x2600, RECORD_SIZE = 80, RECORD_WEAPON = 0x29, SEAT_IDS = 0x2980 };

    for (unsigned seat = 0; seat < SEATS; seat++) {
        unsigned id = v->system[SEAT_IDS + seat];
        unsigned actor = v->party_actors[seat];
        if (id >= CT_BATTLE_PC_COUNT || actor >= v->actor_count) {
            continue;
        }
        unsigned row = v->actors[actor].palette;
        unsigned weapon =
            sanctum_weapon_look(v->system[RECORDS + id * RECORD_SIZE + RECORD_WEAPON]);
        if (row >= v->palette_count || weapon >= CT_BATTLE_WEAPON_PALETTE_COUNT ||
            v->palettes[row].weapon == weapon) {
            continue;
        }
        event_palette_weapon(v, row, weapon, ct_battle_weapon_palettes[weapon]);
    }
}

/* Whether the Item command has anything to list. Taken only where the stock
   can change in battle: the start, an item used and an item charmed. */
static void items_refresh(CtBattle *b, const EventVm *v)
{
    unsigned i;
    if (items_withheld(v)) {
        b->has_items = 0; /* C1:12ED */
        return;
    }
    for (i = 0; i < 54; i++) {
        if ((ct_battle_item_battle[i][0] & 0x80) && event_item_count(v, 0xbc + i)) {
            b->has_items = 1;
            return;
        }
    }
    b->has_items = 0;
}

/* The attract demo's battles (C1:8555, C1:8588) are D8 battles whose first
   byte (7E:2989) has bit $20. The first time a member is ready, C1/B725
   copies the record FD:B957 picks by 7E:29AC into the action queue in place
   of the command menu: seven bytes per member, bit 6 of byte 0 on the entry
   that acts, byte 5 its target ($F0 + n: the n-th enemy present; $FF: all of
   them) and byte 6 its tech. The enemies never act (C1:80F4), and once the
   action ends the battle closes with no results (C1:83AE), the party back at
   the HP it opened with (C1:83BB). */
enum { DEMO_OFF, DEMO_WAITING, DEMO_ACTING };

enum {
    DEMO_BATTLE_BIT = 0x20,
    DEMO_ENTRY_BYTES = 7,
    DEMO_ENTRY_QUEUED = 0x40,
    DEMO_ENTRY_TARGET = 5,
    DEMO_ENTRY_TECH = 6,
    DEMO_TARGET_ENEMY = 0xF0,
    DEMO_FIRST_COMBO = 0x39,
    /* USA ROM, oracle: 69 frames from the record's action ending to the
       battle's teardown in the Flea battle. */
    DEMO_CLOSE_FRAMES = 69
};

/* FD:B2DE, from C1:FA8F at battle setup: the demo's party. Every sheet goes
   back to CC:0000's New Game sheets and 7E:2400-25FF is cleared; then eight
   80-byte entries from 7E:2600 get bytes $0B and $0E = $23, $0C = $80, and
   HP, max HP, MP and max MP from FD:B99C[7E:29AC]. The eighth entry lies past
   the seven sheets, at 7E:2830. */
static void demo_party(EventVm *v)
{
    enum {
        SHEETS = 0x2600,
        SHEET_BYTES = 80,
        SHEET_ENTRIES = CT_BATTLE_DEMO_PARTY_ENTRIES,
        NEW_GAME_SHEETS = 0x230,
        CLEARED = 0x2400,
        CLEARED_BYTES = 0x200,
        STATS_AT = 3,
        STATS_BYTES = 8
    };

    unsigned record = v->system[SAVED_DEMO_BATTLE], i;
    if (record >= CT_BATTLE_DEMO_RECORDS) {
        record = 0;
    }
    memcpy(v->system + SHEETS, ct_battle_bank_cc, NEW_GAME_SHEETS);
    memset(v->system + CLEARED, 0, CLEARED_BYTES);
    for (i = 0; i < SHEET_ENTRIES; ++i) {
        uint8_t *sheet = v->system + SHEETS + i * SHEET_BYTES;
        sheet[0x0B] = sheet[0x0E] = 0x23;
        sheet[0x0C] = 0x80;
        memcpy(sheet + STATS_AT,
               ct_battle_demo_party + record * CT_BATTLE_DEMO_PARTY_STRIDE + i * STATS_BYTES,
               STATS_BYTES);
    }
}

/* C1:80F4: the demo's members have one step left to wait, so all of them are ready
   together. A gauge just loaded shows empty, as the originals do until then. */
static void demo_gauges(CtBattle *b)
{
    unsigned i;
    for (i = 0; i < BATTLE_PARTY_SEATS; ++i) {
        b->units[i].atb.remaining = b->units[i].atb.bar = 1;
    }
}

/* C1:2F99: an armed member waits in the battle stance, a disarmed one just stands. */
static uint8_t ready_pose(const CtBattleUnit *u)
{
    enum { BATTLE_STANCE = 3 };

    return u->disarmed ? CT_BATTLE_STAND : BATTLE_STANCE;
}

static void begin(CtBattle *b, EventVm *v, int region, int camera_x, int camera_y)
{
    enum { SOURCE_ELIGIBLE_OBJECTS = 12 };

    unsigned i, n = 3, order[8], count = 0;
    CtBattleAtb timers[11];
    memset(b, 0, sizeof(*b));
    b->phase = BATTLE_INTRO;
    usable_forget();
    items_refresh(b, v);
    b->selected = b->actor = b->victim = BATTLE_NONE;
    b->last_actor = b->last_target = BATTLE_NONE;
    b->timer = 82;
    b->demo = (v->system[SAVED_BATTLE_FLAGS] & DEMO_BATTLE_BIT) ? DEMO_WAITING : DEMO_OFF;
    if (b->demo) {
        demo_party(v);
    }
    if (!battle_magus_stage(v) && (v->system[SAVED_BATTLE_RESULT_FLAGS] & 1)) {
        lavos_core_begin(&b->core, v->system);
    }
    b->death_actor = BATTLE_NONE;
    b->status_ready[0] = b->status_ready[1] = BATTLE_NONE;
    b->arena_x = (int16_t)camera_x;
    b->arena_y = (int16_t)camera_y;
    platform_work_bank(PLATFORM_WORK_BATTLE);
    ct_battle_escape_init(&b->escape);
    b->rng.table = ct_battle_rng;
    b->rng.index = b->rng.crit_index = v->system[SAVED_DEMO_BATTLE + 1];
    for (i = 0; i < 11; i++) {
        b->status_effect[i] = STATUS_EFFECT_NONE;
        b->units[i].actor = b->units[i].tech_target = BATTLE_NONE;
        b->units[i].forwarding = (uint8_t)i;
        b->units[i].atb.reload = 105;
    }
    if (region) {
        /* C0:0617 scans objects downward, accepts relative tiles X1..14,
           Y1..13, and C0:0557 retains the original 0D00 formation seat.
           Taking every defined enemy also killed later encounters' objects
           and stranded scripts waiting for them after the canyon fight. */
        unsigned list = 0;
        for (i = 0; i < 8; i++) {
            order[i] = BATTLE_NONE;
        }
        for (i = v->actor_count; i-- > 1 && list < SOURCE_ELIGIBLE_OBJECTS;) {
            EventActor *a = v->actors + i;
            unsigned kind = v->system[0x1100 + i * 2], d = v->system[0x0d00 + i * 2];
            unsigned rx = (uint8_t)((a->fixed_x >> 8) - (camera_x >> 4));
            unsigned ry = (uint8_t)((a->fixed_y >> 8) - (camera_y >> 4));
            int seat;
            if ((kind != 5 && kind != 6) || !a->defined || a->dead || !a->positioned ||
                (!a->visible && !(v->system[0x1a81 + i * 2] & 128)) || rx < 1 || rx > 14 ||
                ry < 1 || ry > 13) {
                continue;
            }
            v->system[0x19d + list++] = (uint8_t)(i * 2);
            if (d >= 0xc0) {
                continue;
            }
            seat = (int)(d >> 4) - 4 + ((d >> 3) & 1);
            if (seat >= 0 && seat < 8) {
                order[seat] = i;
            }
        }
        v->system[0x19d + list] = 0x80;
        for (i = 0; i < 8; i++) {
            v->system[0x1a3 + i] = (uint8_t)(order[i] < BATTLE_NONE ? order[i] * 2 : 0xff);
        }
        count = 8;
    } else {
        for (i = 0; i < v->actor_count && count < 8; i++) {
            const EventActor *a = v->actors + i;
            unsigned kind = v->system[0x1100 + i * 2];
            if (kind >= 5 && kind <= 6 && a->defined && a->visible && !a->dead &&
                a->sprite >= 256) {
                order[count++] = i;
            }
        }
    }
    for (i = 0; i < count; i++) {
        unsigned object = order[i];
        EventActor *a;
        CtBattleUnit *u;
        if (object == BATTLE_NONE) {
            continue;
        }
        a = v->actors + object;
        n = 3 + i;
        if (g_battle_enemy_override) {
            a->sprite = (uint16_t)(256 + g_battle_enemy_override - 1);
        }
        if (a->sprite < 256) {
            continue;
        }
        /* Atel592:0901 loads the single combatant. The other 83 records
           are Magus and cutscene effects used again after the battle. */
        if (v->scene == CT_DREAM_BATTLE_SCENE && v->program == dream_event_program(v->scene) &&
            a->sprite != 256 + CT_DREAM_DEVOURER) {
            continue;
        }
        /* A field sprite without a battle record never becomes another enemy. */
        if (!battle_enemy_record(a->sprite)) {
            fault(b, 0x83);
            snapshot(b, v);
            return;
        }
        u = b->units + n;
        u->present = 1;
        u->actor = (uint8_t)object;
        u->saved = *a;
        u->id = (uint8_t)(added_enemy(u) ? UNLISTED_ENEMY : a->sprite - ENEMY_SPRITE);
        u->visit_enemy = (uint8_t)visit_enemy_find(v, enemy_identity(u));
        extras_register_enemy(v->system + 0x2F00,
                              visit_enemy(u) ? visit_enemy(u)->record : enemy_identity(u));
        u->hidden = (uint8_t)(!a->visible && (v->system[0x1a81 + object * 2] & 128));
        enemy_stats_reset(u);
        enemy_ai_reset(u);
        if (source_divergence_charm_spent(v, object)) {
            u->loot_taken |= ENEMY_CHARM_TAKEN;
        }
        b->present |= 1u << n;
        battle_anim_enemy_init(&u->movement, a, (uint8_t)(n - 3));
        pose(b, v, n, 3);
    }
    if (region && !(b->present & 0x7f8)) {
        /* C0:027E/18CE takes the field return path without staging the PCs. */
        v->system[0x117] &= (uint8_t)~1;
        v->system[0x118] |= 1;
        b->phase = BATTLE_OFF;
        event_battle_return(v);
#ifdef CTA_BOSS_PROBE
        ++g_battle_empty[0];
        g_battle_empty[1] = (uint32_t)camera_x;
        g_battle_empty[2] = (uint32_t)camera_y;
        {
            unsigned k = 0;
            for (i = 1; i < v->actor_count && k < 16; i++) {
                const EventActor *a = v->actors + i;
                unsigned kind = v->system[0x1100 + i * 2];
                if (kind != 5 && kind != 6) {
                    continue;
                }
                g_battle_empty[3 + k++] =
                    i | (uint32_t)((a->fixed_x >> 8) & 255) << 8 |
                    (uint32_t)((a->fixed_y >> 8) & 255) << 16 |
                    (uint32_t)(a->visible | a->dead << 1 | a->positioned << 2 | a->defined << 3 |
                               (v->system[0x1a81 + i * 2] & 128 ? 16 : 0))
                        << 24;
            }
        }
#endif
        ++b->revision;
        snapshot(b, v);
        return;
    }
    if (!battle_magus_stage(v)) {
        event_battle_palette_begin(v);
    }
    for (i = 0; i < 3; i++) {
        unsigned id = v->system[SAVED_PARTY + i], a = v->party_actors[i];
        CtBattleUnit *u = b->units + i;
        if (id >= 7 || a >= v->actor_count) {
            continue;
        }
        u->present = 1;
        u->actor = (uint8_t)a;
        u->id = (uint8_t)id;
        u->saved = v->actors[a];
        u->disarmed = (uint8_t)member_disarmed(v, id);
        battle_stats_pc(v->system + SAVED_SHEETS + id * 80, &u->stats);
        b->present |= 1u << i;
        b->start_hp[i] = u->stats.hp;
        if (v->actors[a].palette < v->palette_count) {
            EventPalette *p = v->palettes + v->actors[a].palette;
            unsigned k, weapon = sanctum_weapon_look(v->system[SAVED_SHEETS + id * 80 + 0x29]);
            status_colours_save(b, p, i);
            for (k = 0; k < 3; k++) {
                u->weapon_colors[k] = p->colors[13 + k];
                if (weapon < CT_BATTLE_WEAPON_PALETTE_COUNT) {
                    p->colors[13 + k] = ct_battle_weapon_palettes[weapon][k];
                }
            }
            ++p->revision;
        }
    }
    /* C1:350F-354A faces each PC toward the nearest living enemy after
       all enemy slots are staged, rather than retaining the field turn. */
    for (i = 0; i < 3; i++) {
        if (b->units[i].present) {
            pc_aim(b, v, i);
            pose(b, v, i, ready_pose(b->units + i));
        }
    }
    for (i = 0; i < 11; i++) {
        CtBattleUnit *u = b->units + i;
        if (u->present) {
            u->atb.reload = battle_math_reload(u->stats.speed, v->system[SAVED_BATTLE_OPTIONS] & 7,
                                               &ct_battle_reload[0][0]);
        }
        timers[i] = u->atb;
    }
    {
        unsigned active = b->present;
        for (i = 0; i < 11; i++) {
            if (b->units[i].hidden || b->units[i].disarmed) {
                active &= ~(1u << i);
            }
        }
        battle_math_atb_initial(timers, (uint16_t)active, 11);
    }
    for (i = 0; i < 11; i++) {
        b->units[i].atb = timers[i];
    }
    if (b->demo) {
        demo_gauges(b);
    }
    { /* C1/8030-8097: the present PCs and enemy slots 3-10 ($AEC6 = 8),
         drawn in random order (C1/AF22, redrawn until unused). */
        uint8_t pool[11];
        unsigned pool_count = 0, k;
        for (i = 0; i < 3; i++) {
            if (b->units[i].present && !b->units[i].disarmed) {
                pool[pool_count++] = (uint8_t)i;
            }
        }
        for (i = 10; i >= 3; i--) {
            pool[pool_count++] = (uint8_t)i;
        }
        b->turn_count = (uint8_t)pool_count;
        memset(b->turn_order, BATTLE_NONE, sizeof(b->turn_order));
        for (k = 0; k < pool_count;) {
            unsigned y = battle_math_random(&b->rng, (uint8_t)pool_count, 0);
            if (pool[y] != BATTLE_NONE) {
                b->turn_order[k++] = pool[y];
                pool[y] = BATTLE_NONE;
            }
        }
        /* C1/8097-80D6: the present enemy slots ($AF0D) in random order. */
        for (i = 0, pool_count = 0; i < 8; i++) {
            pool[i] = b->units[3 + i].present ? (uint8_t)i : BATTLE_NONE;
            pool_count += b->units[3 + i].present != 0;
        }
        memset(b->enemy_order, BATTLE_NONE, sizeof(b->enemy_order));
        for (k = 0; k < pool_count;) {
            unsigned y = battle_math_random(&b->rng, 8, 0);
            if (pool[y] != BATTLE_NONE) {
                b->enemy_order[k++] = (uint8_t)y;
                pool[y] = BATTLE_NONE;
            }
        }
        b->turn_ptr = 0;
        /* C1:8121 increments the retained $0027; C1:82A2 scans on odd
           passes. Scene 172 keeps its separate battle staging. */
        b->turn_pass = battle_pass_seed(v);
        b->turn_unit = BATTLE_NONE;
        b->logic_phase = 1; /* the first ATB tick comes on the second running frame */
        b->slot2_target_drop = 1;
    }
    formation_link(b, v);
    if (!(b->present & 7) || !(b->present & 0x7f8)) {
        fault(b, 0xd8);
    }
    ++b->revision;
    snapshot(b, v);
}

void battle_begin(CtBattle *b, EventVm *v)
{
    begin(b, v, 0, 0, 0);
}

void battle_begin_at(CtBattle *b, EventVm *v, int x, int y)
{
    begin(b, v, 1, x, y);
}

void battle_set_movement_collision(CtBattle *battle_state, CtBattleMoveBlocked blocked,
                                   void *context)
{
    enum { SIDE = 16, OPEN_MIN = 2, OPEN_RIGHT = 14, OPEN_BOTTOM = 13, SOLID = 0x40, WALL = 0x80 };

    battle_state->movement_blocked = blocked;
    battle_state->movement_context = context;
    for (unsigned row = 0; row < SIDE; ++row) {
        for (unsigned column = 0; column < SIDE; ++column) {
            unsigned flags = SOLID | WALL;
            if (row >= OPEN_MIN && row < OPEN_BOTTOM && column >= OPEN_MIN && column < OPEN_RIGHT) {
                unsigned terrain =
                    blocked ? (unsigned)blocked(context, 0,
                                                ((battle_state->arena_x >> 4) + (int)column) * SIDE,
                                                ((battle_state->arena_y >> 4) + (int)row) * SIDE)
                            : 0;
                flags = ((terrain & CT_BATTLE_MOVE_SOLID) ? SOLID : 0) |
                        ((terrain & CT_BATTLE_MOVE_WALL) ? WALL : 0);
            }
            g_battle_grid[row * SIDE + column] = (uint8_t)flags;
        }
    }
}

#include "battle_outcome.inc"

/* A unit's arena tile: its $1D0C/$1D23 byte shifted by C1/011A. The arena
   bytes are relative to the battle view, so a camera that is not 16-pixel
   aligned does not move tile borders. */
static unsigned arena_tile_x(const CtBattle *b, const EventActor *a)
{
    return ((unsigned)(a->x - b->arena_x) & 255u) >> 4;
}

static unsigned arena_tile_y(const CtBattle *b, const EventActor *a)
{
    return ((unsigned)(script_foot_y(a) - b->arena_y) & 255u) >> 4;
}

static unsigned tile_distance(unsigned a, unsigned c)
{
    return a > c ? a - c : c - a;
}

/* Living enemies within a squared tile distance of a unit (C1/2701, used by
   both the target brackets and C1/C579 when the action fires). The squares
   come from CC:FB6F and are summed in 8 bits with the carry dropped, so the
   comparison with the radius sees (dx^2 + dy^2) mod 256. */
static uint16_t radius_set(const CtBattle *b, const EventVm *v, unsigned centre, unsigned r2)
{
    const EventActor *c = v->actors + b->units[centre].actor;
    unsigned cx = arena_tile_x(b, c), cy = arena_tile_y(b, c), i;
    uint16_t set = 0;
    for (i = 3; i < 11; i++) {
        if (live(b->units + i)) {
            const EventActor *other = v->actors + b->units[i].actor;
            unsigned dx = tile_distance(arena_tile_x(b, other), cx),
                     dy = tile_distance(arena_tile_y(b, other), cy);
            unsigned sum =
                (unsigned)(ct_battle_bank_cc[0xFB6F + dx] + ct_battle_bank_cc[0xFB6F + dy]) & 255u;
            if (i == centre || sum <= r2) {
                set |= (uint16_t)(1u << i);
            }
        }
    }
    return set;
}

/* C1/25A3: the original two bearing windows, half-width two*8 pixels.
   Slash extends from the caster; Flame Toss ends at the target. */
static int bearing_inside(unsigned value, unsigned low, unsigned high)
{
    return low >= 0xC0 ? !(high < value && value < low) : value >= low && value <= high;
}

static uint16_t band_set(const CtBattle *b, const EventVm *v, unsigned actor, unsigned victim,
                         unsigned shortened)
{
    const EventActor *a = v->actors + b->units[actor].actor,
                     *t = v->actors + b->units[victim].actor;
    unsigned db = battle_anim_bearing(a->x, a->y, t->x, t->y), i;
    unsigned lo1 = db, hi1 = (db + 64) & 255, lo2 = (db + (shortened ? 128 : 192)) & 255,
             hi2 = (db + (shortened ? 192 : 0)) & 255;
    int x1 = a->x + battle_anim_trig(db, 16), y1 = a->y + battle_anim_trig((db + 192) & 255, 16);
    int x2 = (shortened ? t->x : a->x) + battle_anim_trig((db + 128) & 255, 16);
    int y2 = (shortened ? t->y : a->y) + battle_anim_trig((db + 64) & 255, 16);
    uint16_t set = (uint16_t)(1u << victim);
    for (i = actor >= 3 ? 0 : 3; i < (actor >= 3 ? 3u : 11u); i++) {
        if (i != victim && live(b->units + i)) {
            const EventActor *e = v->actors + b->units[i].actor;
            if (bearing_inside(battle_anim_bearing(x1, y1, e->x, e->y), lo1, hi1) &&
                bearing_inside(battle_anim_bearing(x2, y2, e->x, e->y), lo2, hi2)) {
                set |= 1u << i;
            }
        }
    }
    return set;
}

/* Brackets and dispatch use exactly the same set over live arena feet. */
static uint16_t tech_set(const CtBattle *b, const EventVm *v, unsigned group, unsigned actor,
                         unsigned victim, uint8_t *all)
{
    unsigned i;
    uint16_t set = 0;
    group &= 0x7F;
    *all = 0;
    if (group == 1 || group == 4 || group == 8 || group == 10) {
        unsigned lo = group == 1 || group == 4 ? 0 : 3, hi = lo ? 11 : 3;
        *all = 1;
        for (i = lo; i < hi; i++) {
            if (b->units[i].present && (group == 4 ? fallen(b->units + i) : live(b->units + i))) {
                set |= 1u << i;
            }
        }
        return set;
    }
    if (group == 0x11 || group == 0x13 || group == 0x14 || group == 0x1B) {
        unsigned c = group == 0x1B ? 6 : 3, s = actor;
        if (group != 0x11) {
            for (s = 0; s < 3 && !(b->units[s].present && b->units[s].id == c); s++) {}
        }
        *all = 1;
        return s < 3 ? radius_set(b, v, s, group == 0x11 || group == 0x13 ? 16u : 25u) : 0;
    }
    if (victim >= 11) {
        return 0;
    }
    if (group == 0x12 || group == 0x1A) {
        return radius_set(b, v, victim, group == 0x12 ? 9u : 25u);
    }
    if (group == 0x0B || group == 0x0C || group == 0x0D) {
        if (group == 0x0D) {
            for (actor = 0; actor < 3 && !(b->units[actor].present && b->units[actor].id == 3);
                 actor++) {}
        }
        return actor < 3 ? band_set(b, v, actor, victim, group == 0x0C) : 0;
    }
    if (group == 0x0F) {
        const EventActor *t = v->actors + b->units[victim].actor;
        for (i = 3; i < 11; i++) {
            if (live(b->units + i)) {
                const EventActor *e = v->actors + b->units[i].actor;
                if (e->y - t->y >= -32 && e->y - t->y <= 32) {
                    set |= 1u << i;
                }
            }
        }
        return set | (1u << victim);
    }
    return (uint16_t)(1u << victim);
}

static void accumulate_hit(CtBattleHit *total, const CtBattleHit *hit)
{
    int delta = (total->healing ? -(int)total->damage : total->damage) +
                (hit->healing ? -(int)hit->damage : hit->damage);
    total->healing = (uint8_t)(delta < 0);
    if (delta < 0) {
        delta = -delta;
    }
    total->damage = (uint16_t)(delta > 9999 ? 9999 : delta);
    total->mp_restore += hit->mp_restore;
    total->critical |= hit->critical;
    total->drain_hp += hit->drain_hp;
    total->drain_mp += hit->drain_mp;
    total->mp_damage += hit->mp_damage;
    total->status_changed |= hit->status_changed;
    total->woke |= hit->woke;
    total->lethal |= hit->lethal;
    total->sacrifice |= hit->sacrifice;
    if (hit->charm) {
        total->charm = hit->charm;
    }
    total->missed &= hit->missed;
    total->script_flags |= hit->script_flags;
}

static uint16_t item_mask(const CtBattle *b, unsigned id, unsigned selected);

/* C1:E8E2 latches each participant's miss flag. C1:F132 also selects the
   second track set when instant-death failures empty the action target mask. */
static int miss_variant(const CtBattle *b, uint16_t targets)
{
    uint16_t removed = 0;
    for (unsigned i = 0; i < BATTLE_UNITS; ++i) {
        const CtBattleHit *hit = b->pending_hits + i;
        if (!(targets & (1u << i))) {
            continue;
        }
        if (hit->script_flags & CT_HIT_MISS_VARIANT) {
            return 1;
        }
        if (hit->script_flags & CT_HIT_REMOVE_TARGET) {
            removed |= (uint16_t)(1u << i);
        }
    }
    return targets && removed == targets;
}

/* The script C1/432C.. dispatches for this action, from the live arena
   (feet relative to the original 256x224 viewport). Roles: the actor, a
   combo's partners in the tech's order, the primary victim, the rest. */
/* E4:F600 byte 4: the enemy is drawn on the arena. */
enum { LAYOUT_ON_ARENA = 4 };

/* CC/EC63 takes the last arena kind in formation order from E1:DE00.
   Kinds 3 and 4 write other battle flags and do not change $99D2. */
static uint16_t enemy_arena_kind(unsigned enemy)
{
    switch (enemy) {
    case 0xBC:
        return 0x5902;
    case 0xBD:
        return 0x6002;
    case 0xD1:
        return 0x7001;
    case 0xCB:
    case 0xCC:
    case 0xCD:
    case 0xD4:
        return 0x6001;
    default:
        return 0;
    }
}

static uint16_t battle_arena_kind(const CtBattle *battle)
{
    uint16_t kind = 0;
    for (unsigned seat = BATTLE_PARTY_SEATS; seat < BATTLE_UNITS; ++seat) {
        const CtBattleUnit *unit = battle->units + seat;
        uint16_t own = unit->present ? enemy_arena_kind(unit->id) : 0;
        if (own) {
            kind = own;
        }
    }
    return kind;
}

unsigned battle_body_flash(const CtBattle *battle, unsigned *first)
{
    unsigned kind;

    if (!battle->phase || !battle->script.on) {
        return 0;
    }
    kind = battle_arena_kind(battle);
    if (!kind) {
        return 0;
    }
    *first = kind >> 8;
    for (unsigned seat = 3; seat < BATTLE_UNITS; ++seat) {
        const CtBattleUnit *unit = battle->units + seat;
        if (unit->present && unit->flash &&
            (battle_enemy_record(unit->saved.sprite)[4] & LAYOUT_ON_ARENA)) {
            return unit->flash_id;
        }
    }
    return 0;
}

/* These actions bring the enemies of hit_set onto the field. */
static int brings_enemies(unsigned kind)
{
    return kind == BATTLE_ACTION_FORM_CHANGE || kind == BATTLE_ACTION_REVIVAL;
}

/* The arriving units stay unseen until their script shows them. */
static void script_hide_arrivals(CtBattle *b, unsigned kind, unsigned arrivals)
{
    for (unsigned seat = BATTLE_PARTY_SEATS; seat < BATTLE_UNITS; ++seat) {
        if (arrivals & (1u << seat)) {
            b->script.unit[seat].hidden =
                kind == BATTLE_ACTION_REVIVAL ? CT_SCRIPT_FALLEN : CT_SCRIPT_RESERVE;
        }
    }
}

#include "battle_actions.inc"

static void feedback_tick(CtBattle *b, EventVm *v)
{
    unsigned i;
    for (i = 0; i < 11; i++) {
        if (b->units[i].present) {
            CtBattleUnit *u = b->units + i;
            EventActor *a = v->actors + u->actor;
            if (u->flash && !--u->flash) {
                u->flash_id = 0;
            }
            if (u->popup) {
                --u->popup;
            }
            if (u->hurt && !--u->hurt && live(u)) {
                pose(b, v, i, 3);
            }
            if (b->action &&
                (i == b->actor || (b->choreographed == 2 && battle_script_owns(&b->script, i)))) {
                continue;
            }
            if (u->hurt || (i < 3 && b->phase != BATTLE_RUNNING && b->phase != BATTLE_INTRO)) {
                battle_anim_pose_tick(&u->pose, a);
            } else if (i >= 3 && !b->action) {
                battle_anim_idle_tick(&u->pose, a);
            }
        }
    }
}

/* A reaction that only stores stats or flags starts no action, and an enemy
   whose corpse stands runs no death sequence. Neither would bring the result
   check back once that reaction was the last thing it waited on. */
static void silent_reaction_result(CtBattle *b, EventVm *v)
{
    if (!b->action && !b->hold && !b->dying) {
        outcome(b, v);
    }
}

/* A death reaction that found nobody to act on: the enemy is done dying and the
   result check runs. */
static void abandoned_death_reaction(CtBattle *b, EventVm *v, CtBattleUnit *u)
{
    if (!u->ai.dying) {
        return;
    }
    u->ai.dying = 0;
    silent_reaction_result(b, v);
}

/* The new form or the revived enemies stand where the script left them. */
static void close_arrival(CtBattle *b, EventVm *v)
{
    CtBattleUnit *u = b->units + b->actor;

    for (unsigned seat = BATTLE_PARTY_SEATS; seat < BATTLE_UNITS; ++seat) {
        EventActor *arrival = v->actors + b->units[seat].actor;

        if (b->hit_set & (1u << seat)) {
            CtBattleStats *stats = &b->units[seat].stats;

            /* A new form keeps the old one's HP, up to its own maximum. */
            if (stats->hp > stats->max_hp) {
                stats->hp = stats->max_hp;
            }
            arrival->visible = 1;
            battle_anim_enemy_init(&b->units[seat].movement, arrival,
                                   (uint8_t)(seat - BATTLE_PARTY_SEATS));
            pose(b, v, seat, 3);
        }
    }
    b->action = 0;
    b->animation_events |= CT_ANIM_COMPLETE;
    ++b->animation_completions;
    ++b->revision;
    if (b->action_kind == BATTLE_ACTION_FORM_CHANGE) {
        v->actors[u->actor].visible = 0;
        abandoned_death_reaction(b, v, u);
    } else if (b->action_counter) {
        u->ai.dying = 0;
        silent_reaction_result(b, v);
    } else {
        u->planned = 0;
        battle_math_atb_finish(&u->atb, &u->stats);
    }
}

/* CD:0043-0093 chooses a body's effect. Bit 0 of the enemy's flag byte asks for
   the long boss death, program 38, instead of the ordinary dissolve. An arena
   whose body is part of the background dissolves the enemies of layout 4-7. */
static int dies_as_boss(const CtBattle *b, const EventVm *v, const CtBattleUnit *u)
{
    enum { BOSS_DEATH = 1, ARENA_BODY = 2, KEEP_DISSOLVE = 0x10 };

    unsigned arena = battle_arena_kind(b) & 0xFF;

    if (battle_magus_stage(v) || added_enemy(u) || !(u->stats.enemy_flags & BOSS_DEATH)) {
        return 0;
    }
    if (arena && arena != ARENA_BODY) {
        return !(v->system[SAVED_BATTLE_RESULT_FLAGS] & KEEP_DISSOLVE) &&
               !(battle_enemy_record(u->saved.sprite)[4] & LAYOUT_ON_ARENA);
    }
    return 1;
}

static void death_begin(CtBattle *b, const EventVm *v, unsigned seat)
{
    CtBattleScript *s = &b->script;

    b->death_actor = (uint8_t)seat;
    b->death_age = 0;
    if (dies_as_boss(b, v, b->units + seat)) {
        memset(s, 0, sizeof(*s));
        battle_program_load(&s->program, BATTLE_FX_BOSS_DEATH);
        s->on = 1;
        s->store[0x1b] = 1;
    } else {
        /* CD:0093 calls CD:3B71 with the dying unit's $1D0C as pan. */
        enum { PLAY_PANNED = 0x18, DISSOLVE_SOUND = 0x95 };
        int x, y;
        unit_foot(b, v, seat, &x, &y);
        battle_script_sound(s, PLAY_PANNED, DISSOLVE_SOUND, (unsigned)x);
    }
}

int battle_boss_dying(const CtBattle *b)
{
    return b->death_actor < BATTLE_UNITS && b->script.on &&
           b->script.program.fx == BATTLE_FX_BOSS_DEATH;
}

/* One frame of the body's effect. Returns 1 when the body is gone. */
static int death_step(CtBattle *b)
{
    enum { DISSOLVE_FRAMES = 43 };

    CtBattleScript *s = &b->script;

    if (!battle_boss_dying(b)) {
        return ++b->death_age == DISSOLVE_FRAMES;
    }
    battle_program_frame(&s->program, s->store, s->store + 0x20);
    if (s->program.sound) {
        s->program.sound = 0;
        battle_script_sound(s, 0x18, s->program.sound_id, s->program.sound_pan);
    }
    if (!s->program.done) {
        return 0;
    }
    s->on = 0;
    return 1;
}

static void death_tick(CtBattle *b, EventVm *v)
{
    int i;
    if (b->death_actor == BATTLE_NONE) {
        for (i = 10; i >= 3; --i) {
            if (!(b->dying & (1u << i))) {
                continue;
            }
            if (dream_devourer(b->units + i)) {
                enum { SCRIPTED_KNOCKOUT = 4 };

                b->enemy_co_actor[0] = b->enemy_co_actor[1] = BATTLE_NONE;
                b->action_counter = 0;
                start_action(b, v, (unsigned)i, (unsigned)i, SCRIPTED_KNOCKOUT,
                             CT_DREAM_KNOCKOUT_TECH);
                return;
            }
            death_begin(b, v, (unsigned)i);
            break;
        }
        return;
    }
    if (!death_step(b)) {
        return;
    }
    v->actors[b->units[b->death_actor].actor].visible = 0;
    b->dying &= (uint16_t)~(1u << b->death_actor);
    b->death_actor = BATTLE_NONE;
    if (!b->dying) {
        outcome(b, v);
        return;
    }
    for (i = 10; i >= 3; --i) {
        if (b->dying & (1u << i)) {
            death_begin(b, v, (unsigned)i);
            return;
        }
    }
}

/* CD/0295, the enemy tech's name box: a message other than the one still
   up opens the box and holds the turn 11 frames (two CD/3E7D waits, eight
   CD/3E3B and one CD/3E75) before the action starts; the box then stays
   CD/019D[message speed] frames (160 at the default), measured from its
   tenth frame. Returns 1 when the action now waits for the box. */
static int announce(CtBattle *b, const EventVm *v, unsigned actor, unsigned victim, unsigned kind,
                    unsigned arg, unsigned message)
{
    /* The added enemies number their own message list. */
    int added = actor < BATTLE_UNITS && added_enemy(b->units + actor) != 0;
    int shown = b->held_actor < BATTLE_UNITS && added_enemy(b->units + b->held_actor) != 0;
    if (!message || message >= (added ? ct_dream_message_count : CT_BATTLE_MESSAGE_COUNT) ||
        (message == b->box && added == shown)) {
        return 0;
    }
    b->box = (uint8_t)message;
    b->box_timer = (uint16_t)(10 + message_dwell(v));
    b->hold = 11;
    b->held_actor = (uint8_t)actor;
    b->held_victim = (uint8_t)victim;
    b->held_kind = (uint8_t)kind;
    b->held_arg = (uint8_t)arg;
    b->held_counter = b->action_counter;
    ++b->revision;
    return 1;
}

#include "battle_enemies.inc"
#include "battle_commands.inc"

/* The messages for new techs are the plan's last ones. */
unsigned battle_result_tech(const CtBattle *b)
{
    return b->learned_techs[b->result_index - (b->result_count - b->learned_count)];
}

void battle_results_plan(CtBattle *b)
{
    unsigned n = 0;
    if (b->escaped) {
        b->result_kinds[n++] = BATTLE_RESULT_ESCAPED;
    } else {
        if (b->reward_xp) {
            b->result_kinds[n++] = BATTLE_RESULT_XP;
        }
        if (b->reward_tp) {
            b->result_kinds[n++] = BATTLE_RESULT_TP;
        }
        if (b->reward_gold) {
            b->result_kinds[n++] = BATTLE_RESULT_GOLD;
        }
        if (b->learned & CT_BATTLE_REWARD_LEVEL) {
            b->result_kinds[n++] = BATTLE_RESULT_LEVEL;
        }
        for (unsigned i = 0; i < b->learned_count; ++i) {
            b->result_kinds[n++] = BATTLE_RESULT_LEARNED;
        }
    }
    b->result_count = (uint8_t)n;
    b->result_index = b->result_visible = 0;
}

/* CD:03EE: the effect a fight ends on, once its music has faded: 87 after a scripted loss
   (CD:0D93), and 84 after the last battle is won (CD:0DB1), which waits for the vortex to
   take its last colours and holds them. Returns whether it is over. */
static int battle_result_effect(CtBattle *b)
{
    enum {
        FADE_FRAMES = 35,
        LOAD_FRAMES = 38,
        HOLD_FRAMES = 0x80,
        EXIT_FRAMES = 2,
        SCRIPT_BUSY = 0x1B
    };

    CtBattleScript *s = &b->script;
    int won = b->phase == BATTLE_VICTORY;

    if (b->timer && b->result_fx_stage != BATTLE_RESULT_FX_DONE) {
        return 0;
    }
    switch (b->result_fx_stage) {
    case BATTLE_RESULT_FX_OFF:
        b->result_fx_stage = BATTLE_RESULT_FX_FADE;
        b->timer = FADE_FRAMES;
        b->animation_events |= BATTLE_EVENT_RESULT_FADE;
        ++b->revision;
        break;
    case BATTLE_RESULT_FX_SETTLE:
        if (lavos_core_settled(&b->core)) {
            b->result_fx_stage = BATTLE_RESULT_FX_HOLD;
            b->timer = HOLD_FRAMES;
        }
        break;
    case BATTLE_RESULT_FX_FADE:
        if (won) {
            b->core.defeated = 1;
            b->result_fx_stage = BATTLE_RESULT_FX_SETTLE;
            break;
        }
        /* fall through */
    case BATTLE_RESULT_FX_HOLD:
        memset(s, 0, sizeof(*s));
        battle_program_load(&s->program, won ? CT_LAVOS_CORE_FX_DEFEAT : BATTLE_FX_SCRIPTED_LOSS);
        b->result_fx_stage = BATTLE_RESULT_FX_LOAD;
        b->timer = LOAD_FRAMES;
        b->animation_events |= BATTLE_EVENT_RESULT_SONG;
        break;
    case BATTLE_RESULT_FX_LOAD:
        s->on = 1;
        s->store[SCRIPT_BUSY] = 1;
        b->result_fx_stage = BATTLE_RESULT_FX_PLAY;
        break;
    case BATTLE_RESULT_FX_PLAY:
        battle_program_frame(&s->program, s->store, s->store + 0x20);
        battle_script_program_sound(s);
        if (s->program.done) {
            b->result_fx_stage = BATTLE_RESULT_FX_EXIT;
            b->timer = EXIT_FRAMES;
        }
        break;
    default:
        b->result_fx_stage = BATTLE_RESULT_FX_DONE;
        return 1;
    }
    return 0;
}

#include "battle_turns.inc"

int battle_tick(CtBattle *b, EventVm *v, uint16_t keys)
{
    int done = battle_frame(b, v, keys);

    if (b->core.on && !b->paused) {
        core_tick(b, v);
    }
    /* CF:E75C: the linked formation follows its anchor after the frame's
       movement and action. */
    if (!done && b->formation_anchor) {
        formation_follow(b, v);
#ifdef CTA_DEVELOPER_MENU
        export_feet(b, v);
#endif
    }
    return done;
}

/* Enemies who stay in the scene after their fight and whose script then moves
   them off or to a mark. That move starts from where the fight leaves them, so
   they are not returned to the field position saved at its start. */
static int moves_from_battle_position(const EventVm *v, unsigned object)
{
    static const struct {
        uint16_t scene;
        uint8_t object;
    } movers[] = {
        {6, 8},    /* Gato walks to tile (08,08). */
        {71, 25},  /* The gaoler walks to (0C,37) and out of the cellblock. */
        {151, 18}, /* Masa glides to (06,0E). */
        {151, 19}, /* Mune glides to (09,0E). */
        {169, 12}, /* Slash leaps to (08,23). */
    };

    for (unsigned i = 0; i < sizeof(movers) / sizeof(movers[0]); i++) {
        if (movers[i].scene == v->scene && movers[i].object == object) {
            return 1;
        }
    }
    return 0;
}

void battle_finish(CtBattle *b, EventVm *v)
{
    enum { MAGUS_SCENE = 172, OCEAN_PALACE_LAVOS_SCENE = 467 };

    unsigned i, loss = b->phase == BATTLE_DEFEAT, down = 0;
    /* The Magus fight and the Ocean Palace Lavos fight continue into a
       cutscene after a loss, and the SNES leaves the members who fell lying
       in their collapsed battle pose through it. Note them before C1:8423
       below gives their HP back. */
    int keep_fallen = loss && (v->scene == MAGUS_SCENE || v->scene == OCEAN_PALACE_LAVOS_SCENE);
    for (i = 0; i < 3; i++) {
        if (keep_fallen && fallen(b->units + i)) {
            down |= 1u << i;
        }
    }
    /* C1:8423: a lost fight that the field continues gives each PC back
       the HP it opened with. C1:EAE8 then clears the three battle status
       bytes before the writeback, and CF:FCCF floors every character
       sheet's zero HP to one. The Magus fight (docs/battle-stage.md) keeps
       its own loss: its cutscene holds the downed members collapsed. */
    if (loss && v->scene != MAGUS_SCENE) {
        for (i = 0; i < 3; i++) {
            if (b->units[i].present) {
                b->units[i].stats.hp = b->start_hp[i];
            }
        }
    }
    for (i = 0; i < 3; i++) {
        if (b->units[i].present) {
            b->units[i].stats.status = 0;
        }
    }
    persistent(b, v);
    for (i = 0; i < 7; i++) {
        uint8_t *hp = v->system + 0x2603 + i * 80;
        if (!(hp[0] | hp[1])) {
            hp[0] = 1;
        }
    }
    for (i = 0; i < 11; i++) {
        if (b->units[i].present) {
            CtBattleUnit *u = b->units + i;
            EventActor *a = v->actors + u->actor;
            if (i < 3 && a->palette < v->palette_count) {
                unsigned k;
                EventPalette *p = v->palettes + a->palette;
                status_colours_restore(b, v, i);
                for (k = 0; k < 3; k++) {
                    p->colors[13 + k] = u->weapon_colors[k];
                }
                if (b->core.white) {
                    memset(p->colors, 0xFF, sizeof(p->colors)); /* D1/E899: the room stays white */
                }
                ++p->revision;
            }
            int battle_x = a->fixed_x / 16, battle_y = (a->fixed_y + 1) / 16;
            {
                /* After a loss in those two fights a fallen member keeps the collapsed
                   battle pose, not the standing field pose saved at the fight's start. */
                unsigned keep = i < 3 && (down & (1u << i));
                uint8_t anim = a->animation, mode = a->animation_mode, facing = a->facing;
                *a = u->saved;
                if (keep) {
                    a->animation = anim;
                    a->animation_mode = mode;
                    a->animation_tick = 0;
                    a->animation_repeats = 0;
                    a->facing = facing;
                }
            }
            if (i >= 3 && moves_from_battle_position(v, u->actor)) {
                event_place_object(v, u->actor, battle_x, battle_y);
            }
            if (i >= 3 && v->system[0x1100 + u->actor * 2] == 5) {
                /* C0:07ED..080C hides the enemy and pauses its script. A later
                   event can resume it, unlike an object removed with opcode 0A. */
                a->visible = 0;
                a->moving = 0;
                v->system[0x0f00 + u->actor * 2] = 0;
                v->system[0x1000 + u->actor * 2] |= 0x80;
                v->system[0x1a81 + u->actor * 2] = 0;
            }
        }
    }
    /* CD:0438 consumes the encounter's result flags before C0 resumes field scripts. */
    if (!battle_magus_stage(v)) {
        v->system[SAVED_BATTLE_RESULT_FLAGS] = 0;
    }
    if (b->result_fx_stage) {
        b->result_fx_stage = BATTLE_RESULT_FX_OFF;
        b->script.on = 0;
    }
    v->system[0x117] &= (uint8_t)~1;
    v->system[0x118] |= 1;
    v->system[0x11f] = 0;
    /* $0027 survives the source battle return and the next location load. */
    if (!battle_magus_stage(v)) {
        v->system[SOURCE_BATTLE_PASS_COUNTER] = b->turn_pass;
    }
    event_battle_return(v);
    /* C1:845A calls FD:AAB0 on every exit: bit n of $7F01EE is $AE85+n. */
    v->global[STORY_BATTLE_DEFEATED] = b->defeated;
    v->global[STORY_BATTLE_LOST] = (uint8_t)loss;
    event_run_room_function(v);
    b->phase = BATTLE_OFF;
    ++b->revision;
    snapshot(b, v);
}
