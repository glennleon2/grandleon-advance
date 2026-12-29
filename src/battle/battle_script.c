/* The original battle animation interpreter, native. Laws from
   BelthasarProject 9dcdf626 src/battle/battle.c (MIT, third_party/belthasar),
   ported to compact per-entity state; addresses name the cartridge's. */
#include "battle_script.h"
#include "byte_access.h"
#include "dream_battle.h"
#include "battle_anim.h"
#include "battle_data.h"
#include "battle_fx.h"
#include "color_tint.h"
#include "platform.h"
#include <string.h>

/* CC/E6F8, CC/EAAF: the party stands in OBJ palettes 5-7 and the enemies in 1-3. */
enum { PARTY_UNITS = 3 };

enum { NONE = -1, LIST_END = 0xFF };

/* CF/FBAE: $A5E3 is OBJ priority 2 (0x20), raised to 3 by $2989 bit 4. */
enum { OBJECT_ATTR_BASE = 0x20, OBJECT_ATTR_RAISE = 0x10 };

/* Frames from the action's start ($A013, C1/40A6) to its first op, measured:
   22 for every action without an effect program, more while CD/0018 loads
   one. For a BG3 program CD/0EBD waits 31 frames (CD:0F07, $2A21 bit 0) or
   15 (CD:0F23, main screen bit 2), then uploads five sheets one DMA a frame:
   10 frames when the frame is idle, more when the CPU is busy (41-57 frames
   to the first op in all). The lead keeps the programmed waits and the idle
   upload, the SNES's own minimum. An enemy's turn (C1/84BD) raises $A013 three frames later and
   runs its first op 24 after that, four more than a PC's in all; its close (C1/41BA) comes five
   frames after op 01 rather than two. */
enum {
    CT_SCRIPT_LEAD = 22,
    ANIM_TABLE_LEAD = 12, /* reached by every action: the shortest lead is CT_SCRIPT_LEAD */
    CT_SCRIPT_PROGRAM_LEAD = 4,
    CT_SCRIPT_BG3_UPLOAD = 10,
    CT_SCRIPT_ENEMY_LEAD = 4,
    CT_SCRIPT_TAIL = 2,
    CT_SCRIPT_ENEMY_TAIL = 5
};

#define BANK(ip) ((ip) >> 16)

/* The six points are $5DA0.. = $5D80[0x20 + 2k]: bytes of the store itself, so a
   `30 20 xx` (or any store op) sets a point, as Geyser's script does. */
#define POINT_X(s, k) ((s)->store[0x20 + 2 * (k)])
#define POINT_Y(s, k) ((s)->store[0x21 + 2 * (k)])

static uint8_t rom(uint32_t at)
{
    /* A table, not a chain of tests: the interpreter reads every op and operand here. */
    enum { FIRST_BANK = 0x0C };

    static const uint8_t *const banks[] = {
        ct_battle_bank_cc, ct_battle_bank_cd, ct_battle_bank_ce, NULL, NULL, ct_battle_bank_d1};
    unsigned bank = at >> 16;
    const uint8_t *bytes = NULL;

    if (bank - FIRST_BANK < sizeof(banks) / sizeof(banks[0])) {
        bytes = banks[bank - FIRST_BANK];
    } else if (bank == CT_DREAM_TRACK_BANK) {
        bytes = ct_dream_battle_tracks;
    }
    return bytes ? bytes[at & 0xFFFF] : 0;
}

static int s8(int v)
{
    v &= 255;
    return v & 128 ? v - 256 : v;
}

static unsigned absolute(int v)
{
    return (unsigned)(v < 0 ? -v : v);
}

/* C1/0222 (from, to) and C0:F700. */
static uint8_t bearing(int sx, int sy, int tx, int ty)
{
    return battle_anim_bearing(sx & 255, sy & 255, tx & 255, ty & 255);
}

/* C1:53B0 chooses decrement for a heading within half a turn above the target. */
static uint8_t homing_direction(unsigned heading, unsigned target)
{
    enum { ANGLE_MASK = 255, HALF_TURN = 128 };

    return (uint8_t)(((heading - target) & ANGLE_MASK) < HALF_TURN);
}

static uint8_t face_of(unsigned a)
{
    return event_mover_table[0x400 + (a & 255)] & 3;
}

/* C1/01F9 / CF/F9FB: scale * sin(angle) >> 8, the 8-bit result. */
static int trig(unsigned a, unsigned scale)
{
    return battle_anim_trig(a & 255, scale & 255);
}

static int near(int cx, int cy, int tx, int ty, int thr) /* CF/F957 */
{
    int dx = (cx - tx) & 255, dy = (cy - ty) & 255;
    if (dx & 128) {
        dx = (-dx) & 255;
    }
    if (dy & 128) {
        dy = (-dy) & 255;
    }
    return dx < thr && dy < thr;
}

/* ---------------------------------------------------------- roles ---- */
static int role(const CtBattleScript *s, int t)
{
    return t >= 0 && t < CT_SCRIPT_TRACKS ? s->role[t] : NONE;
}

/* The combatants an op on track t acts on: tracks 0-3 their role, 4 the
   $A018 list, effect tracks none (C1/5806's split). */
static int cmbs(const CtBattleScript *s, int t, int *out)
{
    int n = 0, i;
    if (t < 4) {
        int c = role(s, t);
        if (c >= 0) {
            out[n++] = c;
        }
    } else if (t == 4) {
        for (i = 0; i < CT_SCRIPT_UNITS && s->list[i] != LIST_END; i++) {
            out[n++] = s->list[i];
        }
    }
    return n;
}

static void get_pos(const CtBattleScript *s, int t, int *x, int *y)
{
    int c = role(s, t);
    if (c >= 0) {
        *x = s->unit[c].x;
        *y = s->unit[c].y;
    } else if (t >= 8) {
        *x = s->object[t - 8].x & 255;
        *y = s->object[t - 8].y & 255;
    } else {
        *x = s->track[t].scr_x;
        *y = s->track[t].scr_y;
    }
}

static void set_pos(CtBattleScript *s, int t, int x, int y)
{
    int c = role(s, t);
    if (c >= 0) {
        s->unit[c].x = (uint8_t)x;
        s->unit[c].y = (uint8_t)y;
    } else if (t >= 8) {
        s->object[t - 8].x = (int16_t)(x & 255);
        s->object[t - 8].y = (int16_t)(y & 255);
    } else {
        s->track[t].scr_x = (uint8_t)x;
        s->track[t].scr_y = (uint8_t)y;
    }
}

static void set_facing(CtBattleScript *s, int c, unsigned f)
{
    if (c >= 0 && c < CT_SCRIPT_UNITS) {
        s->unit[c].facing = (uint8_t)(f & 3);
    }
}

/* CC:EBCC seeds $98BF/$973F; C1:4F1A restores them to the active mover. */
static void unit_motion_defaults(CtScriptUnit *unit)
{
    enum { PC_SPEED = 2, PC_RATE = 1, SPEED_BYTE = 9, SPEED_MASK = 7, RATE_SHIFT = 4 };

    const uint8_t *record = battle_enemy_record(unit->sprite);
    unit->speed = PC_SPEED;
    unit->rate = PC_RATE;
    if (record) {
        unsigned motion = record[SPEED_BYTE];
        unit->speed = (uint8_t)(motion & SPEED_MASK);
        unit->rate = (uint8_t)(motion >> RATE_SHIFT);
    }
}

static void head_mirror(CtBattleScript *s, int t)
{
    if (t >= 8) {
        s->object[t - 8].head = s->track[t].head;
        return;
    }
    if (role(s, t) >= 0) {
        s->unit[role(s, t)].head = s->track[t].head;
    }
}

/* C1/762E: the point a mode names. */
static int resolve(CtBattleScript *s, int self, int mode, int *gx, int *gy)
{
    enum { PC0_ALIAS = 0x80 };

    int a, b, k;
    /* CE:30A3 uses index 80. C1:762E's byte dispatch wraps to C1:763A;
       the cleared $A094 role byte selects PC slot 0 for this ROM alias. */
    if (mode <= 8 || mode == PC0_ALIAS) {
        a = mode == PC0_ALIAS ? 0 : role(s, mode);
        if (a < 0) {
            return 0;
        }
        *gx = s->unit[a].x;
        *gy = s->unit[a].y;
        goto store;
    }
    if (mode <= 0x11) { /* C1/764A: the foot plus the cursor offsets */
        int o8, sum;
        a = role(s, mode - 9);
        if (a < 0) {
            return 0;
        }
        *gx = (s->unit[a].x + s->unit[a].cursor_x) & 255;
        o8 = s->unit[a].cursor_y & 255;
        sum = s->unit[a].y + o8;
        if (o8 & 128) {
            *gy = sum >= 256 ? sum & 255 : 0;
        } else {
            *gy = sum >= 256 ? 255 : sum;
        }
        goto store;
    }
    if (mode == 0x12) {
        *gx = s->point_x;
        *gy = s->point_y;
        return 1;
    }
    if (mode <= 0x15 || mode == 0x40) { /* C1/767E / C1/7914: midpoints */
        a = role(s, mode == 0x40 ? 1 : 0);
        b = role(s, mode == 0x13 ? 3 : mode == 0x14 ? 1 : 2);
        if (a < 0 || b < 0) {
            return 0;
        }
        *gx = ((s->unit[a].x + s->unit[b].x) >> 1) & 255;
        *gy = ((s->unit[a].y + s->unit[b].y) >> 1) & 255;
        goto store;
    }
    if (mode == 0x16) { /* C1/76D8: the X centroid, into both (as read) */
        int sx = 0;
        for (k = 0; k < 3; k++) {
            a = role(s, k);
            if (a < 0) {
                return 0;
            }
            sx += s->unit[a].x;
        }
        *gx = *gy = (sx / 3) & 255;
        goto store;
    }
    if (mode == 0x17) { /* C1/774E: 0x18 px ahead of the track's object */
        if (self < 0 || (self >= 4 && self < 8)) {
            return 0;
        }
        if (self < 8) {
            a = role(s, self);
            if (a < 0) {
                return 0;
            }
            k = s->unit[a].forward_head;
            *gy = (s->unit[a].y + trig(k, 0x18)) & 255;
            *gx = (s->unit[a].x + trig(k + 0x40, 0x18)) & 255;
        } else {
            const CtScriptObject *o = s->object + self - 8;
            k = o->bearing;
            *gy = (o->y + trig(k, 0x18)) & 255;
            *gx = (o->x + trig(k + 0x40, 0x18)) & 255;
        }
        goto store;
    }
    if (mode == 0x18) {
        *gx = *gy = 0x80;
        goto store;
    }
    if (mode <= 0x1B) {
        *gx = s->home_x[mode - 0x19];
        *gy = s->home_y[mode - 0x19];
        goto store;
    }
    if (mode <= 0x23) {
        const CtScriptObject *o = s->object + mode - 0x1C; /* C1/77EC */
        *gx = (o->x + o->dx) & 255;
        *gy = (o->y + o->dy) & 255;
        goto store;
    }
    if ((mode >= 0x24 && mode <= 0x29) || (mode >= 0x32 && mode <= 0x3F)) { /* C1/780B */
        int wa, wb, ax, ay, bx, by;
        a = role(s, (mode >= 0x32 && mode < 0x39) ? 1 : 0);
        b = role(s, 3);
        k = mode >= 0x39 ? mode - 0x39 : mode >= 0x32 ? mode - 0x32 : mode - 0x24;
        if (a < 0 || b < 0) {
            return 0;
        }
        wa = ct_battle_bank_cc[0xFB7F + 2 * k];
        wb = ct_battle_bank_cc[0xFB80 + 2 * k];
        ax = s->unit[a].x;
        ay = s->unit[a].y;
        bx = s->unit[b].x;
        by = s->unit[b].y;
        if (mode >= 0x39) {
            int i;
            for (i = 0; i < 2; i++) {
                const CtScriptUnit *u = s->unit + (i ? b : a);
                int x = (u->x + u->cursor_x) & 255, o8 = u->cursor_y & 255, sum = u->y + o8, y;
                if (o8 & 128) {
                    y = sum >= 256 ? sum & 255 : 0;
                } else {
                    y = sum >= 256 ? 255 : sum;
                }
                if (i) {
                    bx = x;
                    by = y;
                } else {
                    ax = x;
                    ay = y;
                }
            }
        }
        *gx = ((ax * wa + bx * wb) >> 3) & 255;
        *gy = ((ay * wa + by * wb) >> 3) & 255;
        goto store;
    }
    if (mode >= 0x2A && mode <= 0x31) {
        k = (mode - 0x2A) * 2;
        *gx = s->store[k];
        *gy = s->store[k + 1];
        goto store;
    }
    if (mode >= 0x41 && mode <= 0x47) { /* C1/7920: actor toward effect object 0 */
        int wa, wb;
        k = mode - 0x41;
        a = role(s, 0);
        if (a < 0) {
            return 0;
        }
        wa = ct_battle_bank_cc[0xFB7F + 2 * k];
        wb = ct_battle_bank_cc[0xFB80 + 2 * k];
        *gx = ((s->unit[a].x * wa + (s->object[0].x & 255) * wb) >> 3) & 255;
        *gy = ((s->unit[a].y * wa + (s->object[0].y & 255) * wb) >> 3) & 255;
        goto store;
    }
    return 0;
store:
    s->point_x = (uint8_t)*gx;
    s->point_y = (uint8_t)*gy;
    return 1;
}

#include "battle_script_movers.inc"

/* ---------------------------------------------------- effect objects --- */
/* C1/48EC: the animation set at $9885 in bank CE. */
/* The start and length of each of the sheets' sixteen animations. */
static __attribute__((optimize("O2"))) void anim_table_load(CtBattleScript *s)
{
    unsigned x = s->anim_word_lo | s->anim_word_hi << 8, cnt = 0, anim = 0, guard;
    s->anim_base[0] = (uint16_t)x;
    for (guard = 0; guard < 0x4000; guard++) {
        unsigned b = ct_battle_bank_ce[x & 0xFFFF] & 0xE0;
        if (!b) {
            x += 4;
            cnt++;
            continue;
        }
        if (!(b & 0x80)) {
            if (b & 0x40) {
                x += 4;
                cnt++;
                s->anim_len[anim] = (uint8_t)cnt;
                cnt = 0;
                continue;
            }
            s->anim_len[anim] = 0;
        }
        x += 4;
        if (++anim == 16) {
            break;
        }
        s->anim_base[anim] = (uint16_t)x;
        cnt = 0;
        x += 4;
        cnt++;
    }
}

static void object_arm(CtBattleScript *s, int o, unsigned k, unsigned mode) /* C1/4DDF */
{
    CtScriptObject *e = s->object + o;
    e->group = s->anim_len[k & 15];
    e->base = s->anim_base[k & 15];
    e->mode = (uint8_t)mode;
    e->dwell = 0;
    e->cursor = 0xFF;
}

static void object_frame(CtScriptObject *e) /* CC/F2A9 */
{
    unsigned prod = e->facing * ((e->group << 2) & 255), cur = (e->cursor + 1) & 255, x, d3, b0;
    int one = 0, end = 0;
    if (!cur && e->latch4) {
        e->mode = 0;
    }
    e->cursor = (uint8_t)cur;
    x = (cur * 4 + prod + e->base) & 0xFFFF;
    b0 = ct_battle_bank_ce[x];
    d3 = ct_battle_bank_ce[(x + 3) & 0xFFFF];
    if (d3 & 128) {
        one = 1;
        d3 &= 127;
    }
    e->dwell = (uint8_t)d3;
    e->dx = (int16_t)s8(ct_battle_bank_ce[(x + 1) & 0xFFFF]);
    e->dy = (int16_t)s8(ct_battle_bank_ce[(x + 2) & 0xFFFF]);
    if (b0 & 0xE0) {
        if (e->mode != 2) {
            e->mode = 0;
            end = 0x80;
        } else {
            e->cursor = 0xFF;
        }
    }
    e->frame = (uint8_t)((b0 & 0x1F) | end | (one ? 0x20 : 0));
}

static __attribute__((optimize("O2"))) void objects_service(CtBattleScript *s) /* CC/F278 */
{
    int o;
    for (o = 0; o < CT_SCRIPT_OBJECTS; o++) {
        if (s->object[o].mode && s->object[o].dwell) {
            --s->object[o].dwell;
        }
    }
    for (o = 0; o < CT_SCRIPT_OBJECTS; o++) {
        if (s->object[o].mode && !s->object[o].dwell) {
            object_frame(s->object + o);
        }
    }
}

static __attribute__((optimize("O2"))) void objects_follow(CtBattleScript *s) /* CF/ECC2 */
{
    int o;
    for (o = CT_SCRIPT_OBJECTS - 1; o >= 0; o--) {
        unsigned link = s->object[o].link;
        if (link & 0x80) {
            continue;
        }
        if (link & 0x40) {
            s->object[o].x = s->object[link & 7].x;
            s->object[o].y = s->object[link & 7].y;
        } else if (link < CT_SCRIPT_UNITS) {
            s->object[o].x = s->unit[link].x;
            s->object[o].y = s->unit[link].y;
        }
    }
}

/* C1/5D1D: record k of CD:($9882 + k*2) = [p, f] puts three colours of
   D1:4100[p*6] (f bit 7: seven of D1:4400[p*14]) at colour 1 + (f & mask)*4. */
static void palette_record(CtBattleScript *s, unsigned k, unsigned mask)
{
    unsigned at = (s->palette_word_lo | s->palette_word_hi << 8) + k * 2,
             p = ct_battle_bank_cd[at & 0xFFFF], f = ct_battle_bank_cd[(at + 1) & 0xFFFF],
             y = 1 + (f & mask) * 4, n = f & 0x80 ? 7 : 3,
             src = f & 0x80 ? 0x4400 + p * 14 : 0x4100 + p * 6, i;
    for (i = 0; i < n && y + i < 32; i++) {
        s->fx_palette[y + i] = (uint16_t)(ct_battle_bank_d1[(src + i * 2) & 0xFFFF] |
                                          ct_battle_bank_d1[(src + i * 2 + 1) & 0xFFFF] << 8);
    }
    ++s->fx_palette_rev;
}

static void palette_cycles(CtBattleScript *s) /* CC/F1E7 */
{
    int k;
    for (k = 0; k < 4; k++) {
        unsigned idx;
        if (!s->cycle_on[k] || --s->cycle_left[k]) {
            continue;
        }
        s->cycle_left[k] = s->cycle_period[k];
        ++s->cycle_at[k];
        idx = (s->cycle_first[k] + s->cycle_at[k]) & 255;
        if (idx > s->cycle_last[k]) {
            s->cycle_at[k] = 0;
            idx = s->cycle_first[k];
        }
        palette_record(s, (idx << 1 & 255) >> 1, 3);
    }
}

/* CF/E602: the colours op 69 gave the flashing units turn through their row. */
static void glow_tick(CtBattleScript *s)
{
    if (!s->glow_on || --s->glow_left) {
        return;
    }
    s->glow_left = s->glow_period;
    s->glow_turn = (uint8_t)((s->glow_turn + 1) % CT_TINT_FLASH_COLOURS);
    s->body_turn = (uint8_t)((s->body_turn + 1) % CT_TINT_BODY_TURNS);
}

/* ----------------------------------------------------------- arming --- */
static const uint16_t pc_tables[3] = {0x5EC6, 0x5EF0, 0x63F0}, enemy_tables[2] = {0x5FF0, 0x61F0};

long battle_script_header(const CtScriptAction *a, uint8_t *selector)
{
    unsigned sel;
    switch (a->kind) {
    case CT_SCRIPT_PC_TECH:
        sel = ct_battle_bank_cd[0x45A6 + a->id * 7];
        break; /* C1/45BB */
    case CT_SCRIPT_PC_ITEM:
        if (a->id < 0xBC) {
            return -1;
        }
        sel = ct_battle_bank_cd[0x5C26 + (a->id - 0xBC) * 7];
        break;                /* C1/476F */
    case CT_SCRIPT_PC_ATTACK: /* C1/4340 */
        if (a->char_id >= 7) {
            return -1;
        }
        sel = ct_battle_bank_cd[(a->critical ? 0x400E : a->melee ? 0x4007 : 0x4000) + a->char_id];
        break;
    case CT_SCRIPT_ENEMY_ATTACK: /* C1/44AF */
        sel = ct_battle_bank_cd[(a->id ? 0x4F26 : 0x4926) + a->char_id * 6];
        break;
    case CT_SCRIPT_ENEMY_TECH:
        sel = ct_battle_bank_cd[0x5526 + a->id * 7];
        break; /* C1/4682 */
    case CT_SCRIPT_ADDED:
        if (selector) {
            *selector = ct_dream_animations[a->id].selector;
        }
        return (long)ct_dream_animations[a->id].header;
    default:
        return -1;
    }
    if (selector) {
        *selector = (uint8_t)sel;
    }
    if (a->kind >= CT_SCRIPT_ENEMY_ATTACK) {
        return 0x0D0000L | bank_load16(ct_battle_bank_cd,
                                       enemy_tables[a->kind - CT_SCRIPT_ENEMY_ATTACK] + sel * 2);
    }
    return 0x0E0000L | bank_load16(ct_battle_bank_cd, pc_tables[a->kind] + sel * 2);
}

/* An added action's record holds the values the SNES tables lead to. */
static void stage_added_config(CtBattleScript *s, const CtDreamAnimation *animation)
{
    s->sheets[0] = animation->sheets[0];
    s->sheets[1] = animation->sheets[1];
    s->frames_id = animation->frames;
    s->program_fx = animation->program;
    s->palette_word_lo = (uint8_t)animation->palette_word;
    s->palette_word_hi = (uint8_t)(animation->palette_word >> 8);
    s->anim_word_lo = (uint8_t)animation->animation_word;
    s->anim_word_hi = (uint8_t)(animation->animation_word >> 8);
}

/* C1/45BB / C1/4693 / C1/476F / C1/4497 / C1/432C: the effect's records. */
static void stage_config(CtBattleScript *s, const CtScriptAction *a)
{
    enum {
        TARGET_EFFECT = 0x88,
        PRIMARY_TARGET_EFFECT = 0x89,
        ORDINARY_TARGET_EFFECT = 0x8A,
        SPECIAL_TARGET = 7
    };

    unsigned cfg, t2, t3, p2, p3;
    if (a->kind == CT_SCRIPT_ADDED) {
        stage_added_config(s, ct_dream_animations + a->id);
        return;
    }
    switch (a->kind) {
    case CT_SCRIPT_PC_TECH:
        cfg = 0x45A6 + a->id * 7;
        t2 = 0x692C;
        t3 = 0x656E;
        break;
    case CT_SCRIPT_PC_ITEM:
        cfg = 0x5C26 + (a->id - 0xBC) * 7;
        t2 = 0x6C2C;
        t3 = 0x656E;
        break;
    case CT_SCRIPT_ENEMY_TECH:
        cfg = 0x5526 + a->id * 7;
        t2 = 0x6A2C;
        t3 = 0x666E;
        break;
    case CT_SCRIPT_ENEMY_ATTACK:
        cfg = (a->id ? 0x4F26 : 0x4926) + a->char_id * 6;
        t2 = 0x6A2C;
        t3 = 0x666E;
        break;
    default: /* the weapon's record, X = $A4E7 * 15 */
        cfg = (a->critical ? 0x401F : a->melee ? 0x401A : 0x4015) + a->weapon * 15 - 1;
        t2 = 0x686E;
        t3 = 0x64B0;
        break;
    }
    s->sheets[0] = ct_battle_bank_cd[(cfg + 1) & 0xFFFF];
    s->sheets[1] = ct_battle_bank_cd[(cfg + 2) & 0xFFFF];
    s->frames_id = ct_battle_bank_cd[(cfg + 3) & 0xFFFF];
    p2 = ct_battle_bank_cd[(cfg + 4) & 0xFFFF];
    p3 = ct_battle_bank_cd[(cfg + 5) & 0xFFFF];
    s->program_fx = a->kind == CT_SCRIPT_PC_ATTACK || a->kind == CT_SCRIPT_ENEMY_ATTACK
                        ? 0xFF
                        : ct_battle_bank_cd[(cfg + 6) & 0xFFFF];
    /* CD:0EBD selects the effect before loading its program and graphics. */
    if (s->program_fx == TARGET_EFFECT && a->targets[1] != SPECIAL_TARGET) {
        s->program_fx = (uint8_t)(a->targets[0] == SPECIAL_TARGET ? PRIMARY_TARGET_EFFECT
                                                                  : ORDINARY_TARGET_EFFECT);
    }
    s->palette_word_lo = ct_battle_bank_cd[(t2 + p2 * 2) & 0xFFFF];
    s->palette_word_hi = ct_battle_bank_cd[(t2 + p2 * 2 + 1) & 0xFFFF];
    s->anim_word_lo = ct_battle_bank_cd[(t3 + p3 * 2) & 0xFFFF];
    s->anim_word_hi = ct_battle_bank_cd[(t3 + p3 * 2 + 1) & 0xFFFF];
}

/* The packet for D1 table `table`, entry `index`, or 0xFF. The extractor writes
   the packets sorted by (table, entry), each once, so this bisects. */
static uint8_t fx_packet_find(unsigned table, unsigned index)
{
    unsigned lo = 0, hi = ct_battle_fx_packet_count, key = table << 16 | index;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        const CtBattleFxPacket *p = ct_battle_fx_packets + mid;
        unsigned at = (unsigned)p->table << 16 | p->index;
        if (at == key) {
            return (uint8_t)mid;
        }
        if (at < key) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return 0xFF;
}

__attribute__((optimize("O2"))) int
battle_script_begin(CtBattleScript *s, const CtScriptAction *a,
                    const CtScriptCombatant units[CT_SCRIPT_UNITS])
{
    enum { ALWAYS_LOAD_TECH = 0x37, NO_EFFECT = 0xFF };

    long hdr;
    unsigned mask, tp, t, i, n = 0, loaded = 0;
    uint8_t sel = 0;
    platform_fill32(0, s, sizeof(*s) / sizeof(uint32_t));
    hdr = battle_script_header(a, &sel);
    if (hdr < 0 || a->actor >= CT_SCRIPT_UNITS) {
        return 0;
    }
    s->selector = sel;
    s->kind = a->kind;
    s->weapon = a->weapon;
    s->hop90 = 6;
    for (i = 0; i < CT_SCRIPT_UNITS; i++) {
        CtScriptUnit *u = s->unit + i;
        const CtScriptCombatant *c = units + i;
        u->sprite = c->sprite;
        u->present = c->present;
        u->x = c->x;
        u->y = c->y;
        u->facing = c->facing;
        u->cursor_x = c->cursor_x;
        u->cursor_y = c->cursor_y;
        u->pose = -1;
        /* CC:E3FC seeds $99B5/$9F3B from the battle attribute. */
        u->priority = (uint8_t)(OBJECT_ATTR_BASE | (a->battle_flags & OBJECT_ATTR_RAISE));
        /* CC/E3DE: a PC moves 2 a step; an enemy by E4:F609 (CC/EBCC). */
        unit_motion_defaults(u);
        u->divider = 1;
    }
    for (t = 0; t < CT_SCRIPT_TRACKS; t++) {
        CtScriptTrack *k = s->track + t;
        s->role[t] = NONE;
        k->speed = 1;
        k->rate = 1;
        k->div = 1;
        k->acc_x = k->acc_y = 0x80;
        k->mv90 = -1;
    }
    s->object_attr = (uint8_t)(OBJECT_ATTR_BASE | (a->battle_flags & OBJECT_ATTR_RAISE));
    for (i = 0; i < CT_SCRIPT_OBJECTS; i++) {
        CtScriptObject *o = s->object + i;
        o->link = o->attach = 0xFF;
        o->attr = s->object_attr;
        o->rate = o->divider = o->speed = 1;
    }
    /* CC/F156: roles. A party actor's missing co-actors become the other
       two seats (CC:FBC8). */
    s->role[0] = (int8_t)a->actor;
    for (i = 1; i <= 2; i++) {
        unsigned v = a->co_actor[i - 1];
        if ((v & 0x80) && a->actor < 3) {
            v = ct_battle_bank_cc[0xFBC8 + a->actor * 2 + i - 1];
        }
        s->role[i] = (int8_t)(v < CT_SCRIPT_UNITS && units[v].present ? (int)v : NONE);
    }
    s->role[3] = (int8_t)(a->targets[0] < CT_SCRIPT_UNITS ? a->targets[0] : NONE);
    memset(s->list, LIST_END, sizeof(s->list));
    for (i = 1; i < CT_SCRIPT_UNITS && a->targets[i] < CT_SCRIPT_UNITS; i++) {
        s->list[n++] = a->targets[i];
        if (3 + i < 8) {
            s->role[3 + i] = (int8_t)a->targets[i];
        }
    }
    for (i = 0; i < CT_SCRIPT_UNITS; i++) {
        s->unit[i].lit = i < PARTY_UNITS;
    }
    for (i = 0; i < 3; i++) {
        if (s->role[i] >= 0) {
            s->home_x[i] = s->unit[s->role[i]].x;
            s->home_y[i] = s->unit[s->role[i]].y;
        }
    }
    /* CC/F156 fixes these roles and targets for the whole action. */
    s->owned_units = CT_SCRIPT_OWNERS_VALID;
    for (i = 0; i < 8; i++) {
        if (s->role[i] >= 0 && s->role[i] < CT_SCRIPT_UNITS) {
            s->owned_units |= (uint16_t)(1u << s->role[i]);
        }
    }
    for (i = 0; i < CT_SCRIPT_UNITS && s->list[i] != LIST_END; i++) {
        if (s->list[i] < CT_SCRIPT_UNITS) {
            s->owned_units |= (uint16_t)(1u << s->list[i]);
        }
    }
    stage_config(s, a);
    /* C1/486A's frame table: D1:0000 for a weapon, D1:0060 otherwise. */
    s->fx_table = (uint8_t)(a->kind == CT_SCRIPT_PC_ATTACK ? 0x00
                            : a->kind == CT_SCRIPT_ADDED   ? ct_dream_animations[a->id].frame_table
                                                           : 0x60);
    s->fx_packet = fx_packet_find(s->fx_table, s->frames_id);
    /* C1:4844-4857 skips CD:0018 for $AE94 != 0, except tech $37.
       The configured $987C remains intact when its program is skipped. */
    {
        unsigned effect = s->program_fx;

        int always = a->id == ALWAYS_LOAD_TECH && a->kind != CT_SCRIPT_ADDED;
        if (a->alternate && !always && !a->retain_miss_effect) {
            effect = NO_EFFECT;
        }
        battle_program_load(&s->program, effect);
    }
    s->program.arena_kind = a->arena_kind;
    if (a->arena_effect_flags & 1) {
        s->program.display_mask = 0xfd; /* D1:F337 */
    }
    /* C1/4459: word 0's tracks; with $A0B3 set, word 1's, whose pointers
       follow word 0's. */
    mask = (unsigned)rom((uint32_t)hdr) << 8 | rom((uint32_t)hdr + 1);
    tp = (unsigned)hdr + 4;
    if (a->alternate) {
        for (t = 0; t < CT_SCRIPT_TRACKS; t++) {
            if (mask & (0x8000u >> t)) {
                tp += 2;
            }
        }
        mask = (unsigned)rom((uint32_t)hdr + 2) << 8 | rom((uint32_t)hdr + 3);
    }
    for (t = 0; t < CT_SCRIPT_TRACKS; t++) {
        if (mask & (0x8000u >> t)) {
            s->track[t].ip = (uint32_t)(hdr & 0xFF0000) | rom(tp) | rom(tp + 1) << 8;
            tp += 2;
            s->track[t].live = 1;
            ++loaded;
        }
    }
    s->on = loaded > 0;
    s->lead = (uint8_t)((s->program.fx == NO_EFFECT ? CT_SCRIPT_LEAD
                                                    : CT_SCRIPT_LEAD + CT_SCRIPT_PROGRAM_LEAD) +
                        (a->kind >= CT_SCRIPT_ENEMY_ATTACK ? CT_SCRIPT_ENEMY_LEAD : 0));
    /* CD:0E9D/0EFD: the arena's wait and the uploads, for a BG3 program. */
    if (s->program.bg3) {
        s->lead += (uint8_t)(CT_SCRIPT_BG3_UPLOAD - CT_SCRIPT_PROGRAM_LEAD +
                             ((a->arena_effect_flags & 1)   ? 31
                              : (a->arena_effect_flags & 4) ? 15
                                                            : 0));
    }
    return s->on;
}

/* -------------------------------------------------------- the tracks --- */
static void flash_set(CtBattleScript *s, int t, unsigned on) /* C1/5DDC / C1/5E8B */
{
    int i;
    if (on) {
        s->glow_turn = s->body_turn = 0; /* the row is loaded afresh */
    }
    for (i = t < 4 ? t : 4; i < CT_SCRIPT_TRACKS; i++) {
        int c = role(s, i);
        if (c < 0) {
            break;
        }
        s->unit[c].flash = (uint8_t)on;
        s->unit[c].lit = on || c < PARTY_UNITS; /* palette 4, or $9888's own again */
        if (t < 4) {
            break;
        }
    }
}

static void sound(CtBattleScript *s, unsigned command, unsigned id, unsigned pan)
{
    if (s->sound_count < CT_SCRIPT_SOUNDS) {
        CtScriptSound *q = s->sound + s->sound_count++;
        q->command = (uint8_t)command;
        q->id = (uint8_t)id;
        q->pan = (uint8_t)pan;
    }
}

void battle_script_program_sound(CtBattleScript *s)
{
    enum { PLAY_PANNED = 0x18 };

    if (s->program.sound) {
        s->program.sound = 0;
        battle_script_sound(s, PLAY_PANNED, s->program.sound_id, s->program.sound_pan);
    }
}

void battle_script_sound(CtBattleScript *s, unsigned command, unsigned id, unsigned pan)
{
    sound(s, command, id, pan);
}

/* C1/4A71: the cell route to the goal. CC/F110 copies the arena cells
   ($7BFD) and blocks every unit's foot cell; the walker's cell gets 20 and
   the goal's FF (one row up when they share a cell). A breadth-first flood
   numbers free cells 1, 2, ... (up, down, left, right; 31 levels at most)
   and finishes the level that touches the goal. The walker's cell is then
   cleared and the route marked E0 back from the goal through each lower
   number down to 0, trying up, down and left and taking right unchecked.
   Returns 0 when no route exists.

   The route cells are one static grid and the flood keeps one queue: a cell
   is numbered once, so the queue never holds more than the grid's cells, and
   a level is the run of entries the level before it added. The application
   stack is 1,536 bytes below the IWRAM code banks (startup.s), and a walk
   starts five calls deep; three grids and two frontiers on it reached into
   the loaded bank. */
enum { WALK_CELLS = 256, WALK_LEVELS = 0x1F };

static uint8_t walk_grid[WALK_CELLS];

static int walk_route(const CtScriptWalk *w)
{
    static const int8_t step[4] = {-16, 16, -1, 1};
    uint8_t queue[WALK_CELLS], *g = walk_grid;
    unsigned i, d, first = 0, last = 1, tail = 1, level, found = 0, cell, c = 0;
    int want;
    for (i = 0; i < WALK_CELLS; i++) {
        g[i] = g_battle_grid[i];
    }
    for (i = 0; i < CT_SCRIPT_UNITS; i++) {
        if (w->unit_cell[i] != 0xFF) {
            g[w->unit_cell[i]] = 0x40;
        }
    }
    g[w->start] = 0x20;
    g[w->goal] = 0xFF;
    queue[0] = w->start;
    for (level = 1; level < WALK_LEVELS; level++) {
        for (i = first; i < last; i++) {
            for (d = 0; d < 4; d++) {
                c = (queue[i] + (unsigned)(int)step[d]) & 255;
                if (!g[c]) {
                    g[c] = (uint8_t)level;
                    queue[tail++] = (uint8_t)c;
                } else if (g[c] == 0xFF) {
                    found = 1;
                }
            }
        }
        if (found) {
            break;
        }
        first = last;
        last = tail;
    }
    if (!found) {
        return 0;
    }
    g[w->start] = 0;
    for (cell = w->goal, want = (int)level - 1; want >= 0; want--) {
        for (d = 0; d < 3; d++) {
            c = (cell + (unsigned)(int)step[d]) & 255;
            if (g[c] == want) {
                break;
            }
        }
        if (d == 3) {
            c = (cell + 1) & 255;
        }
        g[c] |= 0xE0;
        cell = c;
    }
    return 1;
}

/* The cell at a CC:F454 / CC:F475 table offset from `cell`. */
static unsigned walk_cell(unsigned cell, unsigned table)
{
    return (cell + (unsigned)(int)(int8_t)ct_battle_bank_cc[table]) & 255;
}

/* C1/54C1: the next step from the walker's cell. The first route cell
   around it (up, down, left, else right; never back the way it came) sets
   the heading. The walk ends when the goal is that cell, two ahead or one
   of the two cells diagonally ahead (CC:F454). With the route going on two
   ahead it steps straight; otherwise it cuts to the diagonal cell the route
   turns into, on a curve when the cell beside it (CC:F475) is taken. Sets
   the step code (heading * 8 + kind) and returns 0 at the end. */
static int walk_step(CtScriptWalk *w)
{
    static const int8_t step[4] = {-16, 16, -1, 1};
    const uint8_t *g = walk_grid;
    unsigned d, code, one, ahead;
    for (d = 0; d < 3; d++) {
        if (w->from != d && (g[(w->cell + (unsigned)(int)step[d]) & 255] & 0xE0) == 0xE0) {
            break;
        }
    }
    one = (w->cell + (unsigned)(int)step[d]) & 255;
    code = d * 8;
    ahead = walk_cell(w->cell, 0xF454 + code);
    if (g[one] == 0xFF || g[ahead] == 0xFF) {
        return 0;
    }
    if ((g[ahead] & 0xE0) == 0xE0) {
        w->cell = (uint8_t)one;
    } else {
        unsigned side = 0xF475;
        ahead = walk_cell(w->cell, 0xF455 + code);
        if (g[ahead] == 0xFF) {
            return 0;
        }
        if ((g[ahead] & 0xE0) != 0xE0) {
            ahead = walk_cell(w->cell, 0xF456 + code);
            side = 0xF476;
            if (g[ahead] == 0xFF) {
                return 0;
            }
        }
        code += (g[walk_cell(w->cell, side + code)] & 0xE0) ? (side == 0xF475 ? 3u : 4u)
                                                            : (side == 0xF475 ? 1u : 2u);
        w->cell = (uint8_t)ahead;
    }
    w->code = (uint8_t)code;
    w->from = ct_battle_bank_cc[0xF414 + code];
    w->frame = 0;
    return 1;
}

static unsigned foot_cell(int x, int y)
{
    return (unsigned)((y & 0xF0) | ((x & 255) >> 4));
}

/* Takes a walker slot for track t and snapshots the route's inputs. */
static CtScriptWalk *walk_begin(CtBattleScript *s, int t, int c, int gx, int gy)
{
    unsigned i;
    CtScriptWalk *w = 0;
    for (i = 0; i < CT_SCRIPT_WALKERS && !w; i++) {
        if (!s->walk[i].on) {
            w = s->walk + i;
            s->track[t].walk_slot = (uint8_t)(i + 1);
        }
    }
    if (!w) {
        return 0;
    }
    w->on = 1;
    w->start = w->cell = (uint8_t)foot_cell(s->unit[c].x, s->unit[c].y);
    w->from = 0xFF;
    w->goal = (uint8_t)foot_cell(gx, gy);
    if (w->goal == w->start) {
        w->goal = (uint8_t)((w->goal - 0x10) & 255);
    }
    for (i = 0; i < CT_SCRIPT_UNITS; i++) {
        w->unit_cell[i] =
            (uint8_t)(s->unit[i].present ? foot_cell(s->unit[i].x, s->unit[i].y) : 0xFF);
    }
    return w;
}

static void walk_end(CtBattleScript *s, int t)
{
    CtScriptTrack *k = s->track + t;
    if (k->walk_slot) {
        s->walk[k->walk_slot - 1].on = 0;
    }
    k->walk_slot = 0;
}

/* Arms the walker's next 8-frame step (CF/EC78); 0 when the walk is over. */
static int walk_next(CtBattleScript *s, int t, int c)
{
    CtScriptTrack *k = s->track + t;
    CtScriptWalk *w;
    if (!k->walk_slot) {
        return 0;
    }
    w = s->walk + k->walk_slot - 1;
    if (!walk_route(w) || !walk_step(w)) {
        return 0;
    }
    set_facing(s, c, ct_battle_bank_cc[0xF434 + w->code]);
    k->mv_n = 8;
    k->mv_done = 0;
    k->div = 1;
    k->rate = 1;
    k->speed = 2;
    return 1;
}

#include "battle_script_ops.inc"

__attribute__((optimize("O2"))) unsigned battle_script_tick(CtBattleScript *s)
{
    int t, any = 0, b;
    if (!s->on) {
        return 0;
    }
    if (s->lead) {
        --s->lead;
        /* The tracks read the table only once the lead is over: its 10,000 cycles stay out
           of the frame that resolves the action's damage and draws its name. */
        if (s->lead == ANIM_TABLE_LEAD) {
            anim_table_load(s);
        }
        return 0;
    }
    if (s->tail) {
        if (--s->tail) {
            return 0;
        }
        s->on = 0;
        return CT_SCRIPT_END;
    }
    s->events = 0;
    ++s->frames;
    { /* CD/09AF's service: the programs, the colour records, the shake */
        for (b = 0; b < 3; b++) {
            s->program.pc_feet[b * 2] = s->unit[b].x;
            s->program.pc_feet[b * 2 + 1] = s->unit[b].y;
        }
        s->program.first_enemy_y = s->unit[3].y;
        if (battle_script_point_map) {
            battle_program_frame_mapped(&s->program, s->store, s->store + 0x20,
                                        battle_script_point_map);
        } else {
            battle_program_frame(&s->program, s->store, s->store + 0x20);
        }
        int flash_level = battle_program_flash_level(&s->program);
        if (flash_level >= 0) {
            s->glow_turn = (uint8_t)(CT_TINT_FLASH_RAMP + flash_level / 2);
        }
        if (s->program.staged_mode & CT_PROGRAM_PALETTE_SWAP) {
            s->program.staged_mode &= (uint8_t)~CT_PROGRAM_PALETTE_SWAP;
            s->events |= CT_SCRIPT_PALETTE_SWAP;
        }
        if (s->program.staged_mode & CT_PROGRAM_MATH_SWAP) {
            s->program.staged_mode &= (uint8_t)~CT_PROGRAM_MATH_SWAP;
            for (b = 0; b < CT_SCRIPT_UNITS; b++) {
                s->unit[b].lit ^= 1;
            }
        }
        battle_script_program_sound(s);
    }
    units_mover(s);
    objects_mover(s);
    tracks_mover(s);
    if (s->popup) {
        --s->popup;
    }
    /* Trail records (CF/ED18). */
    for (t = 0; t < CT_SCRIPT_UNITS; t++) {
        CtScriptUnit *u = s->unit + t;
        int j;
        if (!u->trail_on || --u->trail_rec_left) {
            continue;
        }
        u->trail_rec_left = u->trail_rec ? u->trail_rec : 1;
        for (j = 3; j > 0; j--) {
            u->trail_x[j] = u->trail_x[j - 1];
            u->trail_y[j] = u->trail_y[j - 1];
        }
        u->trail_x[0] = (uint8_t)(u->x + u->ox);
        u->trail_y[0] = (uint8_t)(u->y + u->oy);
    }
    s->hop90 = 6;
    pose_tick(s, s->program.pose_gate);
    objects_service(s);
    palette_cycles(s);
    glow_tick(s);
    for (b = 0; b < 6; b++) {
        int gx, gy;
        if (s->bound[b] && resolve(s, -1, s->bound[b] - 1, &gx, &gy)) {
            POINT_X(s, b) = (uint8_t)gx;
            POINT_Y(s, b) = (uint8_t)gy;
        }
    }
    for (t = 0; t < CT_SCRIPT_TRACKS; t++) {
        CtScriptTrack *k = s->track + t;
        int guard;
        if (!k->live || (t >= 5 && t <= 7) || (t == 4 && s->list[0] == LIST_END)) {
            continue;
        }
        if (t >= 8 && s->show) {
            continue;
        }
        if (k->pause) {
            --k->pause;
            continue;
        }
        if (k->mv_on || k->mv_n > 0 || k->mv_ticked) {
            if (k->mv90 >= 0) {
                s->hop90 = (uint8_t)k->mv90;
            }
            if (k->walk_on) {
                goto ops;
            }
            if (k->mv_on && k->mv_done) {
                k->mv_on = 0;
                k->ip += k->park_len;
                k->park_len = 0;
            }
            continue;
        }
        if (k->fwd_on) {
            if (k->fwd_op != 0xA8 ? forward_revisit(s, t) : !k->fwd_done) {
                continue;
            }
            k->fwd_n = 0;
            k->fwd_on = 0;
            if (t >= 8) {
                s->object[t - 8].moving = 0;
            }
            k->ip += k->park_len;
            k->park_len = 0;
            continue;
        }
    ops:
        for (guard = 0; guard < 64; guard++) {
            uint32_t ip = k->ip;
            unsigned op = rom(ip), info = ct_battle_script_ops[op], len, cls = info >> 5 & 3;
            int free_op, adv;
            if (cls == 2 && s->show) {
                break;
            }
            if (cls) {
                k->live = 0;
                /* C1/40D3: when op 01 ends the action the engine stops the
                   effect voices (command 18, effect FF), so a looping effect
                   sound does not outlast its animation. */
                if (cls == 2) {
                    s->events |= CT_SCRIPT_END;
                    sound(s, 0x18, 0xFF, 0x80);
                }
                break;
            }
            len = op == 0x80 ? 1 + (rom(ip + 1) & 15u) : op == 0x1F ? 1 : info & 15;
            if (!len) {
                k->live = 0;
                s->faulted = 1;
                s->fault_op = (uint8_t)op;
                s->events |= CT_SCRIPT_FAULT;
                break;
            }
            free_op = info >> 4 & 1;
            adv = run_op(s, t, ip, op, len, &free_op);
            if (k->walk_on && !adv && k->ip == ip) {
                free_op = 0;
            }
            if (adv) {
                k->ip = ip + (uint32_t)adv;
            }
            if (!k->live || !free_op) {
                break;
            }
        }
    }
    objects_follow(s);
    for (t = 0; t < CT_SCRIPT_TRACKS; t++) {
        if (s->track[t].live && !(t >= 5 && t <= 7) && !(t == 4 && s->list[0] == LIST_END)) {
            any = 1;
            break;
        }
    }
    if (!any) {
        s->events |= CT_SCRIPT_END;
    }
    if (s->events & CT_SCRIPT_END) {
        s->events &= ~CT_SCRIPT_END;
        s->tail = s->kind >= CT_SCRIPT_ENEMY_ATTACK ? CT_SCRIPT_ENEMY_TAIL : CT_SCRIPT_TAIL;
    }
    return s->events;
}

int battle_script_owns(const CtBattleScript *s, unsigned c)
{
    unsigned t;
    if (!s->on) {
        return 0;
    }
    if (c < CT_SCRIPT_UNITS && (s->owned_units & CT_SCRIPT_OWNERS_VALID)) {
        return (s->owned_units >> c) & 1;
    }
    for (t = 0; t < 8; t++) {
        if (s->role[t] == (int8_t)c) {
            return 1;
        }
    }
    for (t = 0; t < CT_SCRIPT_UNITS && s->list[t] != LIST_END; t++) {
        if (s->list[t] == c) {
            return 1;
        }
    }
    return 0;
}
