/* Movers of combatants and effect objects, and the pose engine. Part of battle_script.c. */

/* C1/65BA + C1/630C: dominant-axis 8.8 steps, truncated count. */
static int slide_steps(int lx, int ly, int gx, int gy, int speed, uint16_t *sx, uint16_t *sy)
{
    int dx = (gx & 255) - (lx & 255), dy = (gy & 255) - (ly & 255);
    unsigned ax = absolute(dx) & 255, ay = absolute(dy) & 255, sp = speed & 255, dom;
    int ux, uy;
    if (ax >= ay) {
        dom = ax;
        ux = 256;
        uy = ax ? (int)((ay << 8) / ax) : 0xFFFF;
    } else {
        dom = ay;
        uy = 256;
        ux = (int)((ax << 8) / ay);
    }
    if (dx < 0) {
        ux = -ux;
    }
    if (dy < 0) {
        uy = -uy;
    }
    *sx = (uint16_t)(ux * (int)sp);
    *sy = (uint16_t)(uy * (int)sp);
    return sp ? (int)(dom / sp) : 0;
}

static void slide_arm(CtBattleScript *s, int t, int gx, int gy)
{
    CtScriptTrack *k = s->track + t;
    int lx, ly, c = role(s, t);
    get_pos(s, t, &lx, &ly);
    k->mv_n = (int16_t)slide_steps(lx, ly, gx, gy, k->speed, &k->step_x, &k->step_y);
    k->mv_done = 0;
    k->acc_x = k->acc_y = 0;
    k->base_x = (uint8_t)lx;
    k->base_y = (uint8_t)ly;
    k->div = 1;
    /* C1/51A6 / C1/6380: a combatant turns the way it goes. */
    if (t < 8 && c >= 0) {
        set_facing(s, c, face_of(bearing(lx, ly, gx, gy)));
    }
    if (t >= 8) {
        CtScriptObject *object = s->object + t - 8;
        /* C1:50BA stores the slide bearing in both $A355 and $A5B5. */
        object->bearing = bearing(lx, ly, gx, gy);
        object->head = object->bearing;
        k->head = object->bearing;
        object->facing = face_of(object->bearing);
    }
}

/* C1/6549 (ops 9C/9D): a quarter of the way. */
static void quarter_goal(int lx, int ly, int *gx, int *gy)
{
    int negx = (*gx & 255) < (lx & 255), negy = (*gy & 255) < (ly & 255);
    int ax = negx ? (lx & 255) - (*gx & 255) : (*gx & 255) - (lx & 255),
        ay = negy ? (ly & 255) - (*gy & 255) : (*gy & 255) - (ly & 255);
    ax >>= 2;
    ay >>= 2;
    *gx = (negx ? lx - ax : lx + ax) & 255;
    *gy = (negy ? ly - ay : ly + ay) & 255;
}

/* C1/635F: the hop of a mode-1 slide (98/99/9A/9B). */
static void hop_arm(CtBattleScript *s, int t, int lx, int ly, int gx, int gy, int mm, int down)
{
    CtScriptTrack *k = s->track + t;
    int c = role(s, t);
    unsigned dx, dy, half, b1;
    k->hop_on = 0;
    if (t == 4 || (t < 8 && c < 0)) {
        return;
    }
    dx = absolute(gx - lx);
    dy = absolute(gy - ly);
    half = (dx >= dy ? dx : dy) >> 1;
    b1 = mm == 2 ? 0x7FFF : 0xFFFF;
    k->hop_on = 1;
    k->hop_mm = (uint8_t)mm;
    k->hop_down = (uint8_t)down;
    k->hop_dec = (uint16_t)(half ? b1 / half : 0xFFFF);
    k->hop_vel = k->hop_init = (uint16_t)b1;
    k->hop_h = 0;
    k->hop_fall = 0;
}

static void hop_advance(CtScriptTrack *k) /* CF/F0B3-F126 */
{
    unsigned n, sp = k->speed ? k->speed : 1;
    for (n = 0; n < sp; n++) {
        if (!k->hop_fall) {
            if (k->hop_vel < k->hop_dec) {
                k->hop_vel = 0;
                k->hop_fall = 1;
            } else {
                k->hop_vel = (uint16_t)(k->hop_vel - k->hop_dec);
            }
        } else {
            unsigned v = k->hop_vel + k->hop_dec;
            if (v > 0xFFFF) {
                k->hop_vel = k->hop_init;
                k->hop_fall = 0;
            } else {
                k->hop_vel = (uint16_t)v;
            }
        }
        if (!k->hop_fall) {
            k->hop_h += k->hop_vel;
        } else {
            k->hop_h -= k->hop_vel;
        }
    }
}

static void hop_tick(CtBattleScript *s, int t, int last)
{
    CtScriptTrack *k = s->track + t;
    int c = role(s, t), px, off;
    if (!k->hop_on || c < 0) {
        return;
    }
    hop_advance(k);
    px = (int)((k->hop_h >> 16) & 255);
    off = k->hop_mm ? px : px * 2;
    s->unit[c].oy = (int8_t)((k->hop_down ? off : -off) & 255);
    if (last) {
        s->unit[c].oy = 0;
        k->hop_on = 0;
    } /* CF/F186 */
}

static void slide_step(CtBattleScript *s, int t) /* CF/F04E / CF/F503 */
{
    CtScriptTrack *k = s->track + t;
    int y;
    if (t < 8 && k->walk_slot) { /* CF/EC78: the walker's step, CC:F494 / CC:F594 per frame */
        CtScriptWalk *w = s->walk + k->walk_slot - 1;
        int lx, ly;
        unsigned at = w->code * 8u + w->frame++;
        get_pos(s, t, &lx, &ly);
        set_pos(s, t, lx + (int8_t)ct_battle_bank_cc[0xF494 + at],
                ly + (int8_t)ct_battle_bank_cc[0xF594 + at]);
        --k->mv_n;
        hop_tick(s, t, k->mv_n <= 0);
        return;
    }
    k->acc_x = (uint16_t)(k->acc_x + k->step_x);
    k->acc_y = (uint16_t)(k->acc_y + k->step_y);
    y = k->base_y + (k->acc_y >> 8);
    if (t >= 8 && k->hop_on) {
        int px, off;
        hop_advance(k);
        px = (int)((k->hop_h >> 16) & 255);
        off = k->hop_mm ? px : px * 2;
        y += k->hop_down ? off : -off;
    }
    set_pos(s, t, k->base_x + (k->acc_x >> 8), y);
    --k->mv_n;
    if (t < 8) {
        hop_tick(s, t, k->mv_n <= 0);
    }
}

/* CF/F194 / CF/F61F: move forward along the heading. */
static void forward_service(CtBattleScript *s, int t)
{
    CtScriptTrack *k = s->track + t;
    int c = role(s, t), x, y;
    if (k->fwd_done) {
        return;
    }
    if (c >= 0 || t >= 8) {
        int ty, tx;
        get_pos(s, t, &x, &y);
        ty = (y >> 4) & 15;
        tx = (x >> 4) & 15;
        if (!ty || ty == 14 || !tx || tx == 15) {
            k->fwd_done = 1;
            if (t >= 8) {
                s->object[t - 8].done = 1;
            }
            return;
        }
    }
    if (--k->fwd_n <= 0) {
        k->fwd_n = 0;
        k->fwd_done = 1;
        if (t >= 8) {
            s->object[t - 8].done = 1;
        }
        return;
    }
    k->fwd_acc = (uint8_t)(k->fwd_acc + k->speed);
    if (t >= 8) {
        s->object[t - 8].head = s->object[t - 8].bearing;
    }
    set_pos(s, t, k->fwd_x + trig(k->head + 0x40, k->fwd_acc),
            k->fwd_y + trig(k->head, k->fwd_acc));
}

/* C1/6B46: op A9's (and A2's) own visit; 1 stays parked. */
static int forward_revisit(CtBattleScript *s, int t)
{
    enum { LOOKAHEAD = 0x10, CELL_ROW_MASK = 0xF0, CELL_SHIFT = 4, BLOCK_MASK = 0xC0 };

    CtScriptTrack *k = s->track + t;
    if (!k->fwd_done) {
        int x, y;
        unsigned cell;
        get_pos(s, t, &x, &y);
        x = (x + trig(k->head + 0x40, LOOKAHEAD)) & 255;
        y = (y + trig(k->head, LOOKAHEAD)) & 255;
        cell = (unsigned)(y & CELL_ROW_MASK) | (unsigned)(x >> CELL_SHIFT);
        /* C1:68BF / C1:6B46: A2 and A9 stop at a blocking cell ahead. */
        if (g_battle_grid[cell] & BLOCK_MASK) {
            k->fwd_done = 1;
            if (t >= 8) {
                s->object[t - 8].done = 1;
                s->object[t - 8].moving = 0;
            }
        }
    }
    if (!k->fwd_done && k->fwd_op != 0xA2 && --k->fwd_n > 0) {
        return 1;
    }
    if (!k->fwd_done && k->fwd_op == 0xA2) {
        return 1;
    }
    k->fwd_n = 0;
    return 0;
}

/* -------------------------------------------------------- pose engine -- */
static void pose_arm(CtBattleScript *s, int c, unsigned anim, unsigned mode)
{
    CtScriptUnit *u;
    if (c < 0 || c >= CT_SCRIPT_UNITS) {
        return;
    }
    u = s->unit + c;
    u->pm_anim = (uint8_t)anim;
    u->pm_mode = (uint8_t)mode;
    u->pm_dwell = 0;
    u->pm_cur = 0xFF;
}

/* C1/423A + C1/424C: one combatant published per call, at most every other frame. */
static __attribute__((optimize("O2"))) void pose_tick(CtBattleScript *s, unsigned gate)
{
    int c, n, x, found = -1;
    if (s->pose_block) {
        --s->pose_block;
    }
    for (c = 0; c < CT_SCRIPT_UNITS; c++) {
        if (s->unit[c].pm_dwell) {
            --s->unit[c].pm_dwell;
        }
    }
    x = s->pose_rr % CT_SCRIPT_UNITS;
    for (n = 0; n < CT_SCRIPT_UNITS; n++) {
        if (s->unit[x].pm_mode && !s->unit[x].pm_dwell) {
            found = x;
            break;
        }
        if (++x == CT_SCRIPT_UNITS) {
            x = 0;
        }
    }
    if (found < 0 || s->pose_block || gate) {
        return;
    }
    s->pose_rr = (uint8_t)((found + 1) % CT_SCRIPT_UNITS);
    {
        CtScriptUnit *u = s->unit + found;
        int guard;
        if (!u->present) {
            u->pm_mode = 0;
            return;
        }
        u->pm_cur = (uint8_t)(u->pm_cur + 1);
        if (u->pm_hold) {
            u->pm_cur = (uint8_t)(u->pm_hold - 1);
            u->pm_mode = 0;
        }
        for (guard = 0; guard < 32; guard++) {
            uint8_t dwell;
            int pose = battle_anim_entry(u->sprite, (uint16_t)(u->pm_anim * 4), u->pm_cur,
                                         u->facing & 3, &dwell, 0);
            if (!dwell) {
                if (u->pm_mode == 2 && u->pm_cur) {
                    u->pm_cur = 0;
                    continue;
                }
                u->pm_mode = 0;
                return;
            }
            u->pm_dwell = dwell;
            if (pose >= 0) {
                u->pose = (int16_t)pose;
            }
            s->pose_block = 2;
            return;
        }
        u->pm_mode = 0;
    }
}

/* ---------------------------------------------- the CF/EFAF movers ---- */
static void orbit_unit_arm(CtBattleScript *s, int c, int a, int *b, int cc, int mode)
{
    CtScriptUnit *u = s->unit + c;
    unsigned q, sp = u->speed;
    if (*b == 0xFF) {
        *b = u->head;
    }
    u->x = s->point_x;
    u->y = s->point_y;
    if (!(a & 128)) {
        u->angle = (uint8_t)(*b - sp);
        u->angle_step = (uint8_t)sp;
    } else {
        u->angle = (uint8_t)(*b + sp);
        u->angle_step = (uint8_t)(-(int)sp);
    }
    u->radius = (uint8_t)(a & 127);
    u->divider = 1;
    u->mode = (uint8_t)mode;
    u->done = 0;
    q = sp ? ((unsigned)(0x40 * cc) & 0xFFFF) / sp : 0xFFFF;
    u->count = (uint16_t)q;
    u->moving = 1;
}

static void unit_mode7(CtScriptUnit *u)
{
    int a, b;
    if (near(u->x, u->y, u->goal_x, u->goal_y, 0x10)) {
        ++u->done;
        return;
    }
    b = bearing(u->x, u->y, u->goal_x, u->goal_y);
    a = u->m7_head;
    if (u->m7_lock) {
        a = b;
    } else if (a != b) {
        int d = u->m7_dir ? -1 : 1;
        unsigned y = u->speed;
        do {
            a = (a + d) & 255;
            if (a == b) {
                ++u->m7_lock;
                break;
            }
            y = (y - 1) & 255;
        } while (y);
    }
    u->m7_head = (uint8_t)a;
    u->facing = face_of((unsigned)a);
    u->y = (uint8_t)(u->y + trig((unsigned)a, u->speed));
    u->x = (uint8_t)(u->x + trig((unsigned)a + 0x40, u->speed));
}

static void unit_mode4(CtScriptUnit *u) /* CF/F23D: op D2's hop-slide */
{
    unsigned k;
    int h04;
    if (u->m4_fall) {
        int thr = u->m4_once ? 1 : 0x10;
        if (near(u->x, u->y, u->goal_x, u->goal_y, thr)) {
            if (thr == 0x10) {
                if ((uint8_t)u->oy >= 0xE8) {
                    ++u->done;
                    ++u->m4_once;
                    return;
                }
            } else {
                ++u->done;
                return;
            }
        }
    }
    u->m4_ax = (uint16_t)(u->m4_ax + u->m4_sx);
    u->m4_ay = (uint16_t)(u->m4_ay + u->m4_sy);
    for (k = 0; k < 4; k++) {
        uint32_t vel = u->m4_vel;
        unsigned dec = u->m4_dec;
        if (!u->m4_fall) {
            if ((vel & 0xFFFF) >= dec && !(vel >> 16)) {
                u->m4_vel = vel - dec;
            } else {
                u->m4_vel = 0;
                u->m4_fall = 1;
                ++u->done;
            }
        } else {
            if ((vel & 0xFFFF) + dec <= 0xFFFF) {
                u->m4_vel = (vel & 0xFFFF) + dec;
            } else {
                u->m4_vel = u->m4_reset;
                u->m4_fall = 0;
            }
        }
        u->m4_h = u->m4_fall ? u->m4_h - u->m4_vel : u->m4_h + u->m4_vel;
    }
    h04 = (int)((u->m4_h >> 16) & 255);
    u->x = (uint8_t)((u->m4_ax >> 8) + u->m4_base_x);
    u->y = (uint8_t)((u->m4_ay >> 8) + u->m4_base_y);
    u->oy = (int8_t)(0 - h04 - h04); /* $AA04 is 0 from the D2 arm: twice */
}

static __attribute__((optimize("O2"))) void units_mover(CtBattleScript *s)
{
    int c;
    for (c = CT_SCRIPT_UNITS - 1; c >= 0; c--) {
        CtScriptUnit *u = s->unit + c;
        if (!u->moving || --u->divider) {
            continue;
        }
        u->divider = u->rate ? u->rate : 1;
        if (u->mode == 3 || u->mode == 5) { /* CF/F1F8 / CF/F354 */
            if (u->done) {
                continue;
            }
            u->angle = (uint8_t)(u->angle + u->angle_step);
            u->oy = (int8_t)trig(u->angle, u->mode == 5 ? u->radius >> 1 : u->radius);
            u->ox = (int8_t)trig(u->angle + 0x40u, u->radius);
            if (!--u->count) {
                ++u->done;
            }
        } else if (u->mode == 6) { /* CF/F3BA: the shake */
            if (!--u->shake_left) {
                u->ox = u->oy = 0;
                u->moving = 0;
            } else if (!--u->shake_tick) {
                u->shake_tick = u->shake_period;
                u->shake_rest ^= 1;
                if (u->shake_rest) {
                    u->ox = u->oy = 0;
                } else {
                    u->oy = (int8_t)trig(u->head, u->shake_radius);
                    u->ox = (int8_t)trig(u->head + 0x40u, u->shake_radius);
                }
            }
        } else if (u->mode == 7) {
            unit_mode7(u);
        } else if (u->mode == 4) {
            unit_mode4(u);
        }
    }
}

static void object_mode0(CtScriptObject *o) /* CF/F4B2 */
{
    if (o->done) {
        return;
    }
    if (o->m0_left) {
        o->ax = (uint16_t)(o->ax + o->sx);
        o->ay = (uint16_t)(o->ay + o->sy);
        o->x = (int16_t)((uint8_t)((o->ax >> 8) + o->base_x));
        o->y = (int16_t)((uint8_t)((o->ay >> 8) + o->base_y));
        if (--o->m0_left) {
            return;
        }
    }
    o->done = 1;
}

static void object_mode4(CtScriptObject *o) /* CF/F6E2 */
{
    unsigned k;
    int h04, yy;
    if (o->m4_fall) {
        int thr = o->m4_near ? 1 : 0x18;
        if (near(o->x, o->y, o->goal_x, o->goal_y, thr)) {
            ++o->done;
            if (thr == 0x18) {
                ++o->m4_near;
            }
            return;
        }
    }
    o->ax = (uint16_t)(o->ax + o->sx);
    o->ay = (uint16_t)(o->ay + o->sy);
    for (k = 0; k < 4; k++) {
        uint32_t vel = o->m4_vel;
        unsigned dec = o->m4_dec;
        if (!o->m4_fall) {
            if ((vel & 0xFFFF) >= dec && !(vel >> 16)) {
                o->m4_vel = vel - dec;
            } else {
                o->m4_vel = 0;
                o->m4_fall = 1;
                ++o->done;
            }
        } else {
            if ((vel & 0xFFFF) + dec <= 0xFFFF) {
                o->m4_vel = (vel & 0xFFFF) + dec;
            } else {
                o->m4_vel = o->m4_reset;
                o->m4_fall = 0;
            }
        }
        o->m4_h = o->m4_fall ? o->m4_h - o->m4_vel : o->m4_h + o->m4_vel;
    }
    h04 = (int)((o->m4_h >> 16) & 255);
    o->x = (int16_t)((uint8_t)((o->ax >> 8) + o->base_x));
    yy = (o->ay >> 8) + o->base_y - h04;
    if (!o->m4_hop) {
        yy -= h04;
    }
    o->y = (int16_t)((uint8_t)yy);
}

static void object_mode7(CtScriptObject *o) /* CF/F884 */
{
    int x = o->x < 0 ? 0 : o->x & 255, y = o->y < 0 ? 0 : o->y & 255, a, b;
    if (near(x, y, o->goal_x, o->goal_y, 0x10)) {
        ++o->done;
        return;
    }
    b = bearing(x, y, o->goal_x, o->goal_y);
    a = o->m7_head;
    if (o->m7_lock) {
        a = b;
    } else if (a != b) {
        int d = o->m7_dir ? -1 : 1;
        unsigned n = o->speed;
        do {
            a = (a + d) & 255;
            if (a == b) {
                ++o->m7_lock;
                break;
            }
            n = (n - 1) & 255;
        } while (n);
    }
    o->m7_head = (uint8_t)a;
    o->facing = face_of((unsigned)a);
    o->y = (int16_t)(o->y + s8(trig((unsigned)a, o->speed)));
    o->x = (int16_t)(o->x + s8(trig((unsigned)a + 0x40, o->speed)));
}

static __attribute__((optimize("O2"))) void objects_mover(CtBattleScript *s) /* CF/EFED */
{
    int y;
    for (y = CT_SCRIPT_OBJECTS - 1; y >= 0; y--) {
        CtScriptObject *o = s->object + y;
        int r;
        if (!o->moving || o->mover == 2 || o->mover == 1) {
            continue;
        }
        if (--o->divider) {
            continue;
        }
        o->divider = o->rate ? o->rate : 1;
        if (o->mover == 0) {
            object_mode0(o);
            continue;
        }
        if (o->mover == 7) {
            object_mode7(o);
            continue;
        }
        if (o->mover == 4) {
            object_mode4(o);
            continue;
        }
        if (o->done) {
            continue;
        }
        if (o->mover == 5) {
            o->place = (uint8_t)(o->angle < 0x80 ? 0x80 : 0x40); /* CF/F7FC depth */
        }
        r = o->radius;
        o->angle = (uint8_t)(o->angle + o->angle_step);
        o->x = (int16_t)((uint8_t)(o->centre_x + trig(o->angle + 0x40u, r)));
        o->y = (int16_t)((uint8_t)(o->centre_y + trig(o->angle, o->mover == 5 ? r >> 1 : r)));
        if (!--o->count) {
            o->done = 1;
        }
    }
}

/* The tracks' slides and forwards tick with the movers, before the script. */
static __attribute__((optimize("O2"))) void tracks_mover(CtBattleScript *s)
{
    int t;
    for (t = 0; t < CT_SCRIPT_TRACKS; t++) {
        CtScriptTrack *k = s->track + t;
        k->mv_ticked = 0;
        if (!k->live) {
            continue;
        }
        if (k->mv_on || k->mv_n > 0) {
            if (--k->div) {
                continue;
            }
            k->div = k->rate ? k->rate : 1;
            if (k->mv_n > 0) {
                slide_step(s, t);
            } else if (k->hop_on) {
                int c = role(s, t);
                if (c >= 0) {
                    s->unit[c].oy = 0;
                }
                k->hop_on = 0;
            }
            k->mv_ticked = 1;
            if (k->mv_n <= 0) {
                k->mv_done = 1;
            }
            continue;
        }
        if (k->fwd_on && k->fwd_n > 0) {
            if (--k->div) {
                continue;
            }
            k->div = k->rate ? k->rate : 1;
            forward_service(s, t);
        }
    }
}
