/* The enemies: targets, AI steps and movement. Part of battle.c. */

static int enemy_target(CtBattle *b, const EventVm *v, unsigned actor, unsigned selector)
{
    unsigned t = target(b, v, actor, 0, 3, selector), tries;
    if (selector == 3) {
        return (int)actor;
    }
    if (!selector) {
        return BATTLE_NONE; /* AC46 cleared both source lists. */
    }
    if (selector == 1 || selector == 2 || selector == 0x15 || selector == 0x16) {
        unsigned i, first = selector < 3 ? 0 : 3, end = selector == 1 ? 3 : 11;
        for (i = first; i < end; i++) {
            if (live(b->units + i) && (selector != 0x15 || i != actor)) {
                return (int)i;
            }
        }
        return BATTLE_NONE;
    }
    if (selector >= 0x27 && selector <= 0x2E) {
        return (int)(selector - 0x24);
    }
    if (selector >= 0x30 && selector <= 0x36) {
        return (int)(selector - 0x30);
    }
    if (selector == 4) {
        unsigned last = b->units[actor].last_attacker;
        return last < 11 ? (int)last : BATTLE_NONE;
    }
    if (selector == 7) {
        unsigned i, best = 0;
        t = BATTLE_NONE;
        for (i = 0; i < 3; i++) {
            if (live(b->units + i)) {
                unsigned d =
                    distance(v->actors + b->units[actor].actor, v->actors + b->units[i].actor);
                if (t == BATTLE_NONE || d >= best) {
                    t = i;
                    best = d;
                }
            }
        }
    }
    if (selector == 8) {
        /* C1/A508: seat0 is only the default; source compares seats1/2. */
        unsigned i, best = 0x7FFF;
        t = 0;
        for (i = 1; i < 3; i++) {
            if (live(b->units + i) && b->units[i].stats.hp < best) {
                best = b->units[i].stats.hp;
                t = i;
            }
        }
    }
    if (selector == 0x17 || selector == 0x18 || selector == 0x19 || selector == 0x26 ||
        selector == 0x38) {
        unsigned i, best = selector == 0x18 ? 0 : 0xFFFF, count = 0, choices[8];
        t = BATTLE_NONE;
        for (i = 3; i < 11; i++) {
            if (live(b->units + i) &&
                (!(selector == 0x17 || selector == 0x26 || selector == 0x38) || i != actor)) {
                unsigned value = selector == 0x19 || selector == 0x26
                                     ? b->units[i].stats.hp
                                     : (uint16_t)distance(v->actors + b->units[actor].actor,
                                                          v->actors + b->units[i].actor);
                choices[count++] = i;
                if (t == BATTLE_NONE || (selector == 0x18                       ? value >= best
                                         : selector == 0x19 || selector == 0x26 ? value < best
                                                                                : value <= best)) {
                    t = i;
                    best = value;
                }
            }
        }
        if (selector == 0x18 && t == actor) {
            t = BATTLE_NONE;
        }
        if (selector == 0x38 && count) {
            t = choices[count < 2 ? 0 : battle_math_random(&b->rng, (uint8_t)count, 0)];
        }
    }
    if (selector == 0x37) {
        unsigned i, best = b->units[0].stats.hp;
        t = 0;
        for (i = 1; i < 3; i++) {
            if (b->units[i].stats.hp >= best) {
                best = b->units[i].stats.hp;
                t = i;
            }
        }
    }
    if (selector == 0x0E || selector == 0x0F || selector == 0x10) {
        unsigned i, mask = selector == 0x0E ? 2 : selector == 0x0F ? 128 : 4;
        for (i = 0; i < 3; i++) {
            if (live(b->units + i) && (b->units[i].stats.ailments & mask)) {
                return (int)i;
            }
        }
        return BATTLE_NONE;
    }
    if (selector != 5 || t == BATTLE_NONE) {
        return (int)t;
    }
    /* Draw once when committing the AI entry. Counters may overwrite the
       interpreter's operand scratch, but cannot redraw a planned turn. */
    for (tries = 0; tries < 256; tries++) {
        unsigned roll = battle_math_random(&b->rng, 99, 0);
        t = roll < 33 ? 0 : roll < 66 ? 1 : 2;
        if (live(b->units + t)) {
            return (int)t;
        }
    }
    return BATTLE_NONE;
}

typedef struct BattleAiView {
    CtBattle *battle;
    const EventVm *vm;
    unsigned actor;
} BattleAiView;

static const CtBattleStats *ai_stats(void *context, unsigned seat)
{
    BattleAiView *view = context;
    return seat < 11 ? &view->battle->units[seat].stats : 0;
}

static int ai_target(void *context, unsigned selector)
{
    BattleAiView *view = context;
    /* List/ring selectors require their separate source reduction machine.
       Do not silently borrow the nearest PC for a condition. */
    if (selector == 4 || selector == 5 || selector == 6 || selector == 7 || selector == 8 ||
        (selector >= 0x0E && selector <= 0x10) || (selector >= 0x17 && selector <= 0x19) ||
        selector == 0x26 || (selector >= 0x27 && selector <= 0x2E) ||
        (selector >= 0x30 && selector <= 0x38)) {
        return enemy_target(view->battle, view->vm, view->actor, selector);
    }
    return -1;
}

static int ai_next(CtBattle *b, const EventVm *v, unsigned actor, int counter)
{
    BattleAiView view = {b, v, actor};
    CtBattleAiHost host;
    unsigned i;
    host.context = &view;
    host.stats = ai_stats;
    host.target = ai_target;
    host.living = 0;
    for (i = 0; i < 11; i++) {
        if (live(b->units + i)) {
            host.living |= 1u << i;
        }
    }
    return ct_battle_ai_next_host(&b->units[actor].ai, counter, &host);
}

static void ai_context(CtBattle *b, const EventVm *v, unsigned actor)
{
    unsigned i, pcs = 0, pa = 0, ea = 0, other = 0, enemies = 0,
                last = b->units[actor].last_attacker;
    uint32_t reaction = UINT32_MAX;
    for (i = 0; i < 11; i++) {
        if (live(b->units + i)) {
            if (i < 3) {
                pcs++;
                pa |= b->units[i].stats.ailments;
            } else {
                enemies++;
                ea |= b->units[i].stats.ailments;
                if (enemy_identity(b->units + i) != enemy_identity(b->units + actor)) {
                    other = 1;
                }
            }
        }
    }
    if (last < 3 && live(b->units + last)) {
        reaction = distance(v->actors + b->units[actor].actor, v->actors + b->units[last].actor);
    }
    /* Native DS1B counts present party seats, including incapacitated ones. */
    if (added_enemy(b->units + actor)) {
        pcs = 0;
        for (i = 0; i < 3; i++) {
            if (b->units[i].present) {
                ++pcs;
            }
        }
    }
    ct_battle_ai_context(&b->units[actor].ai, &b->rng, pcs, pa, ea, other, enemies, reaction);
    for (i = 3; i < 11; i++) {
        b->enemy_ids[i - 3] = live(b->units + i) ? enemy_identity(b->units + i) : 255;
    }
    ct_battle_ai_roster(&b->units[actor].ai, b->enemy_ids);
    ct_battle_ai_self(&b->units[actor].ai, &b->units[actor].stats, (uint8_t)(actor - 3));
    {
        unsigned near = (unsigned)enemy_target(b, v, actor, 0x17),
                 far = (unsigned)enemy_target(b, v, actor, 0x18);
        const EventActor *a = v->actors + b->units[actor].actor;
        ct_battle_ai_spatial(
            &b->units[actor].ai, (uint8_t)(a->x - b->arena_x), (uint8_t)(a->y - b->arena_y),
            near < 11 ? enemy_identity(b->units + near) : 255,
            far < 11 ? enemy_identity(b->units + far) : 255,
            near < 11 ? distance(a, v->actors + b->units[near].actor) : UINT32_MAX);
    }
}

static void enemy_co_targets(CtBattle *b, const EventVm *v, unsigned actor, unsigned first,
                             unsigned second)
{
    unsigned k, selectors[2];
    selectors[0] = first;
    selectors[1] = second;
    /* C1/9A7D: zero skips a role; each other selector is resolved at the
       turn, after the primary target was committed. These are animation
       co-actors, not additional damage victims or ATB participants. */
    for (k = 0; k < 2; k++) {
        unsigned seat = selectors[k]
                            ? redirect(b, (unsigned)enemy_target(b, v, actor, selectors[k]))
                            : BATTLE_NONE;
        b->enemy_co_actor[k] = (uint8_t)(seat < 11 && live(b->units + seat) ? seat : BATTLE_NONE);
    }
}

/* Runs an enemy's own animation script, behind its message if it has one. */
static void enemy_script_action(CtBattle *b, EventVm *v, unsigned actor, unsigned victim,
                                unsigned kind, unsigned animation, unsigned message, int counter)
{
    b->enemy_co_actor[0] = b->enemy_co_actor[1] = BATTLE_NONE;
    b->action_counter = (uint8_t)counter;
    if (!announce(b, v, actor, victim, kind, animation, message)) {
        start_action(b, v, actor, victim, kind, animation);
    }
}

static int enemy_transform(CtBattle *b, EventVm *v, unsigned actor, unsigned id, unsigned animation,
                           unsigned reset, int counter)
{
    CtBattleUnit *from = b->units + actor;
    unsigned seat;
    /* C1/9B8D scans hidden formation seats; it does not create enemies or
       turn an arbitrary living id into another record. A used seat may only
       be swapped back with its original actor, through AE6D's pair. */
    for (seat = 3; seat < 11; seat++) {
        CtBattleUnit *to = b->units + seat;
        unsigned swap;
        if (!to->present || to->id != id || !to->hidden ||
            (to->forwarding != seat && to->forwarding != actor)) {
            continue;
        }
        from->hidden = 1;
        from->planned = 0;
        from->counter = 0;
        from->movement.active = 0;
        to->hidden = 0;
        to->planned = 0;
        to->counter = 0;
        swap = to->forwarding;
        to->forwarding = from->forwarding;
        from->forwarding = (uint8_t)swap;
        if (reset) {
            enemy_stats_reset(to);
        } else {
            to->stats.hp = from->stats.hp;
        }
        battle_math_atb_finish(&to->atb, &to->stats);
        battle_math_atb_finish(&from->atb, &from->stats);
        pose(b, v, seat, 3);
        b->hit_set = (uint16_t)(1u << seat);
        enemy_script_action(b, v, actor, seat, BATTLE_ACTION_FORM_CHANGE, animation, 0, counter);
        ++b->revision;
        return 1;
    }
    /* Source AF24=2: no replacement means no turn and no cursor step. */
    return 0;
}

static int enemy_revive(CtBattle *b, EventVm *v, unsigned actor, unsigned mode, unsigned animation,
                        unsigned message, int counter)
{
    unsigned i, first = BATTLE_NONE;
    uint16_t revived = 0;
    /* C1/9E98: formation ids survive death. Hidden forms are excluded;
       a fresh source stat block precedes the requested HP fraction. */
    for (i = 3; i < 11; i++) {
        CtBattleUnit *u = b->units + i;
        EventActor *a;
        unsigned turns, cls, action;
        /* An added boss's spent Soul Link survives its own revival. */
        unsigned link_spent = added_enemy(u) && u->stats.vigor == CT_SANCTUM_LINK_SPENT;
        if (!u->present || u->hidden || u->stats.hp || (u->loot_taken & ENEMY_ROSTER_REMOVED)) {
            continue;
        }
        turns = u->ai.turn_count;
        cls = u->ai.reaction_class;
        action = u->ai.reaction_action;
        enemy_stats_reset(u);
        if (link_spent) {
            u->stats.vigor = CT_SANCTUM_LINK_SPENT;
        }
        if (mode == 1) {
            u->stats.hp >>= 1;
        } else if (mode == 2) {
            u->stats.hp >>= 2;
        } else if (mode == 3) {
            u->stats.hp = 1;
        }
        enemy_ai_reset(u);
        u->ai.turn_count = (uint8_t)turns;
        ct_battle_ai_reaction(&u->ai, (uint8_t)cls, (uint8_t)action);
        u->planned = u->counter = u->flash = u->hurt = u->popup = 0;
        u->atb.reload = battle_math_reload(u->stats.speed, v->system[SAVED_BATTLE_OPTIONS] & 7,
                                           &ct_battle_reload[0][0]);
        battle_math_atb_finish(&u->atb, &u->stats);
        a = v->actors + u->actor;
        a->dead = a->visible = 0;
        u->movement.active = 0;
        pose(b, v, i, 3);
        b->dying &= (uint16_t)~(1u << i);
        b->defeated &= (uint8_t)~(1u << (i - 3));
        if (b->death_actor == i) {
            b->death_actor = BATTLE_NONE;
        }
        revived |= (uint16_t)(1u << i);
        if (first == BATTLE_NONE) {
            first = i;
        }
    }
    if (!revived) {
        return 0;
    }
    b->hit_set = revived;
    enemy_script_action(b, v, actor, first, BATTLE_ACTION_REVIVAL, animation, message, counter);
    ++b->revision;
    return 1;
}

/* C1:9CD5 clears both AF02 and AF0D: a scripted disappearance removes
   the reward identity as well as the live enemy. Keep the actor for its effect.
   The high loot-state bit retains that removed identity without another buffer. */
static void enemy_scripted_death(CtBattle *battle_state, unsigned actor)
{
    CtBattleUnit *unit = battle_state->units + actor;
    unsigned mask = 1u << (actor - BATTLE_PARTY_SEATS);

    if ((battle_state->defeated & mask) && !(unit->loot_taken & ENEMY_ROSTER_REMOVED)) {
        const uint8_t *rewards = enemy_rewards(unit);

        battle_state->reward_xp -= ct_battle_u16(rewards);
        battle_state->reward_gold -= ct_battle_u16(rewards + 2);
        battle_state->reward_tp -= rewards[6];
    }
    unit->stats.hp = 0;
    unit->loot_taken |= ENEMY_ROSTER_REMOVED;
}

static void enemy_depart(CtBattle *b, EventVm *v, unsigned actor, unsigned op, unsigned animation,
                         unsigned message, int counter)
{
    CtBattleUnit *u = b->units + actor;
    if (op == 0x0A) {
        enemy_scripted_death(b, actor);
    }
    u->stats.status |= 0x80; /* C1:9C6F preserves curHP on departure. */
    u->planned = u->queued = u->counter = u->ai.dying = 0;
    u->movement.active = 0;
    enemy_script_action(b, v, actor, actor, op == 0x0A ? 4 : 5, animation, message, counter);
}
#ifdef CTA_BOSS_PROBE
volatile uint32_t g_force_tech;
#endif
/* C1:B4AA: a confused enemy plans from the shared script at CC:8D1E in place
   of its own: one of four attacks, two on the nearest party member and two on
   the nearest other enemy. */
static int enemy_next(CtBattle *b, const EventVm *v, unsigned seat)
{
    enum { CONFUSED_SCRIPT = 0x8D1E };

    CtBattleAi *ai = &b->units[seat].ai;
    const uint8_t *own_bank = ai->bank;
    uint16_t own_start = ai->start;
    int result;

    if (b->units[seat].stats.ailments & CONFUSED) {
        ai->bank = ct_battle_bank_cc;
        ai->start = CONFUSED_SCRIPT;
    }
    result = ai_next(b, v, seat, 0);
    ai->bank = own_bank;
    ai->start = own_start;
    return result;
}

static int enemy_plan(CtBattle *b, EventVm *v, unsigned i)
{
    CtBattleUnit *u = b->units + i;
    unsigned t;
    int rc;
    if (u->planned) {
        return 1;
    }
    t = target(b, v, i, 0, 3, 6);
    if (t == BATTLE_NONE) {
        return 0;
    }
    ct_battle_ai_set_distance(&u->ai,
                              distance(v->actors + u->actor, v->actors + b->units[t].actor));
    ai_context(b, v, i);
    rc = enemy_next(b, v, i);
    if (rc < 0) {
        fault(b, u->ai.op);
        return 0;
    }
#ifdef CTA_BOSS_PROBE
    {
        extern volatile uint32_t g_force_tech;
        if (g_force_tech && rc > 0 && (u->ai.op == 2 || u->ai.op == 0x12 || u->ai.op == 0x15) &&
            u->id == (g_force_tech >> 16)) {
            u->ai.op = 2;
            u->ai.args[0] = (uint8_t)g_force_tech;
            u->ai.args[1] = 5;
            u->ai.args[2] = u->ai.args[3] = 0;
            u->ai.args[4] = (uint8_t)(g_force_tech >> 8);
        }
    }
#endif
    u->planned = 1;
    u->planned_op = rc ? u->ai.op : 0x0F;
    u->planned_arg = u->ai.args[0];
    /* C1/9B2A: a tech record's last byte is the message it posts. */
    u->planned_message = (uint8_t)(!rc                ? 0
                                   : u->ai.op == 2    ? u->ai.args[4]
                                   : u->ai.op == 0x0D ? u->ai.args[1]
                                   : u->ai.op == 0x0F ? u->ai.args[0]
                                                      : 0);
    u->planned_co_target[0] =
        (uint8_t)(rc && (u->ai.op == 2 || u->ai.op == 0x12 || u->ai.op == 0x15) ? u->ai.args[2]
                                                                                : 0);
    u->planned_co_target[1] =
        (uint8_t)(rc && (u->ai.op == 2 || u->ai.op == 0x12 || u->ai.op == 0x15) ? u->ai.args[3]
                                                                                : 0);
    if (rc && (u->ai.op == 0x11 || u->ai.op == 0x14 || u->ai.op == 0x12 || u->ai.op == 0x15)) {
        unsigned k, tech = u->ai.op == 0x12 || u->ai.op == 0x15;
        for (k = 0; k < (tech ? 10u : 8u); k++) {
            u->planned_stats[k] = u->ai.args[k + (tech ? 4 : 0)];
        }
        u->planned_message = u->ai.args[tech ? 14 : 8];
        u->planned_target = (uint8_t)(tech ? u->tech_target : i);
        return 1;
    }
    if (rc && (u->ai.op == 0x0B || u->ai.op == 0x0C)) {
        u->planned_target = u->ai.args[1];
        u->planned_co_target[0] = u->ai.args[2];
        u->planned_message = u->ai.args[u->ai.op == 0x0B ? 3 : 2];
        return 1;
    }
    if (rc && (u->ai.op == 9 || u->ai.op == 0x0A)) {
        u->planned_message = u->ai.op == 0x0A ? u->ai.args[1] : 0;
        u->planned_target = (uint8_t)i;
        return 1;
    }
    if (rc && u->ai.op == 0x16) {
        unsigned k;
        for (k = 0; k < 8; k++) {
            u->planned_stats[k] = u->ai.args[k + 2];
        }
        u->planned_target = u->ai.args[1];
        u->planned_message = u->ai.args[10];
        return 1;
    }
    if (rc && u->ai.op == 7) {
        u->planned_co_target[0] = u->ai.args[1]; /* the animation */
        u->planned_target = u->ai.args[2];
        return 1;
    }
    if (rc && u->ai.op == 0x10) {
        u->planned_target = u->ai.args[1];
        u->planned_message = u->ai.args[2];
        return 1;
    }
    if (rc && u->ai.op != 0x0D && u->ai.op != 0x0F) {
        t = (unsigned)enemy_target(b, v, i, u->ai.args[1]);
        if (t == BATTLE_NONE) {
            u->planned_op = 0;
            u->planned_target = 0;
            return 1;
        }
        if (u->ai.op == 0 || u->ai.op == 1) {
            unsigned mode = u->ai.args[2];
            if (!battle_anim_enemy_arm(&u->movement, (uint8_t)mode)) {
                fault(b, mode);
                return 0;
            }
        }
    }
    u->planned_target = (uint8_t)t;
    if (rc && u->ai.op == 2) {
        u->tech_target = (uint8_t)t;
    }
    return 1;
}

typedef struct BattleMoveContext {
    CtBattle *battle;
    EventVm *vm;
    int hit_wall; /* the room, not a body, stopped the last step */
} BattleMoveContext;

static void move_extent(const EventActor *a, int *x, int *y)
{
    const uint8_t *record = battle_enemy_record(a->sprite);
    *x = *y = 8;
    if (record) {
        *x = record[7];
        *y = record[8];
    }
}

/* C1/285A + C1/2926: every 16x16 cell of $7BFD under the projected body
   box (foot x +- E4 byte 7, foot y - byte 8 to foot y + 8, clamped to the
   arena) must be open. CC/E46D's template walls the two outer columns and
   rows of the 16x16 grid; the rest are the field's tiles. $7BFD bit 7
   ($2A23) is waived only by movement modes 03/0C/0F ($9875). */
static int arena_blocked(BattleMoveContext *c, const EventActor *a, int x, int y, int crosses_wall)
{
    CtBattle *b = c->battle;
    int ex, ey, fx = (x - b->arena_x) & 255, fy = (y - b->arena_y) & 255, l, r, t, bt, row, col;
    move_extent(a, &ex, &ey);
    l = fx - ex;
    if (!(fx & 128) && l < 0) {
        l = 0;
    }
    l &= 255;
    r = fx + ex;
    if ((fx & 128) && r > 255) {
        r = 255;
    }
    r &= 255;
    t = fy - ey;
    if (!(fy & 128) && t < 0) {
        t = 0;
    }
    t &= 255;
    bt = (fy + (c->vm->system[SAVED_BATTLE_FLAGS] & 4 ? 0 : 8)) & 255;
    for (row = t >> 4; row <= bt >> 4; row++) {
        for (col = l >> 4; col <= r >> 4; col++) {
            if (row < 2 || row >= 13 || col < 2 || col >= 14) {
                return 1;
            }
            unsigned flags = b->movement_blocked
                                 ? (unsigned)b->movement_blocked(b->movement_context, a,
                                                                 ((b->arena_x >> 4) + col) * 16,
                                                                 ((b->arena_y >> 4) + row) * 16)
                                 : 0;
            if ((flags & CT_BATTLE_MOVE_SOLID) ||
                ((flags & CT_BATTLE_MOVE_WALL) && !crosses_wall)) {
                return 1;
            }
        }
    }
    return 0;
}

static int movement_blocked(void *context, const EventActor *a, int x, int y)
{
    BattleMoveContext *c = context;
    CtBattle *b = c->battle;
    unsigned i;
    int ex, ey;
    int crosses_wall = 0;
    for (i = 3; i < BATTLE_UNITS; ++i) {
        if (b->units[i].present && c->vm->actors + b->units[i].actor == a) {
            unsigned mode = b->units[i].movement.mode;
            crosses_wall = mode == 3 || mode == 0x0C || mode == 0x0F;
            break;
        }
    }
    if (arena_blocked(c, a, x, y, crosses_wall)) {
        c->hit_wall = 1;
        return 1;
    }
    if (crosses_wall) {
        return 0;
    }
    move_extent(a, &ex, &ey);
    for (i = 0; i < 11; i++) {
        if (live(b->units + i)) {
            const EventActor *other = c->vm->actors + b->units[i].actor;
            const uint8_t *record;
            int ox, oy, by;
            if (other == a || !other->visible) {
                continue;
            }
            /* E4 record bit7 means airborne: C1:28C2 skips its body. */
            record = battle_enemy_record(other->sprite);
            if (record && (record[4] & 128)) {
                continue;
            }
            move_extent(other, &ox, &oy);
            by = (int)((other->fixed_y + 1) / 16);
            if (x - ex <= other->x + ox && x + ex >= other->x - ox && y - ey <= by + 8 &&
                y + 8 >= by - oy) {
                return 1;
            }
        }
    }
    return 0;
}

/* CF:F978 advances an armed segment during main-loop waits as well. */
static void enemy_segment_step(CtBattle *battle, EventVm *events)
{
    unsigned seat;

    for (seat = BATTLE_PARTY_SEATS; seat < BATTLE_UNITS; ++seat) {
        CtBattleUnit *unit = battle->units + seat;

        if (unit->present) {
            battle_anim_enemy_step(&unit->movement, events->actors + unit->actor);
        }
    }
}

/* DIV-052: C1:379A turns a walk that a wall stops aside and tries again, for good when
   the wall stands between the enemy and its target. The legs of Zombor never reach a
   member behind the rail of the bridge, and their turn never comes. An enemy whose gauge
   is full strikes from where it stands once the wall has held it for WALL_WAIT_FRAMES. */
static void wall_wait_tick(CtBattleUnit *u, const EventActor *target, int hit_wall)
{
    enum { WALK_TO_TARGET = 1, WALL_WAIT_FRAMES = 240 };

    if (u->movement.mode != WALK_TO_TARGET || u->movement.arrived ||
        u->atb.phase != CT_ATB_READY) {
        u->wall_wait = 0;
        return;
    }
    if (!hit_wall && !u->wall_wait) {
        return;
    }
    if (++u->wall_wait > WALL_WAIT_FRAMES) {
        u->wall_wait = 0;
        battle_anim_enemy_arrive(&u->movement, target);
    }
}

/* C1:3364-3405: a new movement mode only reloads the pose tables. The timer
   and the cursor run on, so the shown pose changes at the next expiry, and
   arriving keeps the mode's window. A pose that has stopped starts afresh. */
static void enemy_idle_window(CtBattleUnit *u, EventActor *a, unsigned window)
{
    if (u->pose.mode == CT_POSE_LOOP) {
        u->pose.window = (uint16_t)window;
        return;
    }
    battle_anim_pose_begin(&u->pose, a, (uint16_t)window, CT_POSE_LOOP);
    battle_anim_idle_tick(&u->pose, a);
}

static void enemy_movement(CtBattle *b, EventVm *v, int lost)
{
    BattleMoveContext context = {b, v, 0};
    unsigned i;
    /* The modes reach $974A 15 frames into the fight (measured); until then the
       handlers count but do nothing. */
    if (b->idle_frames < 15) {
        ++b->idle_frames;
    }
    for (i = 3; i < 11; i++) {
        if (live(b->units + i)) {
            CtBattleUnit *u = b->units + i;
            EventActor *a = v->actors + u->actor;
            const EventActor *t;
            unsigned win;
            if (u->stats.ailments & 0x82) {
                continue;
            }
            if (!enemy_plan(b, v, i) || b->phase != BATTLE_RUNNING) {
                return;
            }
            if (!u->movement.period) {
                continue;
            }
            if (u->planned_op == 7 || u->planned_op == 0x10 || u->planned_op == 0x0B ||
                u->planned_op == 0x0C || u->planned_op == 0x11 || u->planned_op == 0x14) {
                continue;
            }
            {
                unsigned target_seat = redirect(b, u->planned_target);
                if (target_seat >= 11 || !live(b->units + target_seat)) {
                    if (u->movement.mode != 0x19) {
                        continue;
                    }
                    t = 0;
                } else {
                    t = v->actors + b->units[target_seat].actor;
                }
            }
            if (u->movement.mode == 0x19) {
                u->movement.reference_x = (int16_t)(b->arena_x + 0x80);
                u->movement.reference_y = (int16_t)(b->arena_y + 0x70);
            }
            u->movement.clock = (uint8_t)(lost ? 4 : 0); /* the handler rests on the lost frame */
            u->movement.deferred = (uint8_t)(b->idle_frames < 15);
            context.hit_wall = 0;
            battle_anim_enemy_tick(&u->movement, a, t, movement_blocked, &context);
            wall_wait_tick(u, t, context.hit_wall);
            win = battle_stats_enemy_idle_window(u->movement.mode);
            if (!u->hurt && u->pose.window != win) {
                enemy_idle_window(u, a, win);
            }
        }
    }
}

/* Config cursor memory, per character across battles: the last command
   (Save Battle Cursor, $2991 bit 6) and the last Tech, Item and Combo
   entries (Save Skill/Item Cursor, $2991 bit 7). Off, menus open at their
   first entry. */
static uint8_t cursor_memory[7][4];
