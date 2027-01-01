/* The turn loop and the attract demo's fights. Part of battle.c. */

/* Whether the last battle is won and its closing effect has begun: the party stands as it
   fought, with no windows and no shimmer of a status. */
int battle_core_falls(const CtBattle *b)
{
    return b->core.on && b->phase == BATTLE_VICTORY && b->result_fx_stage != BATTLE_RESULT_FX_OFF;
}

static void core_party_still(CtBattle *b, EventVm *v)
{
    if (!(b->animation_events & BATTLE_EVENT_RESULT_FADE)) {
        return;
    }
    for (unsigned seat = 0; seat < BATTLE_PARTY_SEATS; ++seat) {
        if (b->units[seat].present) {
            status_colours_restore(b, v, seat);
        }
    }
}

/* The last battle's vortex, after the frame's palette records and effect program. */
static void core_tick(CtBattle *b, EventVm *v)
{
    enum { FIRST_RECORD = 8, RECORDS_END = 12, SCRIPT_BUSY = 0x1B, CORE_SEAT = 3 };

    const CtBattleStats *core = &b->units[CORE_SEAT].stats;
    const CtBattleScript *s = &b->script;
    int effects = 0;

    if (s->on) {
        effects = s->store[SCRIPT_BUSY];
        for (unsigned record = FIRST_RECORD; record < RECORDS_END; ++record) {
            effects |= s->program.record[record][0];
        }
    }
    lavos_core_tick(&b->core, v->system, &b->script.program, effects, core->hp, core->max_hp);
}

/* C1/82B3 on odd passes ($27 bit 0), channel 12: from $B185, the first unit
   in the turn order whose $B03A bit 7 is set (its ATB has run out) is the
   one C1/847E offers a turn this pass; $B185 moves past it, or back to 0 when
   no unit is ready. Every other unit waits for the channel to come round. */
static void turn_channel(CtBattle *b)
{
    if (b->turn_unit != BATTLE_NONE) {
        return; /* an offer not yet taken this frame */
    }
    while (b->turn_ptr < 11) {
        unsigned u = b->turn_order[b->turn_ptr++];
        if (u < BATTLE_UNITS && live(b->units + u) && b->units[u].atb.phase == CT_ATB_READY) {
            b->turn_unit = (uint8_t)u;
            return;
        }
    }
    b->turn_ptr = 0;
}

/* Whether every member of a queued tech can still take part and pay. */
static int queued_members_able(const CtBattle *b, const EventVm *v, const CtBattleUnit *u,
                               CtBattleTechMembers *members)
{
    enum { UNABLE_AILMENTS = 0x8E };

    battle_tech_members(b, v, u->ai.args[4], members);
    for (unsigned k = 0; k < members->count; k++) {
        unsigned seat = members->seat[k];

        if (seat >= BATTLE_PARTY_SEATS || !live(b->units + seat) ||
            (b->units[seat].stats.ailments & UNABLE_AILMENTS) ||
            b->units[seat].stats.mp < members->cost[k]) {
            return 0;
        }
    }
    return 1;
}

/* A queued action that cannot happen costs its members their turn and
   nothing else (C1/BC5A). */
static void drop_queued(CtBattle *b, CtBattleUnit *u)
{
    unsigned members = u->queued_members;

    for (unsigned k = 0; k < BATTLE_PARTY_SEATS; k++) {
        if (members & (1u << k)) {
            b->units[k].queued = 0;
            b->units[k].queued_members = 0;
            battle_math_atb_finish(&b->units[k].atb, &b->units[k].stats);
        }
    }
}

static unsigned first_live(const CtBattle *b, unsigned from, unsigned end)
{
    while (from < end && !live(b->units + from)) {
        ++from;
    }
    return from < end ? from : BATTLE_NONE;
}

/* The seat a queued action goes to as it begins. An attack (C1/D65D) or a
   tech aimed at one enemy or around it (C1/C82D) whose target has fallen
   draws another living enemy at random. One aimed at a member (C1/C346,
   C1/C3E1) is lost when that member no longer suits it. A group with no
   cursor lists its targets anew, and none of them is a draw. */
static unsigned queued_target(CtBattle *b, const CtBattleUnit *u)
{
    unsigned group = 7, seat = redirect(b, u->target);

    if (u->command == 3) {
        return item_mask(b, u->ai.args[4], seat) ? seat : BATTLE_NONE;
    }
    if (u->command == 2) {
        group = ct_battle_bank_cc[0x1ACB + u->ai.args[4] * 2] & 0x7F;
    }
    switch (group) {
    case 0x00:
    case 0x03:
        return aim_valid(b, group, seat) ? seat : BATTLE_NONE;
    case 0x01:
        return first_live(b, 0, BATTLE_PARTY_SEATS);
    case 0x08:
    case 0x0A:
    case 0x11:
    case 0x13:
    case 0x14:
    case 0x1B:
        return first_live(b, BATTLE_PARTY_SEATS, BATTLE_UNITS);
    default:
        break;
    }
    if (first_live(b, BATTLE_PARTY_SEATS, BATTLE_UNITS) == BATTLE_NONE) {
        return BATTLE_NONE;
    }
    while (seat >= BATTLE_UNITS || !live(b->units + seat)) {
        seat = battle_math_random(&b->rng, BATTLE_UNITS, BATTLE_PARTY_SEATS);
    }
    return seat;
}

/* Each member of a tech pays its own share of the MP as the tech begins. */
static void pay_tech(CtBattle *b, const CtBattleTechMembers *members)
{
    unsigned i;
    for (i = 0; i < members->count; ++i) {
        if (members->seat[i] < BATTLE_PARTY_SEATS) {
            b->units[members->seat[i]].stats.mp -= members->cost[i];
        }
    }
}

static unsigned demo_target(const CtBattle *b, unsigned code)
{
    unsigned wanted = code - DEMO_TARGET_ENEMY, seen = 0, i;
    for (i = 3; i < BATTLE_UNITS; ++i) {
        if (b->units[i].present && live(b->units + i) && ++seen == wanted) {
            return i;
        }
    }
    for (i = 3; i < BATTLE_UNITS; ++i) {
        if (b->units[i].present && live(b->units + i)) {
            return i;
        }
    }
    return BATTLE_NONE;
}

/* The member a queued demo tech acts through: the tech's lead (CC:249F),
   whichever queue slot holds it. Record 2 queues Frog Squash in slot 2 and
   the original runs it as Frog ($AE91 = 1), the party being Crono, Frog,
   Robo. */
static unsigned demo_caster(const CtBattle *b, const EventVm *v, unsigned tech, unsigned slot)
{
    CtBattleTechMembers members;
    battle_tech_members(b, v, tech, &members);
    if (members.count && members.seat[0] < 3 && b->units[members.seat[0]].present) {
        return members.seat[0];
    }
    return slot;
}

/* C1/8540: the first ready member runs the demo record instead of the menu. */
static void demo_begin_action(CtBattle *b, EventVm *v)
{
    unsigned record = v->system[SAVED_DEMO_BATTLE], seat;
    if (record >= CT_BATTLE_DEMO_RECORDS) {
        record = 0;
    }
    for (seat = 0; seat < 3; ++seat) {
        if (ready(b, seat)) {
            break;
        }
    }
    if (seat == 3) {
        return;
    }
    for (seat = 0; seat < 3; ++seat) {
        const uint8_t *entry =
            ct_battle_demo_records + record * CT_BATTLE_DEMO_RECORD_BYTES + seat * DEMO_ENTRY_BYTES;
        unsigned tech = entry[DEMO_ENTRY_TECH], target, caster;
        CtBattleTechMembers members;
        CtBattleUnit *u;
        if (!(entry[0] & DEMO_ENTRY_QUEUED) || !tech || !b->units[seat].present) {
            continue;
        }
        target = demo_target(b, entry[DEMO_ENTRY_TARGET]);
        if (target == BATTLE_NONE) {
            break;
        }
        caster = demo_caster(b, v, tech, seat);
        u = b->units + caster;
        b->selected = (uint8_t)caster;
        if (!queue_choice_from(b, v, tech < DEMO_FIRST_COMBO ? BATTLE_TECH : BATTLE_COMBO, tech,
                               target, 0)) {
            break;
        }
        battle_tech_members(b, v, tech, &members);
        pay_tech(b, &members);
        b->action_counter = 0;
        start_action(b, v, caster, u->target, u->command, u->ai.args[4]);
        b->demo = DEMO_ACTING;
        return;
    }
    /* A record that cannot run still ends the demo's battle. */
    b->demo = DEMO_ACTING;
}

/* C1:83AE: the action is over; close with the opening HP and no results.
   C1:81EC sends a demo battle here before the victory scan, so enemies the
   action defeated keep standing: no death sequence plays. */
static void demo_close(CtBattle *b)
{
    unsigned i;
    b->dying = 0;
    b->death_actor = BATTLE_NONE;
    for (i = 0; i < 3; ++i) {
        if (b->units[i].present) {
            b->units[i].stats.hp = b->start_hp[i];
        }
    }
    b->demo = DEMO_OFF;
    b->phase = BATTLE_VICTORY;
    b->selected = BATTLE_NONE;
    b->result_count = 0;
    b->result_index = 0;
    b->result_visible = 0;
    b->timer = DEMO_CLOSE_FRAMES;
    ++b->revision;
}

/* Whether an enemy still owes a reaction to the action that closed last. */
static int reaction_waits(const CtBattle *b, unsigned seat)
{
    const CtBattleUnit *u = b->units + seat;

    return !b->demo && (live(u) || u->ai.dying) && u->counter;
}

static __attribute__((optimize("O2"))) int battle_frame(CtBattle *b, EventVm *v, uint16_t keys)
{
    unsigned i, turn, lost, pressed = keys & ~b->previous_keys;
    b->previous_keys = keys;
    ++b->frames;
    b->animation_events = 0;
    /* Keep field BG palette services active until battle is paused. */
    if (!battle_magus_stage(v) && !b->paused) {
        event_palette_tick(v);
    }
    if (g_battle_status_poke) {
        battle_status_inflict(&b->units[g_battle_status_poke - 1].stats, 1, 0x40);
        g_battle_status_poke = 0;
    }
    if ((pressed & GAME_KEY_START) && (b->phase == BATTLE_RUNNING || b->phase == BATTLE_INTRO)) {
        b->paused ^= 1;
        ++b->revision;
    }
    if (b->paused) {
        snapshot(b, v);
        return 0;
    }
    if (!battle_core_falls(b)) {
        status_tick(b, v);
    }
    feedback_tick(b, v);
    if (b->phase == BATTLE_INTRO) {
        if (!--b->timer) {
            b->phase = BATTLE_RUNNING;
            ++b->revision;
            /* C1:8498: a party that is disarmed to the last member has lost. */
            if (!live(b->units) && !live(b->units + 1) && !live(b->units + 2)) {
                outcome(b, v);
            }
        }
        snapshot(b, v);
        return 0;
    }
    if (b->phase == BATTLE_VICTORY || b->phase == BATTLE_DEFEAT) {
        if (b->timer) {
            --b->timer;
        }
        if (b->phase == BATTLE_VICTORY && b->core.on && !b->escaped && !battle_result_effect(b)) {
            core_party_still(b, v);
            snapshot(b, v);
            return 0;
        }
        /* One message at a time; A closes the current one early. The
           battle ends as the last one closes. */
        if (b->phase == BATTLE_VICTORY) {
            if (b->result_visible) {
                if (!b->timer || (pressed & GAME_KEY_A)) {
                    b->result_visible = 0;
                    ++b->revision;
                    if (++b->result_index >= b->result_count) {
                        snapshot(b, v);
                        return 1;
                    }
                    b->timer = BATTLE_RESULT_GAP;
                }
            } else if (!b->timer) {
                if (b->result_index >= b->result_count) {
                    snapshot(b, v);
                    return 1;
                }
                b->result_visible = 1;
                ++b->revision;
                b->timer =
                    (uint16_t)(BATTLE_RESULT_SHOW +
                               BATTLE_RESULT_STEP * ((v->system[SAVED_SCREEN_OPTIONS] >> 3) & 7));
            }
        } else if (v->system[SAVED_BATTLE_ROOM_FLAGS] & 0x20) {
            /* C0:0298 continues a scripted loss, including Gato. A normal
               defeat retains the existing game-over screen. */
            int done = battle_scripted_loss_effect(v) ? battle_result_effect(b) : !b->timer;
            snapshot(b, v);
            return done;
        }
        snapshot(b, v);
        return 0;
    }
    if (b->phase != BATTLE_RUNNING) {
        snapshot(b, v);
        return 0;
    }
    /* D1/E7EC counts the box's dwell down a frame at a time and closes it. */
    if (b->box_timer && !--b->box_timer) {
        b->box = 0;
        ++b->revision;
    }
    if (b->effect_recovery) {
        enemy_segment_step(b, v);
        if (!--b->effect_recovery && !b->dying) {
            outcome(b, v);
        }
        snapshot(b, v);
        return 0;
    }
    if (!b->action && !b->dying) {
        pc_idle_tick(b, v);
    }
    if (ct_battle_escape_tick(&b->escape,
                              (keys & (GAME_KEY_L | GAME_KEY_R)) == (GAME_KEY_L | GAME_KEY_R),
                              b->action, v->system[SAVED_BATTLE_FLAGS])) {
        b->escaped = 1;
        b->phase = BATTLE_VICTORY;
        b->selected = BATTLE_NONE;
        b->timer = 30;
        battle_results_plan(b);
        persistent(b, v);
        ++b->revision;
        snapshot(b, v);
        return 0;
    }
    if ((keys & (GAME_KEY_L | GAME_KEY_R)) == (GAME_KEY_L | GAME_KEY_R) &&
        (v->system[SAVED_BATTLE_FLAGS] & 0x80)) {
        if (b->message != 2) {
            b->message = 2;
            ++b->revision;
        }
    } else if (pressed && b->message) {
        b->message = 0;
        ++b->revision;
    }
#ifdef CTA_DEVELOPER_MENU
    developer_choice(b, v);
#endif
    if (b->demo == DEMO_WAITING && !b->action && !b->hold) {
        demo_begin_action(b, v);
    }
    if (fight_settled(b) && b->selected != BATTLE_NONE) {
        b->selected = BATTLE_NONE;
        b->menu = BATTLE_COMMAND;
        b->menu_open = 0;
        ++b->revision;
    }
    input(b, v, keys, held_scroll((uint16_t)keys, (uint16_t)pressed, list_repeating_keys(b)));
    refresh_aim(b, v);
    {
        unsigned m = usable_mask(b, v) | (unsigned)b->has_items << 15;
        if (m != b->usable) {
            b->usable = (uint16_t)m;
            ++b->revision;
        }
    }
    if (b->action) {
        action_tick(b, v);
        snapshot(b, v);
        return 0;
    }
    /* The turn stays inside CD/01B3 until its system message is done. */
    if (b->system_timer) {
        int shown = battle_system_message_shown(b);
        if (!--b->system_timer) {
            b->system_message = 0;
        }
        if (battle_system_message_shown(b) != shown) {
            ++b->revision;
        }
        snapshot(b, v);
        return 0;
    }
    /* The turn stays inside CD/0295 while its name box opens. */
    if (b->hold) {
        if (!--b->hold) {
            if (b->held_kind) {
                b->action_counter = b->held_counter;
                start_action(b, v, b->held_actor, b->held_victim, b->held_kind, b->held_arg);
            } else {
                silent_reaction_result(b, v);
            }
        }
        snapshot(b, v);
        return 0;
    }
    if (b->demo == DEMO_ACTING) {
        demo_close(b);
        snapshot(b, v);
        return 0;
    }
#ifdef CTA_DEVELOPER_MENU
    if (g_battle_lab.active) {
        developer_lab_turn(b, v, pressed);
        snapshot(b, v);
        return 0;
    }
#endif
    for (i = 0; i < 3; ++i) {
        CtBattleUnit *wearer = b->units + i;
        if (!wearer->counter) {
            continue;
        }
        unsigned attacker = wearer->counter - 1;
        wearer->counter = 0;
        if (live(wearer) && !(wearer->stats.ailments & 0x8F) && live(b->units + attacker)) {
            b->action_counter = 1;
            start_action(b, v, i, attacker, 1, 0);
            snapshot(b, v);
            return 0;
        }
    }
    for (i = 3; i < 11; i++) {
        if (reaction_waits(b, i)) {
            CtBattleUnit *u = b->units + i;
            if (!--u->counter) {
                unsigned t = target(b, v, i, 0, 3, 6), retained_tech = 0;
                int rc;
                if (t == BATTLE_NONE) {
                    /* The last member fell while this enemy waited: no reaction follows. */
                    abandoned_death_reaction(b, v, u);
                    break;
                }
                ct_battle_ai_set_distance(
                    &u->ai, distance(v->actors + u->actor, v->actors + b->units[t].actor));
                ai_context(b, v, i);
                rc = ai_next(b, v, i, 1);
#ifdef CTA_BOSS_PROBE
                /* Probe builds: force an enemy's next tech (tools: Geyser is Magus's 0x6C). */
                {
                    extern volatile uint32_t g_force_tech;
                    if (g_force_tech && rc > 0 &&
                        (u->ai.op == 2 || u->ai.op == 0x12 || u->ai.op == 0x15) &&
                        u->id == (g_force_tech >> 16)) {
                        u->ai.op = 2;
                        u->ai.args[0] = (uint8_t)g_force_tech;
                        u->ai.args[1] = 5;
                        u->ai.args[2] = u->ai.args[3] = 0;
                        u->ai.args[4] = (uint8_t)(g_force_tech >> 8);
                    }
                }
#endif
                if (rc < 0) {
                    fault(b, u->ai.op);
                    snapshot(b, v);
                    return 0;
                }
                if (rc > 0 && (u->ai.op == 9 || u->ai.op == 0x0A)) {
                    enemy_depart(b, v, i, u->ai.op, u->ai.args[0],
                                 u->ai.op == 0x0A ? u->ai.args[1] : 0, 1);
                    snapshot(b, v);
                    return 0;
                }
                if (rc > 0 && u->ai.op == 7) {
                    if (!enemy_transform(b, v, i, u->ai.args[0], u->ai.args[1], u->ai.args[2], 1)) {
                        abandoned_death_reaction(b, v, u);
                    }
                    snapshot(b, v);
                    return 0;
                }
                if (rc > 0 && (u->ai.op == 0x10 || u->ai.op == 0x16)) {
                    if (u->ai.op == 0x16 &&
                        !ct_battle_ai_stat_pairs(&u->stats, 0x16, u->ai.args + 2, 4)) {
                        fault(b, 0x16);
                        snapshot(b, v);
                        return 0;
                    }
                    unsigned message = u->ai.args[u->ai.op == 0x16 ? 10 : 2];
                    if (!enemy_revive(b, v, i, u->ai.args[0], u->ai.args[1], message, 1)) {
                        u->ai.dying = 0;
                        announce(b, v, i, t, 0, 0, message);
                    }
                    snapshot(b, v);
                    return 0;
                }
                if (rc > 0 && (u->ai.op == 0x0B || u->ai.op == 0x0C)) {
                    unsigned message = u->ai.args[u->ai.op == 0x0B ? 3 : 2];
                    if (!ct_battle_ai_stat_action(&u->stats, u->ai.op, u->ai.args[0], u->ai.args[1],
                                                  u->ai.args[2])) {
                        fault(b, u->ai.op);
                        snapshot(b, v);
                        return 0;
                    }
                    u->ai.dying = 0;
                    announce(b, v, i, t, 0, 0, message);
                    silent_reaction_result(b, v);
                    snapshot(b, v);
                    return 0;
                }
                if (rc > 0 && (u->ai.op == 0x11 || u->ai.op == 0x14 || u->ai.op == 0x12 ||
                               u->ai.op == 0x15)) {
                    unsigned tech = u->ai.op == 0x12 || u->ai.op == 0x15,
                             message = u->ai.args[tech ? 14 : 8];
                    if (!ct_battle_ai_stat_pairs(&u->stats, u->ai.op, u->ai.args + (tech ? 4 : 0),
                                                 tech ? 5 : 4)) {
                        fault(b, u->ai.op);
                        snapshot(b, v);
                        return 0;
                    }
                    if (!tech) {
                        u->ai.dying = 0;
                        announce(b, v, i, t, 0, 0, message);
                        silent_reaction_result(b, v);
                        snapshot(b, v);
                        return 0;
                    }
                    u->ai.op = 2;
                    u->ai.args[4] = (uint8_t)message;
                    retained_tech = 1;
                }
                if (rc > 0 && (u->ai.op == 0x0D || u->ai.op == 0x0F)) {
                    unsigned message = u->ai.op == 0x0F ? u->ai.args[0] : u->ai.args[1];
                    if (u->ai.op == 0x0D && !ct_battle_ai_flag(&u->ai, u->ai.args[0])) {
                        fault(b, 0x0D);
                        snapshot(b, v);
                        return 0;
                    }
                    u->ai.dying = 0;
                    announce(b, v, i, t, 0, 0, message);
                }
                if (rc > 0 && u->ai.op != 0 && u->ai.op != 0x0f) {
                    if (u->ai.op == 0x0D) {
                        silent_reaction_result(b, v);
                        snapshot(b, v);
                        return 0;
                    }
                    t = redirect(b, retained_tech ? u->last_attacker
                                                  : (unsigned)enemy_target(b, v, i, u->ai.args[1]));
                    if (t >= 11 || (!live(b->units + t) && !(u->ai.dying && t == i))) {
                        abandoned_death_reaction(b, v, u);
                        snapshot(b, v);
                        return 0;
                    }
                    enemy_co_targets(b, v, i, u->ai.op == 2 ? u->ai.args[2] : 0,
                                     u->ai.op == 2 ? u->ai.args[3] : 0);
                    b->action_counter = 1;
                    if (!announce(b, v, i, t, u->ai.op, u->ai.args[0],
                                  u->ai.op == 2 ? u->ai.args[4] : 0)) {
                        start_action(b, v, i, t, u->ai.op, u->ai.args[0]);
                    }
                    snapshot(b, v);
                    return 0;
                }
                /* outcome() defers while a dying enemy's death reaction is
                   pending. A reaction that ends without an action (Zombor's
                   upper half) is the last thing it waited on: no further
                   action would run the result check, and with every enemy
                   dead the command menu would wait forever. */
                if (u->ai.dying && !u->counter && !b->action && !b->hold) {
                    u->ai.dying = 0;
                    if (!b->dying) {
                        outcome(b, v);
                    }
                }
            }
        }
    }
    /* C1:8626 plays every reaction to an action inside the turn that made it. A
       command already chosen waits, or its own action would replace the reaction. */
    for (i = BATTLE_PARTY_SEATS; i < BATTLE_UNITS; ++i) {
        if (reaction_waits(b, i)) {
            snapshot(b, v);
            return 0;
        }
    }
    if (b->dying) {
        death_tick(b, v);
        snapshot(b, v);
        return 0;
    }
    /* The source idle loop (C1/1080) waits twice per logic pass ($27). On odd
       passes the channel scan (C1/82A2) overruns, so the next frame runs no
       pass, handler or ATB ($E5 holds); the per-frame mover stepper (CF/F978)
       still steps. An ATB tick therefore takes 2, then 3 frames. The first
       pass also carries the initial AI evaluation and loses two frames.
       Rendering and music still run every VBlank. Wait mode gates only nested
       menus/targeting. */
    lost = b->idle_lost;
    if (lost) {
        --b->idle_lost;
    }
    if ((v->system[SAVED_BATTLE_OPTIONS] & 0x40) || b->menu == BATTLE_COMMAND || b->cursor == 0) {
        enemy_movement(b, v, lost != 0);
        if (b->phase != BATTLE_RUNNING) {
            snapshot(b, v);
            return 0;
        }
    } else {
        /* CF:EFAF checks action/effect state, not the Wait-menu gate in
           C1:3714. A segment already in flight completes while the mode
           handler and ATB remain paused. */
        enemy_segment_step(b, v);
    }
    if (!lost && (b->logic_phase ^= 1) &&
        ((v->system[SAVED_BATTLE_OPTIONS] & 0x40) || b->menu == BATTLE_COMMAND || b->cursor == 0)) {
        int fell = 0;
        for (i = 0; i < 11; i++) {
            if (b->units[i].present && !b->units[i].hidden && !b->units[i].disarmed) {
                CtBattleUnit *u = b->units + i;
                unsigned before = u->atb.phase;
                unsigned pending =
                    ((b->status_poison >> i) & 1u) | (((b->status_regen >> i) & 1u) << 1);
                unsigned regen = 0,
                         poison = battle_status_tick_deferred(&u->stats, &regen, pending);
                if (poison && live(u)) {
                    b->status_amount[i] = (uint16_t)poison;
                    b->status_poison |= (uint16_t)(1u << i);
                }
                if (regen && live(u)) {
                    b->status_regen |= (uint16_t)(1u << i);
                }
                fell |= leak_hp(b, v, i);
                if (battle_math_atb_tick(&u->atb, &u->stats) && ready(b, i) && !b->demo) {
                    battle_script_sound(&b->script, 0x19, 0x42, 0x80); /* C1/1B41 */
                }
                /* The HUD draws charging gauges as OBJs; only a phase change
                   alters the cached panel. */
                if (i < 3 && before != u->atb.phase) {
                    ++b->revision;
                }
            }
        }
        if (fell) {
            if (!b->dying) {
                outcome(b, v);
            }
            snapshot(b, v);
            return 0;
        }
        if (++b->turn_pass & 1) {
            uint8_t after[8];
            unsigned k;
            for (k = 0; k < 8; k++) {
                after[k] = b->units[k + 3].tech_target;
            }
            for (k = 0; k < 2; k++) {
                if (b->status_ready[k] == BATTLE_NONE) {
                    b->status_ready[k] = ct_battle_status_cursor(
                        b->turn_order, after, k ? b->status_regen : b->status_poison,
                        &b->status_cursor[k]);
                }
            }
            turn_channel(b);
            b->idle_lost = (uint8_t)(b->turn_pass == (uint8_t)(battle_pass_seed(v) + 1) ? 2 : 1);
        }
    }
    if (b->phase != BATTLE_RUNNING) {
        snapshot(b, v);
        return 0;
    }
    if (b->revives) {
        unsigned seat = 0;

        while (!(b->revives & (1u << seat))) {
            ++seat;
        }
        b->revives &= (uint8_t)~(1u << seat);
        b->status_is_regen = STATUS_REVIVE;
        b->action_counter = 0;
        start_action(b, v, seat, seat, 6, REVIVE_TECH);
        snapshot(b, v);
        return 0;
    }
    /* C1/8945, C1/8BB1: a poison tick and an MP regen tick each run tech 7F as a
       whole action (C1/895B: $AE91 0, $AE92 2), one at a time; the fight waits. */
    if (b->status_ready[0] != BATTLE_NONE || b->status_ready[1] != BATTLE_NONE) {
        unsigned poisoned = b->status_ready[0] != BATTLE_NONE, trigger = 1;
        i = b->status_ready[poisoned ? 0 : 1];
        b->status_ready[poisoned ? 0 : 1] = BATTLE_NONE;
        if (poisoned) {
            b->status_poison &= (uint16_t)~(1u << i);
        } else {
            b->status_regen &= (uint16_t)~(1u << i);
        }
        if (!poisoned) {
            CtBattleStats *stats = &b->units[i].stats;
            battle_status_rearm_regen(stats);
            if (stats->status_count[6] && --stats->status_count[6]) {
                trigger = 0;
            } else {
                stats->status_count[6] = 10;
                trigger = !!((stats->buff21 | stats->buff26) & 0x20);
            }
        }
        if (trigger && live(b->units + i)) {
            b->status_is_regen = (uint8_t)!poisoned;
            b->action_counter = 0;
            start_action(b, v, 0, i, 6, 0x7F);
            snapshot(b, v);
            return 0;
        }
    }
    if (b->selected == BATTLE_NONE && !fight_settled(b)) {
        for (i = 0; i < 3; i++) {
            if (ready(b, i)) {
                b->selected = (uint8_t)i;
                b->menu_open = 0;
                ++b->revision;
                break;
            }
        }
    }
    turn = b->turn_unit;
    b->turn_unit = BATTLE_NONE;
    for (i = 0; i < 11; i++) {
        CtBattleUnit *u = b->units + i;
        if (!live(u)) {
            continue;
        }
        if (i < BATTLE_PARTY_SEATS && uncontrolled_attack(b, v, i)) {
            break;
        }
        if (i < 3) {
            if (u->queued == 1) {
                CtBattleTechMembers members = {0};
                unsigned t;

                if (u->command == 2 && !queued_members_able(b, v, u, &members)) {
                    drop_queued(b, u);
                    continue;
                }
                t = queued_target(b, u);
                if (t == BATTLE_NONE) {
                    drop_queued(b, u);
                    outcome(b, v);
                    break;
                }
                pay_tech(b, &members);
                b->action_counter = 0;
                start_action(b, v, i, t, u->command, u->ai.args[4]);
                break;
            }
        } else if (i == turn && u->atb.phase == CT_ATB_READY &&
                   ((v->system[SAVED_BATTLE_OPTIONS] & 0x40) || b->menu == BATTLE_COMMAND ||
                    b->cursor == 0)) {
            /* Bytes of a battle AI entry: ops 1, 2 and 12/15. */
            enum { ATTACK_ENTRY_SIZE = 4, TECH_ENTRY_SIZE = 6, STAT_TECH_ENTRY_SIZE = 16 };

            unsigned t = u->planned_target;
            unsigned entry_size;

            if (u->stats.ailments & ASLEEP_OR_STOPPED) {
                continue;
            }
            if (!u->planned && !enemy_plan(b, v, i)) {
                break;
            }
            t = u->planned_target;
            entry_size = u->planned_op == 2 ? TECH_ENTRY_SIZE : ATTACK_ENTRY_SIZE;
            /* Measured: three frames after the opening AI pass $B16E+2, enemy
               slot 2's tech target, is one lower. Only op 2 reads it (C1/9A64),
               so a first tech aimed at seat 0 becomes FF and redraws below.
               C1/C1DD refills the list of a group-8 (all PCs) tech, which
               never sees the drop. */
            if (i == 5 && b->slot2_target_drop) {
                b->slot2_target_drop = 0;
                if (u->planned_op == 2 && enemy_tech_group(u, u->planned_arg) == 7) {
                    t = (t - 1) & 255;
                }
            }
            if (u->planned_op == 9 || u->planned_op == 0x0A) {
                enemy_depart(b, v, i, u->planned_op, u->planned_arg, u->planned_message, 0);
                break;
            }
            if (u->planned_op == 7) {
                unsigned reset = t;
                if (!enemy_transform(b, v, i, u->planned_arg, u->planned_co_target[0], reset, 0)) {
                    u->planned = 0;
                    u->ai.pc = (uint16_t)(u->ai.pc - 4);
                }
                break;
            }
            if (u->planned_op == 0x10 || u->planned_op == 0x16) {
                if (u->planned_op == 0x16 &&
                    !ct_battle_ai_stat_pairs(&u->stats, 0x16, u->planned_stats, 4)) {
                    fault(b, 0x16);
                    break;
                }
                /* The target byte of commands 10 and 16 holds their animation. */
                if (!enemy_revive(b, v, i, u->planned_arg, t, u->planned_message, 0)) {
                    u->planned = 0;
                    u->ai.pc = (uint16_t)(u->ai.pc - (u->planned_op == 0x16 ? 12 : 4));
                }
                break;
            }
            if (u->planned_op == 0x0B || u->planned_op == 0x0C) {
                if (!ct_battle_ai_stat_action(&u->stats, u->planned_op, u->planned_arg,
                                              u->planned_target, u->planned_co_target[0])) {
                    fault(b, u->planned_op);
                    break;
                }
                u->planned = 0;
                battle_math_atb_finish(&u->atb, &u->stats);
                if (announce(b, v, i, i, 0, 0, u->planned_message)) {
                    break;
                }
                continue;
            }
            if (u->planned_op == 0x11 || u->planned_op == 0x14 || u->planned_op == 0x12 ||
                u->planned_op == 0x15) {
                unsigned tech = u->planned_op == 0x12 || u->planned_op == 0x15;
                /* The approach gate below, before the stat stores. */
                if (tech && u->movement.mode == 1 && !u->movement.arrived) {
                    continue;
                }
                if (!ct_battle_ai_stat_pairs(&u->stats, u->planned_op, u->planned_stats,
                                             tech ? 5 : 4)) {
                    fault(b, u->planned_op);
                    break;
                }
                if (!tech) {
                    u->planned = 0;
                    battle_math_atb_finish(&u->atb, &u->stats);
                    if (announce(b, v, i, i, 0, 0, u->planned_message)) {
                        break;
                    }
                    continue;
                }
                entry_size = STAT_TECH_ENTRY_SIZE;
                u->planned_op = 2;
            }
            t = redirect(b, t);
            /* C1:84A3-84BD gates a normal mode1 turn on $9829's arrival
               latch. ATB stays READY while approach continues. The separate
               reaction path above deliberately bypasses this turn gate. */
            if (u->movement.mode == 1 && !u->movement.arrived) {
                continue;
            }
            u->movement.arrived = 0; /* C1:84BD STZ $9826,X, before the turn */
            if (u->planned_op == 2) {
                t = enemy_tech_replacement(b, enemy_tech_group(u, u->planned_arg), t);
            }
            if (!u->planned_op || u->planned_op == 0x0F || u->planned_op == 0x0D) {
                if (u->planned_op == 0x0D && !ct_battle_ai_flag(&u->ai, u->planned_arg)) {
                    fault(b, 0x0D);
                    break;
                }
                u->planned = 0;
                battle_math_atb_finish(&u->atb, &u->stats);
                if (announce(b, v, i, t, 0, 0, u->planned_message)) {
                    break;
                }
                continue;
            }
            /* C1/8DB2: an enemy seat with no live unit ($AEFF,X = FF) ends the
               turn at mode 4 without an action or a cursor step; any other
               missing target redraws a living PC (C1/8DE4). */
            if (t < 11 && t >= 3 && !live(b->units + t) &&
                (u->planned_op == 1 || u->planned_op == 2)) {
                if (!battle_anim_enemy_arm(&u->movement, 4)) {
                    fault(b, 4);
                    break;
                }
                u->ai.pc = (uint16_t)(u->ai.pc - entry_size);
                u->planned = 0;
                battle_math_atb_finish(&u->atb, &u->stats);
                continue;
            }
            if (t >= 11 || !live(b->units + t)) {
                unsigned k, any = 0;
                for (k = 0; k < 3; k++) {
                    if (live(b->units + k)) {
                        any = 1;
                    }
                }
                t = BATTLE_NONE;
                while (any && t == BATTLE_NONE) {
                    k = battle_math_random(&b->rng, 0x30, 0) >> 4;
                    if (live(b->units + k)) {
                        t = k;
                    }
                }
            }
            if (t == BATTLE_NONE) {
                break;
            }
            b->action_counter = 0;
            battle_math_atb_commit(&u->atb);
            enemy_co_targets(b, v, i, u->planned_co_target[0], u->planned_co_target[1]);
            if (!announce(b, v, i, t, u->planned_op, u->planned_arg, u->planned_message)) {
                start_action(b, v, i, t, u->planned_op, u->planned_arg);
            }
            break;
        }
    }
    snapshot(b, v);
    return 0;
}
