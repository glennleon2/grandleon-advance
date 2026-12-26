/* The animation program's opcodes (C1:4BBE). Part of battle_script.c. */

/* Returns how far to advance; *free_op keeps running ops this frame. */
static int run_op(CtBattleScript *s, int t, uint32_t ip, unsigned op, unsigned len, int *free_op)
{
    CtScriptTrack *k = s->track + t;
    int a1 = len > 1 ? rom(ip + 1) : 0, a2 = len > 2 ? rom(ip + 2) : 0,
        a3 = len > 3 ? rom(ip + 3) : 0, gx, gy, i, n, cs[CT_SCRIPT_UNITS];
    switch (op) {
    case 0x02: /* loop (C1/4D04) */
        if (t >= 8) {
            object_arm(s, t - 8, (unsigned)a1, 2);
            *free_op = 1;
            return (int)len;
        }
        for (i = t; i < CT_SCRIPT_TRACKS; i++) {
            int c = role(s, i);
            if (c < 0) {
                break;
            }
            pose_arm(s, c, (unsigned)a1, 2);
            if (t != 4) {
                break;
            }
        }
        return (int)len;
    case 0x03:
    case 0x04:
    case 0x05:
    case 0x06:
    case 0x26: { /* parking plays */
        int c, hold, wait_all, busy = 0;
        uint8_t *latch;
        *free_op = 0;
        if (t >= 8) {
            CtScriptObject *e = s->object + t - 8;
            if (op == 0x03) {
                if (!e->latch3) {
                    e->latch3 = 1;
                    object_arm(s, t - 8, (unsigned)a1, 1);
                    ++e->visible;
                    return 0;
                }
                if (e->mode) {
                    return 0;
                }
                e->latch3 = 0;
                e->visible = 0;
                return (int)len;
            }
            if (!e->latch4) {
                e->latch4 = (uint8_t)(op == 0x26 ? a2 : 1);
                object_arm(s, t - 8, (unsigned)a1, op == 0x26 ? 2 : 1);
                return 0;
            }
            if (e->mode) {
                return 0;
            }
            e->latch4 = 0;
            return (int)len;
        }
        c = role(s, t);
        if (c < 0) {
            return 0;
        }
        hold = op == 0x03 ? 0 : op == 0x26 ? a2 : 1;
        latch = op == 0x03 ? &s->unit[c].pm_latch : &s->unit[c].pm_hold;
        wait_all = t == 4 && (op == 0x03 || op == 0x26);
        if (!*latch) {
            *latch = (uint8_t)(op == 0x03 ? 1 : hold);
            if (op != 0x03) {
                s->unit[c].pm_hold = (uint8_t)hold;
            }
            for (i = t; i < CT_SCRIPT_TRACKS; i++) {
                int m = role(s, i);
                if (m < 0) {
                    break;
                }
                pose_arm(s, m, (unsigned)a1, 1);
                if (t != 4) {
                    break;
                }
            }
            return 0;
        }
        for (i = t; i < CT_SCRIPT_TRACKS; i++) {
            int m = role(s, i);
            if (m < 0) {
                break;
            }
            if (s->unit[m].pm_mode) {
                busy = 1;
                break;
            }
            if (!wait_all) {
                break;
            }
        }
        if (busy) {
            return 0;
        }
        if (!wait_all) {
            *latch = 0;
            if (op != 0x03) {
                s->unit[c].pm_hold = 0;
            }
        }
        return (int)len;
    }
    case 0x07: { /* the combatant's own speed (C1/4F1A) */
        int c = t < 8 ? role(s, t) : NONE;
        n = t < 8 ? cmbs(s, t, cs) : 0;
        for (i = 0; i < n; ++i) {
            unit_motion_defaults(s->unit + cs[i]);
        }
        if (c >= 0) {
            k->speed = s->unit[c].speed;
            k->rate = s->unit[c].rate;
        }
        return (int)len;
    }
    case 0x08:
    case 0x09:
    case 0x0A:
    case 0x0B:
    case 0x0C:
    case 0x0D:
    case 0x0E:
    case 0x0F: {
        unsigned st = ct_battle_bank_cc[0xF4BC + op - 8],
                 ra = ct_battle_bank_cc[0xF5BC + op - 8]; /* C1/4F54 */
        k->speed = (uint8_t)(st ? st : 1);
        k->rate = (uint8_t)(ra ? ra : 1);
        if (t >= 8) {
            s->object[t - 8].rate = (uint8_t)ra;
            s->object[t - 8].speed = (uint8_t)st;
        } else {
            n = cmbs(s, t, cs);
            for (i = 0; i < n; i++) {
                s->unit[cs[i]].rate = (uint8_t)ra;
                s->unit[cs[i]].speed = (uint8_t)st;
            }
        }
        return (int)len;
    }
    case 0x10:
    case 0x11:
    case 0x99:
    case 0x9B:
    case 0x9D:
    case 0x12:
    case 0x98:
    case 0x9A:
    case 0x9C: {
        int lx, ly;
        get_pos(s, t, &lx, &ly);
        if (op == 0x10) {
            gx = a1;
            gy = a2;
            s->point_x = (uint8_t)gx;
            s->point_y = (uint8_t)gy;
        } else if (op == 0x11 || op == 0x99 || op == 0x9B || op == 0x9D) {
            gx = s->store[0x1E];
            gy = s->store[0x1F];
            s->point_x = (uint8_t)gx;
            s->point_y = (uint8_t)gy;
        } else {
            int mode = op == 0x12 ? a1 : a2;
            k->mv90 = (int8_t)(op == 0x12 ? -1 : a1);
            if (op != 0x12) {
                s->hop90 = (uint8_t)a1;
            }
            if (!resolve(s, t, mode, &gx, &gy)) {
                return (int)len;
            }
        }
        if (op == 0x9C || op == 0x9D) {
            quarter_goal(lx, ly, &gx, &gy);
        }
        slide_arm(s, t, gx, gy);
        if (op == 0x9C || op == 0x9D) {
            k->mv_n = (int16_t)((k->mv_n * 4) & 255);
        }
        if (op == 0x10 || op == 0x11 || op == 0x12) {
            k->hop_on = 0;
        } else {
            hop_arm(s, t, lx, ly, gx, gy, op == 0x98 || op == 0x9A || op == 0x9C ? a1 : s->hop90,
                    op == 0x9A || op == 0x9B);
        }
        k->mv_on = 1;
        k->park_len = (uint8_t)len;
        *free_op = 0;
        return 0;
    }
    case 0x15: { /* homing (C1/521C, mover mode 7) */
        *free_op = 0;
        if (!resolve(s, t, a2, &gx, &gy)) {
            return (int)len;
        }
        if (t >= 8) {
            CtScriptObject *o = s->object + t - 8;
            int lx = o->x & 255, ly = o->y & 255, db, hd;
            if (o->moving) {
                if (o->done) {
                    o->moving = 0;
                    return (int)len;
                }
                return 0;
            }
            db = bearing(lx, ly, gx, gy);
            hd = a1 == 0xFF ? o->head : a1;
            o->m7_head = (uint8_t)hd;
            o->m7_dir = homing_direction((unsigned)hd, (unsigned)db);
            o->divider = 1;
            o->mover = 7;
            o->done = 0;
            o->m7_lock = 0;
            o->goal_x = (uint8_t)gx;
            o->goal_y = (uint8_t)gy;
            o->moving = 1;
            return 0;
        }
        n = t == 4 ? cmbs(s, t, cs) : (role(s, t) >= 0 ? (cs[0] = role(s, t), 1) : 0);
        if (!n) {
            return (int)len;
        }
        for (i = 0; i < n; i++) {
            CtScriptUnit *u = s->unit + cs[i];
            int db, hd;
            if (u->moving) {
                break;
            }
            db = bearing(u->x, u->y, gx, gy);
            hd = a1 == 0xFF ? u->head : a1;
            u->m7_head = (uint8_t)hd;
            u->m7_dir = homing_direction((unsigned)hd, (unsigned)db);
            u->divider = 1;
            u->mode = 7;
            u->done = 0;
            u->m7_lock = 0;
            u->goal_x = (uint8_t)gx;
            u->goal_y = (uint8_t)gy;
            u->moving = 1;
        }
        if (i < n) {
            int still = 0;
            for (; i < n; i++) {
                CtScriptUnit *u = s->unit + cs[i];
                if (u->done) {
                    u->moving = 0;
                } else {
                    ++still;
                }
            }
            if (!still) {
                return (int)len;
            }
        }
        return 0;
    }
    case 0x16:
    case 0x18: { /* walk to a point / a role */
        int c = role(s, t);
        *free_op = 0;
        if (c < 0) {
            return (int)len;
        }
        if (!k->walk_on) {
            if (op == 0x16) {
                gx = a1;
                gy = a2;
            } else {
                int vx, vy;
                if (!resolve(s, t, a1, &vx, &vy)) {
                    return (int)len;
                }
                /* The walker stays where it stands when it is already beside
                   the target, and when there is no route ($92 bit 7, a large
                   foe's cells walled off as the Guardian's are). */
                if (walk_begin(s, t, c, vx, vy) && walk_next(s, t, c)) {
                    k->walk_on = 1;
                    k->mv_on = 1;
                    k->park_len = 0;
                    return 0;
                }
                walk_end(s, t);
                return (int)len;
            }
            k->speed = 2;
            k->rate = 1;
            slide_arm(s, t, gx, gy);
            k->walk_on = 1;
            k->mv_on = 1;
            k->park_len = 0;
            return 0;
        }
        if (k->mv_n > 0) {
            return 0;
        }
        if (op == 0x18 && walk_next(s, t, c)) {
            k->mv_on = 1;
            return 0;
        }
        walk_end(s, t);
        k->walk_on = 0;
        k->mv_on = 0;
        return (int)len;
    }
    case 0x19: /* teleport to a point */
        if (t == 4) {
            n = cmbs(s, t, cs);
            for (i = 0; i < n; i++) {
                s->unit[cs[i]].x = (uint8_t)a1;
                s->unit[cs[i]].y = (uint8_t)a2;
            }
        } else {
            set_pos(s, t, a1, a2);
        }
        *free_op = 0;
        return (int)len;
    case 0x1A:
        set_pos(s, t, s->store[0x1E], s->store[0x1F]);
        return (int)len;
    case 0x1B:
        if (resolve(s, t, a1, &gx, &gy)) {
            set_pos(s, t, gx, gy);
        }
        return (int)len;
    case 0x1C:
        if (t >= 8) {
            int r = role(s, a1);
            s->object[t - 8].link =
                (uint8_t)(a1 < 9 ? (r < 0 ? 0xFF : r) : (((a1 - 9) & 255) | 0x40));
        }
        *free_op = 1;
        return (int)len;
    case 0x1D:
        if (a1 < 8) {
            s->object[a1].link = 0xFF;
        }
        *free_op = 1;
        return (int)len;
    case 0x1E: /* super (C1/56CC) */
        k->ret = ip + len;
        k->ip = 0x0E0000u | bank_load16(ct_battle_bank_ce, (unsigned)a1 * 2);
        *free_op = 1;
        return 0;
    case 0x1F:
        if (k->ret) {
            k->ip = k->ret;
            k->ret = 0;
            return 0;
        }
        return (int)len;
    case 0x20:
        k->pause = (uint8_t)a1;
        return (int)len;
    case 0x21:
        if (!s->store[0x1F]) {
            *free_op = 1;
            if (k->ret) {
                k->ip = k->ret;
                k->ret = 0;
                return 0;
            }
        }
        return (int)len;
    case 0x22:
        if (s->store[a1 & 63] != a2) {
            *free_op = 0;
            return 0;
        }
        return (int)len;
    case 0x23:
        if (s->store[0x1C] != a1) {
            *free_op = 0;
            return 0;
        }
        *free_op = 1;
        return (int)len;
    case 0x24:
        if (s->store[0x1D] != a1) {
            *free_op = 0;
            return 0;
        }
        *free_op = 1;
        return (int)len;
    case 0x25:
        if (a1 >= CT_SCRIPT_UNITS || s->list[a1] == LIST_END) {
            k->live = 0;
            *free_op = 0;
            return 0;
        }
        return (int)len;
    case 0x27:
    case 0x28:
        n = cmbs(s, t, cs);
        for (i = 0; i < n; i++) {
            s->unit[cs[i]].front = op == 0x27;
        }
        return (int)len;
    case 0x29:
    case 0x2A:
        n = cmbs(s, t, cs);
        for (i = 0; i < n; i++) {
            s->unit[cs[i]].hidden =
                (uint8_t)((s->unit[cs[i]].hidden & ~CT_SCRIPT_BLANKED) | (op == 0x29));
        }
        return (int)len;
    case 0x5E:
        if (t < 4 && role(s, t) >= 0) {
            s->unit[role(s, t)].hidden |= CT_SCRIPT_RESERVE;
        }
        return (int)len;
    case 0x5D: /* C1/5CF1: a waiting form takes the field */
        if (t < 4 && role(s, t) >= 0) {
            s->unit[role(s, t)].hidden &= (uint8_t)~CT_SCRIPT_RESERVE;
        }
        return (int)len;
    case 0x2C: /* C1/58AB: a fallen unit is drawn again */
        n = cmbs(s, t, cs);
        for (i = 0; i < n; i++) {
            s->unit[cs[i]].hidden &= (uint8_t)~CT_SCRIPT_FALLEN;
        }
        return (int)len;
    case 0x2B:
        n = cmbs(s, t, cs);
        for (i = 0; i < n; i++) {
            s->unit[cs[i]].ox = s->unit[cs[i]].oy = 0;
        }
        return (int)len;
    case 0x2D:
        s->cfff = 1;
        return (int)len;
    case 0x2E:
        s->cfff = 0;
        return (int)len;
    case 0x30:
        if (a1 < 0x40) {
            s->store[a1] = (uint8_t)a2;
        }
        return (int)len;
    case 0x32:
        s->store[0x1D] = (uint8_t)a1;
        return (int)len;
    case 0x33:
        if (resolve(s, t, a1, &gx, &gy)) {
            s->store[0x1E] = (uint8_t)gx;
            s->store[0x1F] = (uint8_t)gy;
        }
        return (int)len;
    case 0x34:
        s->store[a1 & 63]++;
        return (int)len;
    case 0x35:
        s->store[0x1C]++;
        return (int)len;
    case 0x36:
        s->store[0x1D]++;
        return (int)len;
    case 0x37:
        s->store[a1 & 63]--;
        return (int)len;
    case 0x38:
        s->store[0x1C]--;
        return (int)len;
    case 0x39:
        s->store[0x1D]--;
        return (int)len;
    case 0x3A:
        if (a1 < 0x40) {
            s->store[a1] = (uint8_t)(s->store[a1] + a2);
        }
        return (int)len;
    case 0x3D:
    case 0x3E:
    case 0x3F:
    case 0x40:
    case 0x45:
    case 0x46: {
        int b = op >= 0x45 ? op - 0x41 : op - 0x3D;
        if (resolve(s, t, a1, &gx, &gy)) {
            POINT_X(s, b) = (uint8_t)gx;
            POINT_Y(s, b) = (uint8_t)gy;
        }
        return (int)len;
    }
    case 0x41:
        if (a1 < 0x40 && a2 < 0x40) {
            s->store[a2] = s->store[a1];
        }
        return (int)len;
    case 0x42:
        if (a1 < 0x40) {
            s->store[a1] = s->store[0x1C];
        }
        return (int)len;
    case 0x43:
        s->store[0x1E] = (uint8_t)a2;
        s->store[0x1F] = (uint8_t)a3;
        if (resolve(s, t, a1, &gx, &gy)) {
            s->store[0x1E] = (uint8_t)(gx + a2);
            s->store[0x1F] = (uint8_t)(gy + a3);
        }
        return (int)len;
    case 0x44: {
        int x, y;
        get_pos(s, t, &x, &y);
        s->store[0x1E] = (uint8_t)x;
        s->store[0x1F] = (uint8_t)y;
        return (int)len;
    }
    case 0x47:
    case 0x48:
    case 0x81:
    case 0x82:
    case 0x83:
    case 0x84:
        s->bound[op >= 0x81 ? op - 0x81 : op - 0x43] = (uint8_t)(a1 + 1);
        return (int)len;
    case 0x49:
        if (a1 < 0x40) {
            int v = s->store[a1] + s8(a2);
            s->store[a1] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
        }
        return (int)len;
    case 0x4A: {
        uint8_t v = s->store[0x1C];
        s->store[0x1C] = s->store[0x1D];
        s->store[0x1D] = v;
        return (int)len;
    }
    case 0x50:
    case 0x51:
    case 0x52:
    case 0x53:
    case 0x54:
    case 0x55: /* ShowDamage (C1/5ADB) */
        *free_op = 0;
        if (!s->show) {
            s->show = 1;
            return 0;
        }
        if (s->show == 1) {
            s->show = 2;
            s->show_set = (uint8_t)(op & 7);
            s->popup = 57;
            s->events |= CT_SCRIPT_SHOW;
            return 0;
        }
        if (!s->popup) {
            s->show = 0;
            return (int)len;
        }
        return 0;
    case 0x60:
        palette_record(s, (unsigned)a1, 7);
        return (int)len;
    case 0x61:
    case 0x62:
    case 0x63:
    case 0x64: {
        int c = op - 0x61;
        s->cycle_period[c] = (uint8_t)a1;
        s->cycle_first[c] = (uint8_t)a2;
        s->cycle_last[c] = (uint8_t)a3;
        s->cycle_left[c] = 1;
        s->cycle_on[c] = 1;
        s->cycle_at[c] = 0xFF;
        *free_op = 1;
        return (int)len;
    }
    case 0x65:
    case 0x66:
    case 0x67:
    case 0x68:
        s->cycle_on[op - 0x65] = 0;
        *free_op = 1;
        return (int)len;
    case 0x69:
        flash_set(s, t, (unsigned)a1 + 1);
        return (int)len;
    case 0x6A:
        flash_set(s, t, 0);
        return (int)len;
    case 0x6B: /* C1/5EDF */
        s->glow_on = 1;
        s->glow_period = (uint8_t)a1;
        s->glow_left = 1;
        return (int)len;
    case 0x6C: { /* blink (C1/5F13) */
        *free_op = 0;
        if (!s->store[0]) {
            flash_set(s, t, 0);
            return (int)len;
        }
        if (t >= 8) {
            return (int)len;
        }
        for (i = t == 4 ? 4 : t; i < CT_SCRIPT_TRACKS; i++) {
            int c = role(s, i);
            if (c < 0) {
                break;
            }
            if (s->unit[c].blink_left) {
                --s->unit[c].blink_left;
            } else {
                s->unit[c].blink_left = (uint8_t)a2;
                s->unit[c].blink_on ^= 1;
                if (s->unit[c].blink_on) {
                    flash_set(s, t, (unsigned)a1 + 1);
                    *free_op = 1;
                } else {
                    flash_set(s, t, 0);
                }
                break;
            }
            if (t != 4) {
                break;
            }
        }
        return 0;
    }
    case 0x6D:
        s->glow_on = 0;
        return (int)len; /* C1/5F9A */
    case 0x6E:
        for (i = 0; i < CT_SCRIPT_OBJECTS; i++) {
            ++s->object[i].visible;
        }
        return (int)len;
    case 0x6F:
        for (i = 0; i < CT_SCRIPT_OBJECTS; i++) {
            s->object[i].visible = 0;
        }
        return (int)len;
    case 0x70:
        if (t >= 8) {
            ++s->object[t - 8].visible;
        }
        return (int)len;
    case 0x71:
        if (t >= 8) {
            s->object[t - 8].visible = 0;
        }
        return (int)len;
    case 0x72: { /* facing (C1/5FDE -> C1/75CC) */
        int c = role(s, t), fac = -1, sx, sy, o;
        if (c < 0 && t < 8) {
            return (int)len;
        }
        get_pos(s, t, &sx, &sy);
        if (a1 <= 9) {
            o = role(s, a1);
            if (o >= 0) {
                fac = s->unit[o].facing;
            }
        } else if (a1 <= 0x13) {
            o = role(s, a1 - 10);
            if (o >= 0) {
                fac = face_of(bearing(sx, sy, s->unit[o].x, s->unit[o].y));
            }
        } else if (a1 <= 0x17) {
            fac = a1 - 0x14;
        } else if (a1 == 0x18) {
            fac = face_of(bearing(sx, sy, 0x80, 0x70));
        }
        if (fac >= 0) {
            if (t >= 8) {
                s->object[t - 8].facing = (uint8_t)fac;
            } else {
                set_facing(s, c, (unsigned)fac);
            }
        }
        return (int)len;
    }
    case 0x73:
    case 0x74: {
        int o = t >= 8 ? t - 8 : 0, x = a1 < 16 ? role(s, a1) : NONE;
        s->object[o].attach = (uint8_t)(x < 0 ? 0xFF : x);
        s->object[o].place = (uint8_t)(op == 0x73 ? 0x80 : 0x40);
        return (int)len;
    }
    case 0x75: {
        unsigned src = a1 < 0x0A ? (role(s, a1) >= 0 ? s->unit[role(s, a1)].head : 0)
                                 : s->object[(a1 - 0x0A) & 7].head;
        if (t >= 8) {
            s->object[t - 8].head = (uint8_t)src;
            k->head = (uint8_t)src;
        } else {
            n = t == 4 ? cmbs(s, t, cs) : (role(s, t) >= 0 ? (cs[0] = role(s, t), 1) : 0);
            for (i = 0; i < n; i++) {
                int j;
                s->unit[cs[i]].head = (uint8_t)src;
                for (j = 0; j < CT_SCRIPT_TRACKS; j++) {
                    if (role(s, j) == cs[i]) {
                        s->track[j].head = (uint8_t)src;
                    }
                }
            }
        }
        return (int)len;
    }
    case 0x76: {
        int ax, ay, bx, by;
        if (resolve(s, t, a1, &ax, &ay) && resolve(s, t, a2, &bx, &by)) {
            k->head = bearing(ax, ay, bx, by);
            head_mirror(s, t);
        }
        return (int)len;
    }
    case 0x77:
        k->head = (uint8_t)(k->head + a1);
        head_mirror(s, t);
        return (int)len;
    case 0x78:
    case 0x79:
        sound(s, 0x18 + op - 0x78, (unsigned)a1, 0x80);
        return (int)len;
    case 0x7A:
    case 0x7B: {
        int pan = 0x80;
        if (resolve(s, t, a2, &gx, &gy)) {
            pan = gx;
        }
        sound(s, 0x18 + op - 0x7A, (unsigned)a1, (unsigned)pan);
        return (int)len;
    }
    case 0x7C:
    case 0x7D: { /* the weapon's sounds (C1/61EB) */
        int c = role(s, 0);
        sound(s, 0x18, ct_battle_bank_cd[(op == 0x7C ? 0x6D4C : 0x6DAC) + s->weapon],
              c >= 0 ? s->unit[c].x : 0x80);
        return (int)len;
    }
    case 0x80: { /* C1/621B -> CD/001B: the count byte and n-1 more */
        uint8_t q[16];
        unsigned j;
        for (j = 0; j < len - 1 && j < 16; j++) {
            q[j] = rom(ip + 1 + j);
        }
        battle_program_request(&s->program, q, len - 1);
        return (int)len;
    }
    case 0x85:
        k->head = (uint8_t)a1;
        head_mirror(s, t);
        return (int)len;
    case 0xA2:
    case 0xA8:
    case 0xA9: { /* move forward (C1/69C3 / C1/6AF0) */
        int lx, ly, c = role(s, t);
        if (op == 0xA2 && t == 4) {
            return (int)len;
        }
        get_pos(s, t, &lx, &ly);
        k->fwd_x = (uint8_t)lx;
        k->fwd_y = (uint8_t)ly;
        k->fwd_n = (int16_t)(op == 0xA2 ? 0xFF : a1);
        k->fwd_acc = 0;
        k->fwd_done = 0;
        k->fwd_op = (uint8_t)op;
        k->div = 1;
        if (c >= 0) {
            set_facing(s, c, face_of(k->head));
            if (t < 8) {
                s->unit[c].forward_head = k->head;
            }
        }
        if (t >= 8) {
            CtScriptObject *o = s->object + t - 8;
            o->bearing = k->head;
            o->facing = face_of(k->head);
            o->moving = 1;
            o->mover = 2;
            o->done = 0;
        }
        if (op != 0xA8 && !forward_revisit(s, t)) {
            *free_op = 0;
            return (int)len;
        }
        if (k->fwd_n > 0) {
            k->park_len = (uint8_t)len;
            k->fwd_on = 1;
            *free_op = 0;
            return 0;
        }
        if (t >= 8) {
            s->object[t - 8].moving = 0;
        }
        return (int)len;
    }
    case 0xA4:
    case 0xA5: /* afterimage on / off (C1/691B) */
        n = t < 4 ? (role(s, t) >= 0 ? (cs[0] = role(s, t), 1) : 0) : t < 8 ? cmbs(s, 4, cs) : 0;
        for (i = 0; i < n; i++) {
            CtScriptUnit *u = s->unit + cs[i];
            int j;
            if (op == 0xA4) {
                u->trail_rec = (uint8_t)a1;
                u->trail_draw = (uint8_t)a2;
            }
            u->trail_rec_left = u->trail_draw_left = 1;
            for (j = 0; j < 4; j++) {
                u->trail_x[j] = u->x;
                u->trail_y[j] = u->y;
            }
            u->trail_on = op == 0xA4;
        }
        return (int)len;
    case 0xC0:
    case 0xC1:
    case 0xC2:
    case 0xC3: { /* orbit / ellipse */
        int two = op == 0xC0 || op == 0xC2, omode = op <= 0xC1 ? 3 : 5;
        int oa = rom(ip + 1 + two), ob = rom(ip + 2 + two), oc = rom(ip + 3 + two);
        *free_op = 0;
        if (two) {
            if (resolve(s, t, a1, &gx, &gy)) {
                s->point_x = (uint8_t)gx;
                s->point_y = (uint8_t)gy;
            }
        } else {
            s->point_x = s->store[0x1E];
            s->point_y = s->store[0x1F];
        }
        if (t == 4) {
            int live = -1, done = 0;
            n = cmbs(s, t, cs);
            for (i = 0; i < n; i++) {
                if (s->unit[cs[i]].moving) {
                    live = i;
                    break;
                }
            }
            if (live < 0) {
                for (i = 0; i < n; i++) {
                    int b = ob;
                    orbit_unit_arm(s, cs[i], oa, &b, oc, omode);
                }
                return 0;
            }
            for (i = 0; i < n; i++) {
                if (s->unit[cs[i]].done) {
                    s->unit[cs[i]].moving = 0;
                    ++done;
                }
            }
            return done ? 0 : (int)len;
        }
        if (t < 8) {
            int c = role(s, t);
            if (c < 0) {
                return (int)len;
            }
            if (s->unit[c].moving) {
                if (!s->unit[c].done) {
                    return 0;
                }
                s->unit[c].moving = 0;
                return (int)len;
            }
            orbit_unit_arm(s, c, oa, &ob, oc, omode);
            return 0;
        }
        {
            CtScriptObject *o = s->object + t - 8;
            int bb, sp = k->speed;
            unsigned prod, q;
            if (o->moving) {
                if (!o->done) {
                    return 0;
                }
                o->moving = 0;
                return (int)len;
            }
            bb = ob == 0xFF ? o->head : ob;
            o->speed = (uint8_t)sp;
            o->rate = k->rate;
            o->centre_x = s->point_x;
            o->centre_y = s->point_y;
            if (!(oa & 128)) {
                o->angle = (uint8_t)(bb - sp);
                o->angle_step = (uint8_t)sp;
            } else {
                o->angle = (uint8_t)(bb + sp);
                o->angle_step = (uint8_t)(-sp);
            }
            o->radius = (uint8_t)(oa & 127);
            o->divider = 1;
            o->mover = (uint8_t)omode;
            o->done = 0;
            prod = (unsigned)(0x40 * oc) & 0xFFFF;
            q = sp ? prod / (unsigned)sp : 0xFFFF;
            o->count = (uint16_t)q;
            o->moving = 1;
            return 0;
        }
    }
    case 0xC4:
    case 0xC5: { /* float / land the draw offset */
        int X = op == 0xC4 ? a1 : 0, Y = op == 0xC4 ? a2 : a1;
        *free_op = 0;
        if (t >= 8) {
            return (int)len;
        }
        if (t == 4) {
            int eq = 0;
            n = cmbs(s, t, cs);
            for (i = 0; i < n; i++) {
                if ((uint8_t)s->unit[cs[i]].oy == X) {
                    eq = 1;
                    break;
                }
                s->unit[cs[i]].oy = (int8_t)(s->unit[cs[i]].oy + Y);
            }
            return eq ? (int)len : 0;
        }
        {
            int c = role(s, t);
            if (c < 0) {
                return (int)len;
            }
            if ((uint8_t)s->unit[c].oy == X) {
                return (int)len;
            }
            s->unit[c].oy = (int8_t)(s->unit[c].oy + Y);
            return 0;
        }
    }
    case 0xD0:
    case 0xD1:
        if (t >= 8) {
            return (int)len;
        }
        for (i = t == 4 ? 1 : t; i < CT_SCRIPT_TRACKS; i++) {
            int c = role(s, i);
            if (c < 0) {
                break;
            }
            s->unit[c].shadow = op == 0xD0 ? (uint8_t)(s->unit[c].shadow + 1) : 0;
            if (t != 4) {
                break;
            }
        }
        return (int)len;
    case 0xD2: { /* hop-slide to a point (C1/705A, mode 4) */
        int lx, ly, dx, dy, negx, negy, ax, ay, my, speed = k->speed;
        unsigned ux, uy;
        if (t == 4 || !resolve(s, t, a1, &gx, &gy)) {
            return (int)len;
        }
        get_pos(s, t, &lx, &ly);
        dx = (gx - lx) & 255;
        negx = gx < lx;
        dy = (gy - ly) & 255;
        negy = gy < ly;
        ax = negx ? (-dx) & 255 : dx;
        ay = negy ? (-dy) & 255 : dy;
        ux = (unsigned)(ax << 2) & 0xFFFF;
        uy = (unsigned)(ay << 2) & 0xFFFF;
        if (negx) {
            ux = (0u - ux) & 0xFFFF;
        }
        if (negy) {
            uy = (0u - uy) & 0xFFFF;
        }
        s->mid_x = (uint8_t)(negx ? lx - (ax >> 1) : lx + (ax >> 1));
        my = (negy ? ly - (ay >> 1) : ly + (ay >> 1)) & 255;
        s->mid_y = (uint8_t)(my >= 0x40 ? my - 0x40 : 0);
        s->timer_c = 0x24;
        ux = (ux * (unsigned)speed) & 0xFFFF;
        uy = (uy * (unsigned)speed) & 0xFFFF;
        if (t >= 8) {
            CtScriptObject *o = s->object + t - 8;
            o->x = (int16_t)lx;
            o->y = (int16_t)ly;
            o->base_x = (uint8_t)lx;
            o->base_y = (uint8_t)ly;
            o->speed = (uint8_t)speed;
            o->rate = k->rate;
            o->m4_hop = 0;
            o->bearing = bearing(lx, ly, gx, gy);
            o->facing = face_of(o->bearing);
            o->goal_x = (uint8_t)gx;
            o->goal_y = (uint8_t)gy;
            o->divider = 1;
            o->mover = 4;
            o->done = 0;
            o->m4_near = 0;
            o->sx = (uint16_t)ux;
            o->sy = (uint16_t)uy;
            o->m4_dec = 0xFF;
            o->m4_vel = 0x7FFF;
            o->m4_reset = 0x7FFF;
            o->ax = o->ay = 0;
            o->m4_h = 0;
            o->m4_fall = 0;
            o->moving = 1;
        } else {
            int c = role(s, t);
            CtScriptUnit *u;
            if (c < 0) {
                return (int)len;
            }
            u = s->unit + c;
            u->m4_base_x = (uint8_t)lx;
            u->m4_base_y = (uint8_t)ly;
            u->rate = k->rate;
            u->goal_x = (uint8_t)gx;
            u->goal_y = (uint8_t)gy;
            u->divider = 1;
            u->mode = 4;
            u->done = 0;
            u->m4_once = 0;
            u->m4_sx = (uint16_t)ux;
            u->m4_sy = (uint16_t)uy;
            u->m4_dec = 0xFF;
            u->m4_vel = 0x7FFF;
            u->m4_reset = 0x7FFF;
            u->m4_ax = u->m4_ay = 0;
            u->m4_h = 0;
            u->m4_fall = 0;
        }
        return (int)len;
    }
    case 0xD3: { /* slide to the hop's midpoint (C1/720E) */
        int lx, ly, speed = k->speed;
        unsigned fe, fc;
        s->point_x = s->mid_x;
        s->point_y = s->mid_y;
        if (t == 4) {
            return (int)len;
        }
        gx = s->mid_x;
        gy = s->mid_y;
        get_pos(s, t, &lx, &ly);
        {
            int dx = absolute(gx - lx), dy = absolute(gy - ly);
            s->timer_e = (uint16_t)(dx >= dy ? dx : dy);
        }
        if (t >= 8) {
            CtScriptObject *o = s->object + t - 8;
            uint16_t sx, sy;
            int cnt = slide_steps(lx, ly, gx, gy, speed, &sx, &sy);
            o->m0_left = (uint8_t)cnt;
            o->sx = sx;
            o->sy = sy;
            o->bearing = o->head = bearing(lx, ly, gx, gy);
            o->facing = face_of(o->bearing);
            o->goal_x = (uint8_t)gx;
            o->goal_y = (uint8_t)gy;
            o->divider = 1;
            o->mover = 0;
            o->done = 0;
            o->base_x = (uint8_t)lx;
            o->base_y = (uint8_t)ly;
            o->ax = o->ay = 0;
            o->speed = (uint8_t)speed;
            o->rate = k->rate;
        } else {
            int c = role(s, t);
            if (c < 0) {
                return (int)len;
            }
            slide_arm(s, t, gx, gy);
            s->unit[c].moving = 0;
        }
        fe = speed ? s->timer_e / (unsigned)(speed & 255) : 0xFFFF;
        fc = s->timer_c; /* C1/7313 */
        if (fc >= fe) {
            s->timer_e = (uint16_t)(fc - fe);
            s->timer_c = 0;
        } else {
            s->timer_c = (uint16_t)(fe - fc);
            s->timer_e = 0;
        }
        return (int)len;
    }
    case 0xD4:
    case 0xD5:
    case 0xD6: { /* wait for the move */
        *free_op = 0;
        if (op != 0xD6) {
            uint16_t *v = op == 0xD4 ? &s->timer_c : &s->timer_e;
            if (*v) {
                --*v;
                return 0;
            }
        }
        if (t >= 8) {
            CtScriptObject *o = s->object + t - 8;
            o->moving = 1;
            if (!o->done) {
                return 0;
            }
            o->moving = 0;
            o->done = 0;
            return (int)len;
        }
        if (t != 4) {
            int c = role(s, t), busy = k->mv_n > 0 || k->fwd_n > 0 || k->hop_on;
            if (c >= 0) {
                CtScriptUnit *u = s->unit + c;
                u->moving = 1;
                if ((u->mode == 3 || u->mode == 4 || u->mode == 5 || u->mode == 7) && !u->done) {
                    busy = 1;
                }
            }
            if (busy) {
                return 0;
            }
            if (c >= 0) {
                s->unit[c].moving = 0;
                s->unit[c].done = 0;
            }
        }
        return (int)len;
    }
    case 0xD7: { /* store a point nn steps toward tt (C1/740B) */
        int lx, ly;
        uint16_t ux, uy;
        unsigned dx, dy, dom;
        if (t == 4 || !resolve(s, t, a2, &gx, &gy)) {
            return (int)len;
        }
        get_pos(s, t, &lx, &ly);
        slide_steps(lx, ly, gx, gy, 1, &ux, &uy);
        dx = absolute(gx - lx) & 255;
        dy = absolute(gy - ly) & 255;
        dom = dx >= dy ? dx : dy;
        if ((unsigned)a1 >= dom) {
            s->store[0x1E] = 0;
            s->store[0x1F] = 0;
        } else {
            unsigned x = 0, y = 0, m = (unsigned)a1;
            do {
                x = (x + ux) & 0xFFFF;
                y = (y + uy) & 0xFFFF;
                m = (m - 1) & 255;
            } while (m);
            s->store[0x1E] = (uint8_t)(lx + (x >> 8));
            s->store[0x1F] = (uint8_t)(ly + (y >> 8));
        }
        return (int)len;
    }
    case 0xD8: /* shake (C1/74B4, mode 6) */
        n = cmbs(s, t, cs);
        for (i = 0; i < n; i++) {
            CtScriptUnit *u = s->unit + cs[i];
            u->shake_radius = (uint8_t)a1;
            u->shake_period = (uint8_t)a2;
            u->shake_left = (uint8_t)(a3 + 1);
            u->shake_tick = 1;
            u->shake_rest = 1;
            u->rate = 1;
            u->divider = 1;
            u->mode = 6;
            u->moving = 1;
        }
        *free_op = 0;
        return (int)len;
    case 0xD9:
    case 0xDA:
        if (t >= 8) {
            s->object[t - 8].attr = (uint8_t)(op == 0xD9 ? a1 : s->object_attr);
            return (int)len;
        } /* C1/75AD: $AB57 */
        for (i = t == 4 ? 4 : t; i < CT_SCRIPT_TRACKS; i++) {
            int c = role(s, i);
            if (c < 0) {
                break;
            }
            s->unit[c].priority =
                (uint8_t)((op == 0xD9 ? a1 : s->object_attr) | CT_SCRIPT_PRIORITY_SET);
            if (t != 4) {
                break;
            }
        }
        return (int)len;
    case 0x5F:
    case 0x31:
    case 0x3B:
    case 0x3C:
    case 0x4D:
    case 0x4E:
    case 0x4F:
    default:
        return (int)len; /* inert here; named by the census */
    }
}

CtScriptPointMap *battle_script_point_map;
