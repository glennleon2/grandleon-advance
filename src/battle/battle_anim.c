/* Original pose / mover laws from BelthasarProject 9dcdf626 battle.c (MIT).
   Native compact choreography: no emulated WRAM or software sprite renderer. */
#include "battle_anim.h"
#include "battle_data.h"
#include "dream_battle.h"
#include "battle_animation_assets.h"
#include <string.h>
#include "battle_foot.inc"

int battle_anim_entry(uint16_t sprite, uint16_t window, uint8_t entry, uint8_t facing,
                      uint8_t *dwell, int idle)
{
    unsigned animation, pa, pb, stride, at, bt, pose, ticks;
    const uint8_t *record = battle_enemy_record(sprite);
    const CtDreamPoseBank *added;
    if (dwell) {
        *dwell = 0;
    }
    if (facing > 3 || window > 1023) {
        return -1;
    }
    if (sprite < 7) {
        animation = sprite;
    } else if (record) {
        animation = record[3];
    } else {
        return -1;
    }
    if ((added = dream_pose_bank(animation)) != 0) {
        bt = window + entry;
        if (bt >= added->stride) {
            return -1;
        }
        pose = added->poses[facing * added->stride + bt];
        ticks = added->dwells[bt];
    } else {
        pa = ct_battle_u16(&ct_battle_e4(0x2600 + animation * 2));
        pb = ct_battle_u16(&ct_battle_e4(0x2800 + animation * 2));
        stride = ((ct_battle_u16(&ct_battle_e4(0x2600 + (animation + 1) * 2)) - pa) & 65535) / 4;
        at = pa + facing * stride + window + entry;
        bt = pb + window + entry;
        if (at >= 65536 || bt >= 65536) {
            return -1;
        }
        pose = ct_battle_e4(at);
        ticks = ct_battle_e4(bt);
    }
    if (idle && sprite >= 256) {
        ticks = ct_battle_bank_cc[0xFBCE + ticks];
    }
    if (dwell) {
        *dwell = (uint8_t)ticks;
    }
    return pose == 255 ? -1 : (int)pose;
}

void battle_anim_pose_begin(CtBattlePose *p, EventActor *a, uint16_t window, uint8_t mode)
{
    p->window = window;
    p->cursor = 255;
    p->dwell = 0;
    p->mode = mode;
    p->gap = 0;
    a->moving = 0;
}

static int pose_tick(CtBattlePose *p, EventActor *a, int idle)
{
    int pose;
    uint8_t dwell;
    if (!p->mode) {
        return 1;
    }
    if (idle && a->sprite >= 256) {
        /* C1:3409 counts enemy GROUP VISITS, not rendered frames. Native
           OBJ uploads need no arbitration; preserve its nominal ten-frame
           visit instead of running the CC:FBCE dwell ten times too fast. */
        if (p->gap && --p->gap) {
            return 0;
        }
        if (p->dwell && --p->dwell) {
            p->gap = 10;
            return 0;
        }
    } else {
        if (p->gap) {
            --p->gap;
        }
        if (p->dwell) {
            --p->dwell;
        }
    }
    if (p->dwell || p->gap) {
        return 0;
    }
    ++p->cursor;
    if (idle && a->sprite >= 256 && p->cursor >= 4) {
        p->cursor = 0;
    }
    pose = battle_anim_entry(a->sprite, p->window, p->cursor, a->facing & 3, &dwell, idle);
    if (pose < 0 || !dwell) {
        if (p->mode != CT_POSE_LOOP) {
            p->mode = CT_POSE_OFF;
            return 1;
        }
        p->cursor = 0;
        pose = battle_anim_entry(a->sprite, p->window, 0, a->facing & 3, &dwell, idle);
        if (pose < 0 || !dwell) {
            p->mode = CT_POSE_OFF;
            return 1;
        }
    }
    a->animation = (uint8_t)pose;
    a->animation_mode = 3;
    a->animation_tick = 0;
    p->dwell = dwell;
    p->gap = 2;
    if (idle && a->sprite >= 256) {
        uint8_t next_dwell;
        unsigned next = p->cursor + 1;
        /* C1:3462 advances cursor BEFORE C1:3489 reloads the timer: pose[c]
           is held for dwell[c+1] visits. Idle windows wrap at four entries. */
        if (next >= 4 ||
            battle_anim_entry(a->sprite, p->window, (uint8_t)next, a->facing & 3, &next_dwell, 1) <
                0 ||
            !next_dwell) {
            next = 0;
        }
        battle_anim_entry(a->sprite, p->window, (uint8_t)next, a->facing & 3, &next_dwell, 1);
        p->dwell = next_dwell;
        p->gap = 10;
    }
    if (p->mode == CT_POSE_HOLD) {
        p->mode = CT_POSE_OFF;
        return 1;
    }
    return 0;
}

int battle_anim_pose_tick(CtBattlePose *p, EventActor *a)
{
    return pose_tick(p, a, 0);
}

int battle_anim_idle_tick(CtBattlePose *p, EventActor *a)
{
    return pose_tick(p, a, 1);
}

static void position(EventActor *a, int x, int y, int draw_y)
{
    a->x = (int16_t)x;
    a->y = (int16_t)(y + draw_y);
    a->fixed_x = x * 16;
    a->fixed_y = y * 16; /* integer part y, as battle.c's position() */
}

static unsigned absolute(int x)
{
    return (unsigned)(x < 0 ? -x : x);
}

uint8_t battle_anim_facing(int x, int y)
{
    int dx = -x, dy = -y;
    unsigned ax = absolute(dx) & 255, ay = absolute(dy) & 255;
    unsigned angle = event_mover_table[(((ay & 248) << 2) + (ax >> 3)) & 1023];
    if (dx < 0) {
        if (dy >= 0) {
            angle = (0u - angle) & 255;
        }
    } else {
        angle = dy < 0 ? (128 - angle) & 255 : (128 + angle) & 255;
    }
    return event_mover_table[0x400 + angle] & 3;
}

#define face battle_anim_facing

static void window(CtBattleAnim *s, EventActor *a, unsigned win, unsigned entry, unsigned mode)
{
    battle_anim_pose_begin(&s->pose, a, (uint16_t)win, (uint8_t)mode);
    s->pose.cursor = (uint8_t)(entry - 1);
    battle_anim_pose_tick(&s->pose, a);
}

/* C1:65BA unit vector, C1:630C truncated count, CF:F04E 8.8 accumulators.
   The source's subsequent 1B snap, rather than this mover, fixes the residue. */
static void slide_begin(CtBattleAnim *s, EventActor *a, int gx, int gy, unsigned speed, unsigned mm)
{
    int dx = gx - a->x, dy = gy - (int)((a->fixed_y + 1) / 16); /* use ground foot */
    unsigned ax = absolute(dx), ay = absolute(dy), dom = ax >= ay ? ax : ay;
    int ux = ax >= ay ? 256 : (int)((ax << 8) / ay);
    int uy = ax >= ay ? (ax ? (int)((ay << 8) / ax) : 0) : 256;
    if (dx < 0) {
        ux = -ux;
    }
    if (dy < 0) {
        uy = -uy;
    }
    s->base_x = a->x;
    s->base_y = (int16_t)((a->fixed_y + 1) / 16);
    s->accum_x = s->accum_y = 0;
    s->step_x = (int16_t)(ux * (int)speed);
    s->step_y = (int16_t)(uy * (int)speed);
    s->steps = (uint8_t)(dom / speed);
    s->speed = (uint8_t)speed;
    s->hop_mode = (uint8_t)mm;
    s->hop_initial = mm == 2 ? 0x7FFF : 0xFFFF;
    s->hop_velocity = s->hop_initial;
    s->hop_height = 0;
    s->hop_falling = 0;
    s->hop_decrement = (uint16_t)((dom >> 1) ? s->hop_initial / (dom >> 1) : 0xFFFF);
    s->draw_y = 0;
    if (dom) {
        a->facing = face(dx, dy);
    }
}

static int slide_tick(CtBattleAnim *s, EventActor *a)
{
    unsigned k;
    int y, off;
    if (!s->steps) {
        return 1;
    }
    s->accum_x = (uint16_t)(s->accum_x + s->step_x);
    s->accum_y = (uint16_t)(s->accum_y + s->step_y);
    for (k = 0; k < s->speed; k++) {
        if (!s->hop_falling) {
            if (s->hop_velocity < s->hop_decrement) {
                s->hop_velocity = 0;
                s->hop_falling = 1;
            } else {
                s->hop_velocity = (uint16_t)(s->hop_velocity - s->hop_decrement);
            }
        } else {
            unsigned v = s->hop_velocity + s->hop_decrement;
            if (v > 65535) {
                s->hop_velocity = s->hop_initial;
                s->hop_falling = 0;
            } else {
                s->hop_velocity = (uint16_t)v;
            }
        }
        if (s->hop_falling) {
            s->hop_height -= s->hop_velocity;
        } else {
            s->hop_height += s->hop_velocity;
        }
    }
    off = (int)((s->hop_height >> 16) & 255);
    if (!s->hop_mode) {
        off *= 2;
    }
    /* 9B ($8F = 1) arcs the hop the other way; 11 has no hop. */
    s->draw_y = (int8_t)(s->hop_down == 2 ? 0 : s->hop_down ? off : -off);
    if (!--s->steps) {
        s->draw_y = 0;
    }
    y = s->base_y + ((int16_t)s->accum_y >> 8);
    position(a, s->base_x + ((int16_t)s->accum_x >> 8), y, s->draw_y);
    return !s->steps;
}

static unsigned dwell_sum(uint16_t sprite, unsigned win)
{
    unsigned n, total = 0;
    uint8_t d;
    for (n = 0; n < 16; n++) {
        if (battle_anim_entry(sprite, (uint16_t)win, (uint8_t)n, 0, &d, 0) < 0 || !d) {
            break;
        }
        total += d;
    }
    return total;
}

int battle_anim_begin(CtBattleAnim *s, EventActor *a, const EventActor *t, uint8_t kind,
                      uint8_t argument, uint8_t critical)
{
    memset(s, 0, sizeof(*s));
    if (!((kind == CT_ANIM_PC_ATTACK && a->sprite <= 1) ||
          (kind == CT_ANIM_ENEMY_ATTACK && a->sprite == 268 && argument <= 1) ||
          (kind == CT_ANIM_ENEMY_TECH && a->sprite == 268 && argument == 7) ||
          (kind == CT_ANIM_ENEMY_TECH && a->sprite == 256 + CT_BATTLE_ENEMY_GATO &&
           argument == 0x10) ||
          (kind == CT_ANIM_PC_TECH && a->sprite == 0 && argument == 1))) {
        return 0;
    }
    s->kind = kind;
    s->argument = argument;
    s->critical = critical;
    s->home_x = a->x;
    s->home_y = (int16_t)((a->fixed_y + 1) / 16);
    /* Scene actors initialize both coordinate forms. Host unit fixtures may
       initialize only integer feet, for which y remains the authoritative one. */
    if (!a->fixed_y) {
        s->home_y = a->y;
    }
    if (kind == CT_ANIM_ENEMY_TECH && argument == 0x10) {
        /* CD:9EDA's main and five effect tracks retain the caster's ground
           point.72:0D faces the live primary victim only at the cast beat;
           it is not a request to walk over or restore the old facing. */
        s->goal_x = t->x;
        s->goal_y = t->y;
        s->home_facing = a->facing;
        s->strike_facing = face(t->x - a->x, t->y - a->y);
        s->active = 1;
        s->limit = 309;
        return 1;
    }
    if (kind == CT_ANIM_PC_TECH) {
        /* Cyclone hops onto the primary victim's live foot (98 02 03). */
        s->goal_x = t->x;
        s->goal_y = (int16_t)(t->fixed_y ? (t->fixed_y + 1) / 16 : t->y);
        s->home_facing = a->facing;
        s->active = 1;
        s->strike_facing = face(t->x - a->x, s->goal_y - s->home_y);
        return 1;
    }
    s->goal_x = t->x + (a->x < t->x ? -16 : 16);
    s->goal_y = t->y;
    s->home_facing = a->facing;
    s->active = 1;
    if (kind == CT_ANIM_PC_ATTACK && a->sprite == 1) {
        int dx = t->x - a->x, dy = t->y - a->y;
        /* C1:49FF/2AE3 uses the live foot distance,40 squared inclusive.
           Marle's close normal engages then strikes with the stock; her
           critical always selects the ranged script CD:400E[1]=0F. */
        s->crossbow = (uint8_t)((critical || dx * dx + dy * dy > 0x640) ? 1 : 2);
        s->goal_x = t->x;
        s->goal_y = t->y - 16;
        const uint8_t *rec = battle_enemy_record(t->sprite);
        if (rec) {
            s->goal_x = (int16_t)(t->x + (int8_t)rec[5]);
            s->goal_y = (int16_t)(t->y + (int8_t)rec[6]);
        }
        if (s->crossbow == 2) {
            int cx = a->x >> 4, cy = s->home_y >> 4, tx = t->x >> 4, ty = t->y >> 4;
            s->base_x = t->x;
            s->base_y = t->y;
            s->goal_x = s->home_x;
            s->goal_y = s->home_y;
            /* The engage script walks arena CELLS, stopping one cell away.
               Retain the other axis and the formation's sub-cell offset;
               pulling Y directly onto the victim's foot cuts diagonally
               through its occupied cell and changes the stock-strike face. */
            while (cx < tx - 1) {
                s->goal_x += 16;
                ++cx;
            }
            while (cx > tx + 1) {
                s->goal_x -= 16;
                --cx;
            }
            while (cy < ty - 1) {
                s->goal_y += 16;
                ++cy;
            }
            while (cy > ty + 1) {
                s->goal_y -= 16;
                --cy;
            }
        }
        s->limit = (uint16_t)(s->crossbow == 2 ? 125 : critical ? 146 : 137);
    } else {
        s->limit = (uint16_t)(30 + dwell_sum(t->sprite, CT_BATTLE_HURT) + 58 + 5);
    }
    a->facing = s->strike_facing = face(t->x - a->x, t->y - a->y);
    position(a, s->home_x, s->home_y, 0);
    window(s, a, CT_BATTLE_IDLE, 0, CT_POSE_LOOP);
    return 1;
}

static unsigned marle_tick(CtBattleAnim *s, EventActor *a)
{
    unsigned f = s->frame, result = 0;
    if (s->crossbow == 2) {
        /* CE:0486 actually calls1E:0A's engage walker before03:32.
           Direct SNES input disproves the old reference's planted-close
           approximation: each cardinal cell takes eight2px steps. */
        if (!s->stage) {
            if (f == 23) {
                window(s, a, CT_BATTLE_RUN, 0, CT_POSE_LOOP);
                s->stage = 1;
            }
            return 0;
        }
        if (s->stage == 1) {
            int x = a->x, y = (int)((a->fixed_y + 1) / 16), dx = s->goal_x - x, dy = 0;
            if (!dx) {
                dy = s->goal_y - y;
            }
            if (dx > 2) {
                dx = 2;
            }
            if (dx < -2) {
                dx = -2;
            }
            if (dy > 2) {
                dy = 2;
            }
            if (dy < -2) {
                dy = -2;
            }
            if (dx) {
                a->facing = (uint8_t)(dx < 0 ? 2 : 3);
            } else if (dy) {
                a->facing = (uint8_t)(dy < 0 ? 0 : 1);
            }
            position(a, x + dx, y + dy, 0);
            if (a->x == s->goal_x && a->y == s->goal_y) {
                s->stage = 2;
                s->arrival = s->frame;
                s->limit = (uint16_t)(s->arrival + 101);
            }
            return 0;
        }
        f = s->frame - s->arrival;
        if (f == 1) {
            a->facing = s->strike_facing = face(s->base_x - a->x, s->base_y - a->y);
        }
        if (f == 3) {
            window(s, a, CT_BATTLE_SLASH2, 0, CT_POSE_ONCE);
        }
        if (f == 23) {
            result |= CT_ANIM_STRIKE;
        }
        if (f == 48) {
            window(s, a, CT_BATTLE_RECOVER, 0, CT_POSE_HOLD);
        }
        if (f == 50) {
            position(a, s->home_x, s->home_y, 0);
        }
        if (f == 51) {
            a->facing = s->home_facing;
        }
        if (f == 53) {
            window(s, a, CT_BATTLE_IDLE, 0, CT_POSE_LOOP);
            s->stage = 4;
        }
        f = s->frame;
    } else {
        /* CE:041E starts7C/03:31 directly; no18 approach command.
           Critical CE:0810 adds2D/80:12:A8 before that same31 window.
           E4:A9EC gives the three original10/10/15-frame bow poses.
           The effect track independently shows the projectile and ring. */
        unsigned start = s->critical ? 28u : 23u;
        if (f == start) {
            window(s, a, CT_BATTLE_SLASH1, 0, CT_POSE_HOLD);
            s->stage = 2;
        }
        if (f == start + (s->critical ? 13u : 10u)) {
            window(s, a, CT_BATTLE_SLASH1, 1, CT_POSE_HOLD);
        }
        if (f == start + (s->critical ? 23u : 20u)) {
            window(s, a, CT_BATTLE_SLASH1, 2, CT_POSE_HOLD);
        }
        if (f == (s->critical ? 68u : 60u)) {
            window(s, a, CT_BATTLE_IDLE, 0, CT_POSE_LOOP);
            s->stage = 4;
        }
        if (f == (s->critical ? 70u : 62u)) {
            result |= CT_ANIM_STRIKE;
        }
    }
    if (f >= s->limit) {
        a->facing = s->home_facing;
        window(s, a, CT_BATTLE_IDLE, 0, CT_POSE_LOOP);
        s->active = 0;
        result |= CT_ANIM_COMPLETE;
    }
    return result;
}

int battle_anim_crossbow_effect(const CtBattleAnim *s, int *x, int *y)
{
    unsigned f, dom, steps, phase, impact, frame;
    int dx, dy, ux, uy, px, py;
    if (!s->active || s->kind != CT_ANIM_PC_ATTACK || s->crossbow != 1) {
        return -1;
    }
    f = s->frame;
    dx = s->goal_x - s->home_x;
    dy = s->goal_y - (s->home_y - 16);
    dom = absolute(dx) > absolute(dy) ? absolute(dx) : absolute(dy);
    steps = dom / 16;
    /* CE:0439 slides at speed0E (16px) using C1:65BA's8.8 unit
       vector and truncated count. Critical CE:0834 has TWO slides,
       with1A restoring the first point between shots. Its final impact
       keeps the mover residue; the normal's1B:0C snaps to the victim. */
    ux = dom ? (int)(absolute(dx) * 256 / dom) : 0;
    if (dx < 0) {
        ux = -ux;
    }
    uy = dom ? (int)(absolute(dy) * 256 / dom) : 0;
    if (dy < 0) {
        uy = -uy;
    }
    impact = s->critical ? 55u + 2 * steps : 47u + steps;
    if (f >= impact && f < impact + 6) {
        frame = 1 + (f - impact) / 2;
        phase = steps;
        if (!s->critical) {
            px = s->goal_x;
            py = s->goal_y;
            goto found;
        }
    } else if (s->critical && f >= 51 && f < 51 + steps) {
        frame = face(dx, dy) < 2 ? 0 : 4;
        phase = f - 49;
        if (phase > steps) {
            phase = steps;
        }
    } else {
        unsigned launch = s->critical ? 51u + steps : 44u;
        unsigned end = s->critical ? 53u + steps * 2 : 44u + steps;
        if (f < launch || f >= end) {
            return -1;
        }
        frame = face(dx, dy) < 2 ? 0 : 4;
        phase = s->critical ? f - launch : f - 42;
        if (phase > steps) {
            phase = steps;
        }
    }
    /* Arithmetic floor, including a negative fractional high byte. */
    dx = ux * (int)(phase * 16);
    dy = uy * (int)(phase * 16);
    px = s->home_x + (dx >= 0 ? dx / 256 : -((-dx + 255) / 256));
    py = s->home_y - 16 + (dy >= 0 ? dy / 256 : -((-dy + 255) / 256));
found:
    if (x) {
        *x = px - 8;
    }
    if (y) {
        *y = py - 8;
    }
    return (int)frame;
}

unsigned battle_anim_crossbow_flip(const CtBattleAnim *s, unsigned frame)
{
    unsigned facing = face(s->goal_x - s->home_x, s->goal_y - (s->home_y - 16));
    if (frame == 0 && facing == 1) {
        return 0x2000;
    }
    if (frame == 4 && facing == 3) {
        return 0x1000;
    }
    return 0;
}

static unsigned pc_tick(CtBattleAnim *s, EventActor *a)
{
    unsigned result = 0, f = s->frame;
    if (!s->stage) {
        if (f < (s->critical ? 23u : 22u)) {
            return 0;
        }
        s->stage = 1;
        window(s, a, CT_BATTLE_RUN, 0, CT_POSE_LOOP);
        if (s->critical) {
            slide_begin(s, a, s->goal_x, s->goal_y, 4, 2);
        }
        return 0;
    }
    if (s->stage == 1) {
        int done;
        if (s->critical) {
            done = slide_tick(s, a);
        } else {
            int x = a->x, y = (int)((a->fixed_y + 1) / 16), dx = s->goal_x - x, dy = s->goal_y - y;
            /* Straight op18's two pixels/frame, leaving one clear 16px cell.
               Arena-grid obstacle bends remain the route controller's task. */
            if (dx > 2) {
                dx = 2;
            }
            if (dx < -2) {
                dx = -2;
            }
            if (dy > 2) {
                dy = 2;
            }
            if (dy < -2) {
                dy = -2;
            }
            position(a, x + dx, y + dy, 0);
            done = a->x == s->goal_x && a->y == s->goal_y;
        }
        if (done) {
            s->stage = 2;
            s->arrival = s->frame;
            a->facing = s->strike_facing;
        }
        return 0;
    }
    f = s->frame - s->arrival;
    if (s->critical) {
        if (f == 19) {
            window(s, a, CT_BATTLE_SLASH1, 0, CT_POSE_ONCE);
        }
        if (f == 20) {
            result |= CT_ANIM_STRIKE;
        }
        if (f == 59) {
            window(s, a, CT_BATTLE_SLASH2, 0, CT_POSE_ONCE);
            result |= CT_ANIM_BEAT;
        }
        if (f == 92) {
            a->facing = face(s->home_x - a->x, s->home_y - a->y);
            window(s, a, CT_BATTLE_RECOVER, 1, CT_POSE_HOLD);
        }
        if (f == 94) {
            slide_begin(s, a, s->home_x, s->home_y, 4, 2);
            s->stage = 3;
        }
    } else {
        if (f == 3) {
            window(s, a, CT_BATTLE_SLASH1, 0, CT_POSE_ONCE);
        }
        if (f == 19) {
            result |= CT_ANIM_STRIKE;
        }
        if (f == 45) {
            a->facing = face(s->home_x - a->x, s->home_y - a->y);
            window(s, a, CT_BATTLE_RECOVER, 1, CT_POSE_HOLD);
        }
        if (f == 49) {
            slide_begin(s, a, s->home_x, s->home_y, 4, 2);
            s->stage = 3;
        }
    }
    if (s->stage == 3 && slide_tick(s, a)) {
        s->return_end = s->frame;
        s->stage = 4;
    }
    if (s->stage == 4) {
        unsigned r = s->frame - s->return_end;
        if (r == (s->critical ? 8u : 0u)) {
            position(a, s->home_x, s->home_y, 0);
        }
        if (r == 2) {
            window(s, a, CT_BATTLE_RECOVER, 0, CT_POSE_HOLD);
        }
        if (r == 19) {
            a->facing = s->home_facing;
            window(s, a, CT_BATTLE_IDLE, 0, CT_POSE_LOOP);
        }
        if (f >= (s->critical ? 146u : s->limit) && r >= 19) {
            s->active = 0;
            return result | CT_ANIM_COMPLETE;
        }
    }
    return result;
}

static unsigned imp_tick(CtBattleAnim *s, EventActor *a)
{
    unsigned f = s->frame, result = 0;
    /* Blue Imp normal CD:755A -> pose07; alternate CD:721B has an
       additional 20:0F pause. Neither physical walks the Imp to its victim. */
    unsigned windup = s->argument ? 15 : 0;
    if (s->kind == CT_ANIM_ENEMY_ATTACK) {
        if (f == 24 + windup) {
            window(s, a, 0x1C, 0, CT_POSE_ONCE);
            s->stage = 2;
        }
        if (f == 40 + windup) {
            result |= CT_ANIM_STRIKE;
        }
        if (f == 27 + windup + dwell_sum(a->sprite, 0x1C)) {
            window(s, a, CT_BATTLE_IDLE, 0, CT_POSE_HOLD);
            s->stage = 4;
        }
        if (f >= 24 + windup + dwell_sum(a->sprite, 0x1C) + 3 + 15 + 58 + 7) {
            s->active = 0;
            result |= CT_ANIM_COMPLETE;
        }
        return result;
    }
    /* CD:9977 tech07: 06:07, pause0F, mode00 hop to stored target point,
       03:08, 06:07, pause05, mode00 return19, restore03. */
    if (!s->stage && f == 24) {
        window(s, a, 0x1C, 0, CT_POSE_HOLD);
        s->stage = 1;
    }
    if (s->stage == 1 && f == 42) {
        slide_begin(s, a, s->goal_x, s->goal_y, 8, 0);
        s->stage = 2;
    }
    if (s->stage == 2 && slide_tick(s, a)) {
        position(a, s->goal_x, s->goal_y, 0);
        s->stage = 3;
        s->arrival = s->frame;
        window(s, a, 0x20, 0, CT_POSE_ONCE);
        result |= CT_ANIM_STRIKE;
    }
    if (s->stage == 3 && (unsigned)(s->frame - s->arrival) >= dwell_sum(a->sprite, 0x20) + 4) {
        window(s, a, 0x1C, 0, CT_POSE_HOLD);
        s->return_end = s->frame;
        s->stage = 4;
    }
    if (s->stage == 4 && s->frame - s->return_end == 7) {
        slide_begin(s, a, s->home_x, s->home_y, 4, 0);
        s->stage = 5;
    }
    if (s->stage == 5 && slide_tick(s, a)) {
        position(a, s->home_x, s->home_y, 0);
        a->facing = s->home_facing;
        window(s, a, CT_BATTLE_IDLE, 0, CT_POSE_HOLD);
        s->stage = 6;
        s->return_end = s->frame;
    }
    if (s->stage == 6 && s->frame - s->return_end >= 58 + 7) {
        s->active = 0;
        result |= CT_ANIM_COMPLETE;
    }
    return result;
}

static unsigned gato_song_tick(CtBattleAnim *s, EventActor *a)
{
    unsigned f = s->frame, result = 0;
    /* CD:9EDA selects eight concurrent tracks (mask98F8): caster, primary
       victim, other victims and five musical notes. Keep their independent
       waits; the original warm-up streams effect sheets before sync05.
       These nominal beats retain the cartridge's action span without its
       global SNES OBJ upload contention. Raw E4 dwells still own the poses. */
    if (f == 41) {
        a->facing = s->strike_facing;
        s->stage = 1;
    }
    if (f == 42) {
        result |= CT_ANIM_TARGET_FLINCH;
    }
    if (f == 44) {
        window(s, a, 0x18, 0, CT_POSE_LOOP);
    }
    if (f == 223) {
        result |= CT_ANIM_TARGET_IDLE;
        s->stage = 2;
    }
    if (f == 243) {
        window(s, a, CT_BATTLE_IDLE, 0, CT_POSE_HOLD);
        s->stage = 3;
    }
    if (f == 244) {
        result |= CT_ANIM_STRIKE;
    }
    if (f >= s->limit) {
        s->active = 0;
        s->stage = 4;
        result |= CT_ANIM_COMPLETE;
    }
    return result;
}

/* Crono's Cyclone, CD:45A6[1] -> CE/0909 (mask 9880: Crono, the primary
   victim, the other victims, the whirl object). Crono: 72 0D, 06 1D,
   pause 5, 06 26, then 98 02 03 hops him onto the victim at speed 0C
   (4 px). Landing is rendezvous 1: the victims wait 20 frames and blink
   (6C 00 04, four frames white of nine) while the whirl (track 8, linked
   to Crono, 1C 00) loops. Super 1F (CE/D61C) plays window CC once and
   loops it while eight slides at speed 0B (2 px) circle the landing point
   30 px out: 11 straight north, then 99 (hop up) / 9B (hop down) legs
   E S W N E S W, the hop the stale 98's $90 = 2. 30 00 00 stops the blink
   and 36 is rendezvous 2: the victims flash, take the hurt cell and show
   damage (supers 00/05); Crono plays 26 0E 02 (window 38), hops home
   (98 02 19), snaps there (1B 19), spins once (03 33), stands and waits
   for the primary victim's rendezvous 3 after its 57-frame damage number,
   then pauses 20. Each slide arms a frame before its first step. */
static const int8_t cyclone_leg[8][3] = {{0, -30, 2}, {30, 0, 0}, {0, 30, 1}, {-30, 0, 1},
                                         {0, -30, 0}, {30, 0, 0}, {0, 30, 1}, {-30, 0, 1}};

enum { CYCLONE_LEAD = 24, CYCLONE_SPIN_ONCE = 16, CYCLONE_RECOVER = 32, CYCLONE_SHOW = 57 };

static void cyclone_leg_begin(CtBattleAnim *s, EventActor *a)
{
    uint8_t facing = a->facing;
    slide_begin(s, a, s->goal_x + cyclone_leg[s->leg][0], s->goal_y + cyclone_leg[s->leg][1], 2, 2);
    s->hop_down = (uint8_t)cyclone_leg[s->leg][2];
    a->facing = facing;
}

static unsigned cyclone_tick(CtBattleAnim *s, EventActor *a)
{
    unsigned f = s->frame, result = 0;
    switch (s->stage) {
    case 0:
        if (f == CYCLONE_LEAD) {
            a->facing = s->strike_facing;
            window(s, a, 0x74, 0, CT_POSE_HOLD);
        }
        if (f == CYCLONE_LEAD + 5) {
            window(s, a, 0x98, 0, CT_POSE_HOLD);
        }
        if (f == CYCLONE_LEAD + 7) {
            slide_begin(s, a, s->goal_x, s->goal_y, 4, 2);
            s->stage = 1;
        }
        break;
    case 1:
        if (slide_tick(s, a)) {
            s->arrival = (uint16_t)f;
            s->goal_x = a->x;
            s->goal_y = (int16_t)((a->fixed_y + 1) / 16);
            window(s, a, 0xCC, 0, CT_POSE_ONCE);
            s->stage = 2;
        }
        break;
    case 2:
        if (f - s->arrival == 1 + CYCLONE_SPIN_ONCE) {
            window(s, a, 0xCC, 0, CT_POSE_LOOP);
            s->leg = 0;
            s->stage = 4;
        }
        break;
    case 3:
        if (slide_tick(s, a)) {
            s->hop_down = 0;
            s->stage = ++s->leg < 8 ? 4 : 5;
            s->return_end = (uint16_t)(f + 1);
        }
        break;
    case 4:
        cyclone_leg_begin(s, a);
        s->stage = 3;
        break;
    case 5:
        if (f - s->return_end == 1) {
            window(s, a, CT_BATTLE_RECOVER, 0, CT_POSE_ONCE);
        }
        if (f - s->return_end == 4) {
            result |= CT_ANIM_STRIKE;
        }
        if (f - s->return_end == 1 + CYCLONE_RECOVER) {
            slide_begin(s, a, s->home_x, s->home_y, 4, 2);
            s->stage = 6;
        }
        break;
    case 6:
        if (slide_tick(s, a)) {
            position(a, s->home_x, s->home_y, 0);
            window(s, a, 0xCC, 0, CT_POSE_ONCE);
            s->stage = 7;
            s->steps = 0;
        }
        break;
    case 7:
        if (s->pose.mode == CT_POSE_OFF && !s->steps) {
            window(s, a, CT_BATTLE_IDLE, 0, CT_POSE_HOLD);
            s->steps = 1;
        }
        if (s->steps && f >= s->return_end + 4u + CYCLONE_SHOW + 2u + 20u) {
            a->facing = s->home_facing;
            window(s, a, CT_BATTLE_IDLE, 0, CT_POSE_LOOP);
            s->active = 0;
            result |= CT_ANIM_COMPLETE;
        }
        break;
    }
    /* The victims' 6C blink: from 20 frames after rendezvous 1, four of
       every nine frames white, until 30 00 00 ends the spin. */
    if (s->stage >= 2 && s->stage < 5 && f >= s->arrival + 21u && !((f - s->arrival - 21u) % 9u)) {
        result |= CT_ANIM_TARGET_BLINK;
    }
    return result;
}

int battle_anim_cyclone_effect(const CtBattleAnim *s, const EventActor *a, int *x, int *y)
{
    unsigned e, k;
    if (!s->active || s->kind != CT_ANIM_PC_TECH || s->stage < 2 || s->stage > 4 ||
        s->frame < s->arrival + 6u) {
        return -1;
    }
    /* Track 8: 24 01, 1C 00, 73 03, 72 03, 60 00 and a 4-frame pause, then
       02 00 loops CE:A994's four records until 71 at rendezvous 2. */
    for (e = 0, k = 0; k < 4; k++) {
        e += (unsigned)ct_battle_cyclone_animation[k][3];
    }
    e = (s->frame - s->arrival - 6u) % e;
    for (k = 0; k < 3 && e >= (unsigned)ct_battle_cyclone_animation[k][3]; k++) {
        e -= (unsigned)ct_battle_cyclone_animation[k][3];
    }
    if (x) {
        *x = a->x + ct_battle_cyclone_animation[k][1];
    }
    if (y) {
        *y = (int)((a->fixed_y + 1) / 16) + ct_battle_cyclone_animation[k][2];
    }
    return ct_battle_cyclone_animation[k][0];
}

unsigned battle_anim_tick(CtBattleAnim *s, EventActor *a)
{
    unsigned result;
    if (!s->active) {
        return 0;
    }
    ++s->frame;
    battle_anim_pose_tick(&s->pose, a);
    if (s->kind == CT_ANIM_PC_ATTACK) {
        result = s->crossbow ? marle_tick(s, a) : pc_tick(s, a);
    } else if (s->kind == CT_ANIM_ENEMY_TECH && s->argument == 0x10) {
        result = gato_song_tick(s, a);
    } else if (s->kind == CT_ANIM_PC_TECH) {
        result = cyclone_tick(s, a);
    } else {
        result = imp_tick(s, a);
    }
    if (result & CT_ANIM_STRIKE) {
        if (s->marker & CT_ANIM_STRIKE) {
            result &= ~CT_ANIM_STRIKE;
        }
        s->marker |= CT_ANIM_STRIKE;
    }
    return result;
}

/* Enemy idle movement: C1:0222 atan and C1:01F9 / CF:F9FB trig, using
   extracted original tables. The phase stepper runs BEFORE the mode pass. */
static uint8_t enemy_bearing(int sx, int sy, int tx, int ty)
{
    int dx = sx - tx, dy = sy - ty;
    unsigned ax = absolute(dx) & 255, ay = absolute(dy) & 255;
    unsigned angle = event_mover_table[(((ay & 248) << 2) + (ax >> 3)) & 1023];
    if (dx < 0) {
        if (dy >= 0) {
            angle = (0u - angle) & 255;
        }
    } else {
        angle = dy < 0 ? (128 - angle) & 255 : (128 + angle) & 255;
    }
    return (uint8_t)angle;
}

static int enemy_trig(unsigned angle, unsigned scale)
{
    int sine = ct_battle_move_sine[angle & 255];
    int value;
    if (angle & 128) {
        sine = -sine;
    }
    /* Arithmetic floor is the hardware multiply's high byte, including -1
       for a fractional negative step; truncation toward zero is incorrect. */
    value = sine * (int)scale;
    return value >= 0 ? value / 256 : -((-value + 255) / 256);
}

uint8_t battle_anim_bearing(int sx, int sy, int tx, int ty)
{
    return enemy_bearing(sx, sy, tx, ty);
}

int battle_anim_trig(unsigned angle, unsigned scale)
{
    return enemy_trig(angle, scale);
}

static int song_note_inside(int x, int y, unsigned angle, unsigned phase)
{
    x += enemy_trig((angle + 64) & 255, phase);
    y += enemy_trig(angle, phase);
    /* CF:F61F tests the source arena cells, before the next movement pass.
       Gato's exhibit uses arena origin0,0. These are not GBA screen bounds;
       the renderer subtracts the cropped native camera only afterward. */
    return x >= 16 && x < 240 && y >= 16 && y < 224;
}

int battle_anim_gato_song_playing(const CtBattleAnim *s)
{
    enum { GATO_SONG = 0x10 };

    return s->active && s->kind == CT_ANIM_ENEMY_TECH && s->argument == GATO_SONG;
}

int battle_anim_gato_song_effect(const CtBattleAnim *s, unsigned note, int *x, int *y)
{
    static const uint8_t first[5] = {44, 77, 106, 62, 109};
    static const uint8_t move[5] = {46, 79, 107, 63, 110};
    static const uint8_t heading[5] = {0x00, 0xE0, 0x20, 0x10, 0xF0};
    unsigned f = s->frame, angle, phase = 0, last = 47, record;
    const uint8_t *cell;
    int bx = s->home_x + 9, by = s->home_y - 41;
    if (!battle_anim_gato_song_playing(s) || note >= 5 || f < first[note]) {
        return -1;
    }
    angle = heading[note];
    if (!song_note_inside(bx, by, angle, 0)) {
        last = 0;
    } else if (!song_note_inside(bx, by, angle, last)) {
        unsigned lo = 1, hi = last;
        /* Motion is monotone. The first point beyond the source arena is
           still drawn; the next service sees its edge cell and stops. */
        while (lo < hi) {
            unsigned mid = (lo + hi) / 2;
            if (song_note_inside(bx, by, angle, mid)) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        last = lo;
    }
    if (f >= (unsigned)move[note] + 2 * (last + 1)) {
        return -1;
    }
    if (f >= move[note]) {
        phase = 1 + (f - move[note]) / 2;
    }
    if (phase > last) {
        phase = last;
    }
    /* CE:C280 group0: four records0,1,2,21, each six frames.21 is
       visible cell1 plus the loop flag; it is not a hidden terminator. */
    record = ((f - first[note]) / 6) & 3;
    cell = ct_battle_gato_song_animations[0][record];
    if (x) {
        *x = bx + enemy_trig((angle + 64) & 255, phase) + (int8_t)cell[1];
    }
    if (y) {
        *y = by + enemy_trig(angle, phase) + (int8_t)cell[2];
    }
    return cell[0] & 31;
}

int battle_anim_enemy_init(CtBattleEnemyMove *s, const EventActor *a, uint8_t slot)
{
    const uint8_t *record = battle_enemy_record(a->sprite);
    unsigned b9, index;
    memset(s, 0, sizeof(*s));
    if (!record) {
        return 0;
    }
    b9 = record[9];
    s->period = (uint8_t)(b9 >> 4);
    s->step = (uint8_t)(b9 & 7);
    if (!s->period || !s->step) {
        return 0;
    }
    index = ((s->period >> 1) << 2) + (s->step >> 1);
    s->reload = ct_battle_bank_cc[0xF544 + index];
    if (!s->reload) {
        return 0;
    }
    s->divider = s->period;
    s->cadence = (uint8_t)(s->reload + slot);
    s->base_x = a->x;
    s->base_y = script_foot_y(a);
    return 1;
}

int battle_anim_enemy_arm(CtBattleEnemyMove *s, uint8_t mode)
{
    unsigned cls;
    if (mode > 0x1f) {
        return 0;
    }
    cls = ct_battle_bank_cc[0xFBAB + mode];
    if (cls > 8) {
        return 0;
    }
    /* Class0 is the source's parked/re-acquire state. It must retain the
       arrived victim's foot and saved approach when AI requests mode04. */
    if (s->mode != mode && cls != 0) {
        s->arrived = 0;
        s->deflected = 0;
    }
    s->mode = mode;
    return 1;
}

unsigned battle_anim_enemy_arrive(CtBattleEnemyMove *s, const EventActor *t)
{
    s->active = 0;
    s->arrived = 1;
    s->saved_mode = s->mode;
    s->target_x = t->x;
    s->target_y = script_foot_y(t);
    return CT_ENEMY_ARRIVED;
}

/* C1:3A7C/3C06's radial reference, including the carried X borrow in the
   Y comparison. Coordinates stay in the native host's full field space. */
static void enemy_reference(CtBattleEnemyMove *s, const EventActor *a, const EventActor *t,
                            unsigned radius)
{
    unsigned q;
    int nx, ny, cross;
    s->angle = enemy_bearing(t->x, script_foot_y(t), a->x, script_foot_y(a));
    s->reference_x = (int16_t)(t->x + enemy_trig((s->angle + 64) & 255, radius));
    s->reference_y = (int16_t)(script_foot_y(t) + enemy_trig(s->angle, radius));
    nx = a->x < s->reference_x;
    ny = (script_foot_y(a) - s->reference_y - (nx ? 1 : 0)) < 0;
    q = s->angle >> 6;
    cross = q == 0 ? (!nx || !ny) : q == 1 ? (nx || !ny) : q == 2 ? (nx || ny) : (!nx || ny);
    if (cross) {
        s->angle = (uint8_t)(s->angle + 128);
    }
}

unsigned battle_anim_enemy_step(CtBattleEnemyMove *s, EventActor *a)
{
    unsigned result = 0, phase;
    int x, y;
    if (!s->period || !s->step) {
        return 0;
    }
    if (s->active && !--s->divider) {
        s->divider = s->period;
        phase = s->phase + s->step;
        if (phase >= 8) {
            s->phase = 0;
            s->active = 0;
        } else {
            s->phase = (uint8_t)phase;
        }
        x = s->base_x + enemy_trig((s->angle + 64) & 255, phase);
        y = s->base_y + enemy_trig(s->angle, phase);
        position(a, x, y, 0);
        result |= CT_ENEMY_MOVED;
    }
    return result;
}

unsigned battle_anim_enemy_tick(CtBattleEnemyMove *s, EventActor *a, const EventActor *t,
                                CtBattleMoveBlocked blocked, void *context)
{
    unsigned result, cls, radius = 0, orbit = 0;
    int x, y, dx, dy;
    if (!s->period || !s->step) {
        return CT_ENEMY_MOVE_UNSUPPORTED;
    }
    if (s->mode > 0x1f) {
        return CT_ENEMY_MOVE_UNSUPPORTED;
    }
    cls = ct_battle_bank_cc[0xFBAB + s->mode];
    if (cls > 8) {
        return CT_ENEMY_MOVE_UNSUPPORTED;
    }
    result = battle_anim_enemy_step(s, a);
    if (++s->clock == 5) {
        s->clock = 0;
        return result;
    }
    if (!s->mode || --s->cadence != 0) {
        return result;
    }
    s->cadence = s->reload;
    if (s->deferred) {
        return result;
    }
    if (!t && cls != 6 && cls != 7 && cls != 8) {
        return result;
    }
    if (cls == 8) {
        /* C1:4021: aim at the arena-local (80,70), supplied in the
           reference fields by the battle host. This arms an ordinary
           segment without a collision or arrival test. */
        s->base_x = a->x;
        s->base_y = script_foot_y(a);
        s->angle = enemy_bearing(a->x, script_foot_y(a), s->reference_x, s->reference_y);
        a->facing = event_mover_table[0x400 + s->angle] & 3;
        s->active = 1;
        return result;
    }
    if (cls == 0) {
        if (s->arrived) {
            s->formation = 0;
            if (t->x != s->target_x || script_foot_y(t) != s->target_y) {
                s->mode = s->saved_mode;
                s->arrived = 0;
            }
        }
        return result;
    }
    if (cls < 6) {
        s->formation = 0;
    }
    if (s->arrived && cls != 7) {
        if (t->x == s->target_x && script_foot_y(t) == s->target_y) {
            return result;
        }
        s->arrived = 0;
    }
    if (cls == 2 || cls == 3 || cls == 7) {
        int blocked_now, override = -1;
        s->base_x = a->x;
        s->base_y = script_foot_y(a);
        if (cls == 2) {
            s->angle = enemy_bearing(a->x, script_foot_y(a), t->x, script_foot_y(t));
        } else if (cls == 3) {
            s->angle = s->mode == 8 ? (script_foot_y(t) >= script_foot_y(a) ? 0x40 : 0xC0)
                                    : (t->x >= a->x ? 0 : 0x80);
        } else {
            static const uint8_t angles[8] = {0xC0, 0x40, 0, 0x80, 0x20, 0x60, 0xA0, 0xE0};
            static const uint8_t faces[4] = {3, 1, 2, 0};
            s->angle = angles[s->mode - 0x11];
            if (s->mode >= 0x15) {
                override = faces[s->mode - 0x15];
            }
        }
        a->facing = override >= 0 ? (uint8_t) override : event_mover_table[0x400 + s->angle] & 3;
        x = a->x + enemy_trig((s->angle + 64) & 255, 8);
        y = script_foot_y(a) + enemy_trig(s->angle, 8);
        s->active = 1;
        blocked_now = blocked && blocked(context, a, x, y);
        if (blocked_now ||
            (cls == 3 && (s->mode == 8 ? (script_foot_y(a) >> 5) == (script_foot_y(t) >> 5)
                                       : (a->x >> 5) == (t->x >> 5)))) {
            if (cls != 7) {
                result |= battle_anim_enemy_arrive(s, t);
            } else {
                s->active = 0;
                ++s->arrived;
                result |= CT_ENEMY_ARRIVED;
            }
            if (blocked_now) {
                result |= CT_ENEMY_BLOCKED;
            }
        }
        return result;
    }
    if (cls == 6) {
        /* C1:3E33: remember an ellipse centre until another class runs.
           Mode0A's vertical/horizontal radii are16/48;0B/0C use32/64. */
        s->base_x = a->x;
        s->base_y = script_foot_y(a);
        if (!s->formation) {
            s->formation = 1;
            s->reference_x = a->x;
            s->reference_y = (int16_t)(script_foot_y(a) + 16);
            s->orbit_angle = 0xC0;
            s->ellipse_direction = 0;
        }
        s->orbit_angle = (uint8_t)(s->orbit_angle + (s->ellipse_direction ? -16 : 16));
        radius = s->mode == 0x0A ? 16 : 32;
        x = s->reference_x + enemy_trig((s->orbit_angle + 64) & 255, radius + 32);
        y = s->reference_y + enemy_trig(s->orbit_angle, radius);
        s->angle = enemy_bearing(a->x, script_foot_y(a), x, y);
        orbit = 1;
    } else {
        if (cls == 4) {
            radius = s->mode == 0x10 ? 128 : 64;
        } else if (cls == 5) {
            radius = s->mode == 0x0E ? 64 : 32;
        }
        if (!s->deflected) {
            s->base_x = a->x;
            s->base_y = script_foot_y(a);
            if (cls == 1) {
                s->angle = enemy_bearing(a->x, script_foot_y(a), t->x, script_foot_y(t));
            } else {
                enemy_reference(s, a, t, radius);
            }
        }
        dx = a->x - (cls == 1 ? t->x : s->reference_x);
        dy = script_foot_y(a) - (cls == 1 ? script_foot_y(t) : s->reference_y);
        a->facing = event_mover_table[0x400 + s->angle] & 3;
        if (cls == 1) {
            unsigned distance = s->mode == 1 ? 1024 : s->mode == 2 ? 4096 : 16;
            if (s->mode > 3 || (unsigned)(dx * dx + dy * dy) <= distance) {
                return result | battle_anim_enemy_arrive(s, t);
            }
        } else if (cls == 4) {
            /* Mode10 always runs away; it has no settle test. */
            if (s->mode != 0x10 && (unsigned)(dx * dx + dy * dy) <= 16) {
                return result | battle_anim_enemy_arrive(s, t);
            }
        } else if ((unsigned)(dx * dx + dy * dy) <= 256) {
            unsigned raw = enemy_bearing(t->x, script_foot_y(t), a->x, script_foot_y(a));
            unsigned turn = (raw + (s->orbit_direction ? -16 : 16)) & 255;
            s->deflected = 0;
            s->base_x = a->x;
            s->base_y = script_foot_y(a);
            x = t->x + enemy_trig((turn + 64) & 255, radius);
            y = script_foot_y(t) + enemy_trig(turn, radius);
            s->angle = enemy_bearing(a->x, script_foot_y(a), x, y);
            if (((raw + 128) & 255) == s->angle) {
                s->angle = (uint8_t)(s->angle + (radius == 32 ? 2 : 1));
            }
            orbit = 1;
        } else if (s->mode == 0x0D) {
            s->active = 0;
            return result;
        }
    }
    a->facing = event_mover_table[0x400 + s->angle] & 3;
    x = a->x + enemy_trig((s->angle + 64) & 255, 8);
    y = script_foot_y(a) + enemy_trig(s->angle, 8);
    if (blocked && blocked(context, a, x, y)) {
        if (orbit) {
            if (cls == 6) {
                s->orbit_angle = (uint8_t)(s->orbit_angle + (s->ellipse_direction ? 1 : -1) *
                                                                (s->mode == 0x0A ? 0x30 : 0x58));
            }
            if (cls == 6) {
                s->ellipse_direction ^= 1;
            } else {
                s->orbit_direction ^= 1;
            }
            return result | CT_ENEMY_BLOCKED;
        }
        s->angle = (uint8_t)((s->angle + 64) & 192);
        s->deflected = 1;
        s->active = 0;
        return result | CT_ENEMY_BLOCKED;
    }
    s->deflected = 0;
    s->active = 1;
    return result;
}
