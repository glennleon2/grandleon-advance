/* Actions from their first frame to their last: scripts, items, damage and reactions. Part of
 * battle.c. */

static int script_begin(CtBattle *b, EventVm *v, unsigned actor, unsigned victim, unsigned kind,
                        unsigned arg, const CtBattleTechMembers *m, uint16_t targets)
{
    CtScriptAction a;
    CtScriptCombatant c[CT_SCRIPT_UNITS];
    unsigned i, n = 0;
    unsigned arrivals = brings_enemies(kind) ? targets : 0;
    memset(&a, 0, sizeof(a));
    memset(a.targets, 0xFF, sizeof(a.targets));
    memset(c, 0, sizeof(c));
    a.actor = (uint8_t)actor;
    a.co_actor[0] = a.co_actor[1] = 0xFF;
    a.melee = 1;
    a.battle_flags = v->system[SAVED_BATTLE_FLAGS];
    a.retain_miss_effect = v->scene == BATTLE_STAGE_SCENE;
    a.arena_kind = v->scene != BATTLE_STAGE_SCENE ? battle_arena_kind(b) : 0;
    if (v->scene != 172) {
        a.arena_effect_flags = (uint8_t)((v->system[SAVED_BATTLE_RESULT_FLAGS] & 1) |
                                         ((v->system[0xbd7] | v->system[0xbd8]) & 4));
    }
    if (actor < 3) {
        const CtBattleUnit *u = b->units + actor;
        a.char_id = u->id;
        a.weapon = (uint8_t)sanctum_weapon_look(v->system[SAVED_SHEETS + u->id * 80 + 0x29]);
        if (kind == 1) {
            const EventActor *s = v->actors + u->actor, *t = v->actors + b->units[victim].actor;
            a.kind = CT_SCRIPT_PC_ATTACK;
            a.critical = b->pending_hits[victim].critical;
            /* C1/49FF / C1/2AE3: a ranged weapon (CC:F63C 0) stays close only within 40 px. */
            if (!ct_battle_bank_cc[0xF63C + u->id]) {
                a.melee = (uint8_t)(distance(s, t) <= 0x640);
            }
        } else if (kind == 2 || kind == 6) {
            a.kind = CT_SCRIPT_PC_TECH;
            a.id = (uint8_t)arg;
            if (m && m->count > 1) {
                a.actor = m->seat[0];
                a.co_actor[0] = m->seat[1];
                a.co_actor[1] = m->count > 2 ? m->seat[2] : 0xFF;
            }
        } else {
            a.kind = CT_SCRIPT_PC_ITEM;
            a.id = (uint8_t)arg;
        }
    } else {
        const CtDreamEnemy *added = added_enemy(b->units + actor);
        const CtDreamAnimation *animation;
        unsigned record = 0;
        a.char_id = b->units[actor].id;
        if (kind == 2 || kind >= 4) {
            a.kind = CT_SCRIPT_ENEMY_TECH;
            a.id = (uint8_t)arg;
            a.co_actor[0] = b->enemy_co_actor[0];
            a.co_actor[1] = b->enemy_co_actor[1];
        } else {
            a.kind = CT_SCRIPT_ENEMY_ATTACK;
            a.id = (uint8_t)(arg == 1);
        }
        animation = added ? dream_battle_animation(added, a.kind == CT_SCRIPT_ENEMY_TECH ? 2 : 1,
                                                   arg, &record)
                          : 0;
        if (animation) {
            a.kind = CT_SCRIPT_ADDED;
            a.id = (uint8_t)record;
            a.weapon = animation->weapon;
        }
    }
    if (victim < BATTLE_UNITS) {
        a.targets[n++] = (uint8_t)victim;
    }
    for (i = 0; i < BATTLE_UNITS; i++) {
        if ((targets & (1u << i)) && i != victim) {
            a.targets[n++] = (uint8_t)i;
        }
    }
    if (kind == 1 || kind == 2) {
        a.alternate = (uint8_t)miss_variant(b, targets);
    }
    for (i = 0; i < BATTLE_UNITS; i++) {
        const CtBattleUnit *u = b->units + i;
        const EventActor *e;
        const uint8_t *record;
        int x, y;
        if (!u->present || u->actor >= v->actor_count || u->actor >= EVENT_MAX_ACTORS) {
            continue;
        }
        e = v->actors + u->actor;
        if (!e->visible && !(arrivals & (1u << i))) {
            continue;
        }
        x = e->x - b->arena_x;
        y = script_foot_y(e) - b->arena_y;
        c[i].present = 1;
        c[i].sprite = e->sprite;
        c[i].facing = e->facing;
        c[i].x = (uint8_t)(x < 0 ? 0 : x > 255 ? 255 : x);
        c[i].y = (uint8_t)(y < 0 ? 0 : y > 255 ? 255 : y);
        c[i].cursor_y = -16;
        if ((record = battle_enemy_record(e->sprite)) !=
            0) { /* E4:F604 +1/+2 (C1/764A's offsets) */
            c[i].cursor_x = (int8_t)record[5];
            c[i].cursor_y = (int8_t)record[6];
        }
    }
    memset(&b->animation, 0, sizeof(b->animation));
    if (!battle_script_begin(&b->script, &a, c)) {
        return 0;
    }
    script_hide_arrivals(b, kind, arrivals);
    /* The Magus fight (docs/battle-stage.md): his fire barrier change grows its ring
       twice as fast, a redesign for this stage only. */
    if (v->scene == BATTLE_STAGE_SCENE && b->script.program.fx == BATTLE_FX_FIRE_BARRIER) {
        b->script.program.fast_steps = 1;
    }
    return 1;
}

/* A departing enemy, or the form being replaced, is no longer live but still
   stands on the field until the script hides it. */
static int leaves_field(const CtBattle *b, unsigned seat)
{
    return seat == b->actor && ((b->action_kind >= 4 && b->action_kind < 6) ||
                                b->action_kind == BATTLE_ACTION_FORM_CHANGE);
}

/* The script's feet, offsets, facings, poses and flashes onto the actors. */
static __attribute__((optimize("O2"))) void script_sync(CtBattle *b, EventVm *v, int done)
{
    unsigned i;
    for (i = 0; i < BATTLE_UNITS; i++) {
        CtBattleUnit *u = b->units + i;
        const CtScriptUnit *s = b->script.unit + i;
        EventActor *a = v->actors + u->actor;
        int x, y;
        if (!s->present || !u->present) {
            continue;
        }
        x = b->arena_x + s->x;
        y = b->arena_y + s->y;
        a->x = (int16_t)(x + (done ? 0 : s->ox));
        a->y = (int16_t)(y + (done ? 0 : s->oy));
        a->fixed_x = x * 16;
        /* Keep the actor's own foot convention: a word ending in 15 reads one
           pixel lower as a field foot ((fixed_y+1)/16) than as $1D23. */
        if ((a->fixed_y & 15) == 15) {
            a->fixed_y = y * 16 + 15;
            a->y = (int16_t)(a->y + 1);
        } else {
            a->fixed_y = y * 16 + (a->fixed_y & 15);
        }
        a->facing = s->facing;
        if (done) {
            continue;
        }
        if (s->pose >= 0 && battle_script_owns(&b->script, i)) {
            a->animation = (uint8_t)s->pose;
            a->animation_mode = 3;
            a->animation_tick = 0;
        }
        if (s->flash) {
            u->flash = 2;
            u->flash_id = s->flash;
        }
        if (live(u) || leaves_field(b, i)) {
            a->visible = !s->hidden;
        }
    }
}

/* What Doom Scythe and Wondershot read outside the two battle blocks. No hit fells a
   member before the animation ends, so one reading serves all of an effect's targets. */
static void weapon_operands(CtBattle *b, const EventVm *v)
{
    enum { FRAMES_PER_SECOND = 60 };

    unsigned gaps = 0;

    for (unsigned seat = 0; seat < BATTLE_PARTY_SEATS; ++seat) {
        gaps += !live(b->units + seat);
    }
    b->effect.party_gaps = (uint8_t)gaps;
    b->effect.clock_digit = (uint8_t)(v->frame / FRAMES_PER_SECOND % 10u);
}

/* C1:B41A: confusion takes a waiting member's command away and restarts its
   gauge. A gauge that is still filling, or a committed command, goes on. */
static void confusion_restarts_gauge(CtBattleUnit *u)
{
    if (!u->queued && u->atb.phase == CT_ATB_READY) {
        battle_math_atb_finish(&u->atb, &u->stats);
    }
}

/* C1:B1EC: when an enemy becomes confused or recovers, its committed plan is
   void ($B26B = FF). The turn passes, and the next plan opens its section. */
static void confusion_voids_plan(CtBattleUnit *u)
{
    u->ai.actions = 0;
    if (u->planned) {
        u->planned_op = 0;
        u->planned_message = 0;
    }
}

/* Resolve one participant's effect on every unit of hit_set, the victim first. `resolved`
   holds the units an earlier participant hit, whose results add up. Returns 0 for an effect
   the rules do not know. A triple tech on six enemies comes here with eighteen hits. */
static __attribute__((noinline, optimize("O2"))) int
resolve_targets(CtBattle *b, const CtBattleStats *attacker, unsigned victim, uint16_t *resolved)
{
    unsigned waiting = b->hit_set & ((1u << BATTLE_UNITS) - 1);

    if (waiting && !battle_effect_supported(&b->effect)) {
        return 0;
    }
    for (unsigned turn = 0; turn <= BATTLE_UNITS; ++turn) {
        unsigned next = turn ? turn - 1 : victim;
        unsigned bit = next < BATTLE_UNITS ? 1u << next : 0;

        if (!(waiting & bit)) {
            continue;
        }
        CtBattleUnit *t = b->units + next;
        CtBattleHit *total = b->pending_hits + next;
        CtBattleHit added;

        waiting &= ~bit;
        if (!t->present) {
            continue;
        }
        int first = !(*resolved & bit);
        CtBattleHit *hit = first ? total : &added;
        unsigned confused = t->stats.ailments & CONFUSED;
        b->effect.protection_off = b->protection_off;
        battle_math_strike(attacker, &t->stats, &b->effect, &b->rng, hit);
        if (hit->script_flags & CT_HIT_PROTECTION_OFF) {
            b->protection_off = 1;
        }
        if (!first) {
            accumulate_hit(total, hit);
        }
        *resolved |= (uint16_t)bit;
        if (total->woke) {
            battle_math_atb_finish(&t->atb, &t->stats);
        }
        if (confused != (t->stats.ailments & CONFUSED)) {
            if (next >= BATTLE_PARTY_SEATS) {
                confusion_voids_plan(t);
            } else if (!confused) {
                confusion_restarts_gauge(t);
            }
        }
    }
    return 1;
}

static void start_action(CtBattle *b, EventVm *v, unsigned actor, unsigned victim, unsigned kind,
                         unsigned arg)
{
    CtBattleUnit *u = b->units + actor;
    EventActor *a = v->actors + u->actor;
    int ok;
    b->actor = (uint8_t)actor;
    b->victim = (uint8_t)victim;
    b->action_kind = (uint8_t)kind;
    b->action_item = (uint8_t)arg;
    b->action = 1;
    b->action_frame = 0;
    b->action_stage = 0;
    b->action_x = a->x;
    b->action_y = a->y;
    b->damage = 0;
    /* Magus turns to the one he attacks before the script copies his pose (SNES). */
    if (actor >= 3 && turns_to_victim(u) && victim < 11 && b->units[victim].present) {
        const EventActor *t = v->actors + b->units[victim].actor;
        a->facing = battle_anim_facing(t->x - a->x, t->y - a->y);
    }
    b->action_facing = a->facing;
    b->action_landed = 0;
    b->choreographed = 0;
    b->action_members = 0;
    memset(b->pending_hits, 0, sizeof(b->pending_hits));
    b->last_actor = BATTLE_NONE;
    if (kind >= 4) {
        if (!brings_enemies(kind)) {
            b->hit_set = 0;
        }
        if (!script_begin(b, v, actor, kind >= 6 ? victim : actor, kind, arg, 0, b->hit_set)) {
            fault(b, arg);
            return;
        }
        b->choreographed = 2;
        ++b->revision;
        return;
    }
    if (kind == 3) {
        pose(b, v, actor, 3);
        if (script_begin(b, v, actor, victim, 3, arg, 0, item_mask(b, arg, victim))) {
            b->choreographed = 2;
        }
        ++b->revision;
        return;
    }
    if (actor < 3) {
        ok = kind == 2 ? battle_stats_pc_tech((uint8_t)arg, &b->effect)
                       : battle_stats_pc_attack(u->id, &b->effect);
    } else if (added_enemy(u)) {
        ok = kind == 2 ? dream_battle_effect(arg, &b->effect, 0)
                       : battle_stats_enemy_strike((uint8_t)enemy_attack_selector(u, arg == 1),
                                                   &b->effect);
    } else {
        ok = battle_stats_enemy_attack(u->id, (uint8_t)kind, (uint8_t)arg, &b->effect);
    }
    if (!ok && actor < 3 && kind == 2) {
        /* CC:1BEB records of combos 3F, 40, 47, 5A, 60, 64, 6A and 73 skip the
           first participant's effect (bit 7). The SNES still casts them: each
           participant's effect resolves on its own and a skipped one does nothing. */
        unsigned participant;
        for (participant = 1; participant < 3 && !ok; ++participant) {
            ok = battle_stats_tech_effect((uint8_t)arg, participant, &b->effect);
        }
    }
    if (!ok) {
        fault(b, kind);
        return;
    }
    b->hit_set = (uint16_t)(1u << victim);
    if (actor < 3 && kind == 2) {
        uint8_t all;
        b->hit_set = tech_set(b, v, ct_battle_bank_cc[0x1acb + arg * 2], actor, victim, &all);
    } else if (actor >= 3 && kind == 2) {
        uint8_t source_target[2];
        unsigned group, area, i;
        if (added_enemy(u)) {
            if (!dream_battle_effect(arg, &b->effect, source_target)) {
                fault(b, kind);
                return;
            }
            group = source_target[0];
            area = source_target[1];
        } else {
            group = ct_battle_bank_cc[0x86C9 + arg * 2];
            area = ct_battle_bank_cc[0x86CA + arg * 2];
        }
        if (group == 8) {
            b->hit_set = 0;
            for (i = 0; i < 3; i++) {
                if (live(b->units + i)) {
                    b->hit_set |= 1u << i;
                }
            }
        } else if (group == 1) {
            b->hit_set = 0;
            for (i = 3; i < 11; i++) {
                if (live(b->units + i)) {
                    b->hit_set |= 1u << i;
                }
            }
        }
        /* CC:2AB0's region 8 is the caster's line. The DS row of Energy Blast
           names region 1, a party caster's line, for the same shape. */
        if (area == 8 || (area == 1 && added_enemy(u))) {
            b->hit_set = band_set(b, v, actor, victim, 0);
        }
    }
    if (!(b->hit_set & (1u << victim))) {
        unsigned i;
        for (i = 0; i < 11 && !(b->hit_set & (1u << i)); i++) {}
        if (i < 11) {
            b->victim = (uint8_t)(victim = i);
        }
    }
    {
        unsigned i, k, count = 1;
        uint16_t resolved = 0;
        CtBattleTechMembers members;
        if (actor < 3 && kind == 2) {
            battle_tech_members(b, v, arg, &members);
            count = members.count;
        }
        /* Resolve at dispatch, as the source does before choosing its critical
           choreography. HP changes wait for animation completion. */
        for (k = 0; k < count; k++) {
            const CtBattleStats *attacker = &u->stats;
            if (actor < 3 && kind == 2) {
                unsigned seat = members.seat[k];
                if (seat >= 3) {
                    fault(b, arg);
                    return;
                }
                b->action_members |= (uint8_t)(1u << seat);
                b->member_facing[seat] = v->actors[b->units[seat].actor].facing;
                attacker = &b->units[seat].stats;
                if (!battle_stats_tech_effect((uint8_t)arg, k, &b->effect)) {
                    continue;
                }
            }
            weapon_operands(b, v);
            if (!resolve_targets(b, attacker, victim, &resolved)) {
                fault(b, b->effect.header[5]);
                return;
            }
        }
#ifndef CTA_SCRIPT_ONLY /* measurement builds (tools/checks/port_tech_timing.py): every action \
                           from the ROM scripts */
        /* PC attacks and techs use their source scripts (the weapon record's
           program for an attack, C1/45BB): only those carry the original
           sound cues (7C/7D weapon swings, C1/61EB) and frame-accurate
           rendezvous, Cyclone's included. */
        /* Enemy actions run their ROM scripts: on the SNES the Blue Imp's
           damage shows 99 frames into its attack, where the collapsed native
           choreography struck at 40, and its tech 7 spans 256 frames against
           the native 185 (tools/checks/battle_feet_compare.py). Gato's song keeps its
           verified native choreography. */
        if (actor >= 3 && kind == 2 && arg == 0x10) {
            b->choreographed =
                (uint8_t)battle_anim_begin(&b->animation, a, v->actors + b->units[victim].actor,
                                           CT_ANIM_ENEMY_TECH, (uint8_t)arg, 0);
        }
#endif
        if (!b->choreographed && script_begin(b, v, actor, victim, kind, arg,
                                              actor < 3 && kind == 2 ? &members : 0, b->hit_set)) {
            b->choreographed = 2;
        }
        /* MonSeqDat and YANBIN6 match the complete tracks for the DS techs.
           A missing script cannot fall through to the generic strike. */
        if (!b->choreographed && actor >= 3 && added_enemy(u)) {
            fault(b, 0xD8);
            return;
        }
        if (!b->choreographed) {
            EventActor *t = v->actors + b->units[victim].actor;
            a->facing = battle_anim_facing(t->x - a->x, t->y - a->y);
            pose(b, v, actor, actor < 3 ? 6 : 1);
        }
        if (count > 1 && b->choreographed != 2) {
            for (i = 0; i < 3; i++) {
                if (b->action_members & (1u << i)) {
                    pose(b, v, i, 49);
                }
            }
        }
    }
    ++b->revision;
}

static uint16_t item_mask(const CtBattle *b, unsigned id, unsigned selected)
{
    /* Only the three party seats can be an item's target, so only they are
       gathered: eleven copies were 696 bytes of stack under the battle tick. */
    CtBattleStats stats[BATTLE_PARTY_SEATS];
    unsigned i;
    uint16_t members = b->present;
    for (i = 0; i < BATTLE_PARTY_SEATS; i++) {
        stats[i] = b->units[i].stats;
        if (b->units[i].disarmed) {
            members &= (uint16_t)~(1u << i);
        }
    }
    return battle_item_target_mask((uint8_t)id, stats, members, (uint8_t)selected);
}

static int use_item(CtBattle *b, EventVm *v)
{
    unsigned id = b->action_item, slot, i;
    uint16_t mask = item_mask(b, id, b->victim);
    if (!mask) {
        return 0;
    }
    for (slot = 0; slot < 256; slot++) {
        if (v->system[SAVED_ITEM_IDS + slot] == id && v->system[SAVED_ITEM_COUNTS + slot]) {
            break;
        }
    }
    if (slot == 256) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        if (mask & (1u << i)) {
            int dead = !live(b->units + i);
            if (battle_item_apply((uint8_t)id, &b->units[i].stats, &b->rng, &b->damage) < 0) {
                return 0;
            }
            if (dead && live(b->units + i)) {
                pose(b, v, i, 3);
                battle_math_atb_finish(&b->units[i].atb, &b->units[i].stats);
            }
        }
    }
    if (!--v->system[SAVED_ITEM_COUNTS + slot]) {
        v->system[SAVED_ITEM_IDS + slot] = 0;
    }
    items_refresh(b, v);
    return 1;
}

static void popup(CtBattleUnit *u, const EventActor *a, unsigned value, unsigned kind)
{
    u->popup = 57;
    u->popup_value = (uint16_t)value;
    u->popup_kind = (uint8_t)kind;
    u->popup_x = a->x;
    u->popup_y = (int16_t)((a->fixed_y + 1) / 16);
    /* CC:EBB0 copies an enemy's E4:F600 record bytes 5/6 to $970B/$9716:
       the signed point its numbers rise from. The Dragon Tank's three
       parts share one position and differ only by this point. */
    const uint8_t *record = battle_enemy_record(a->sprite);
    if (record) {
        u->popup_x = (int16_t)(u->popup_x + (int8_t)record[5]);
        u->popup_y = (int16_t)(u->popup_y + (int8_t)record[6]);
    }
}

static void strike(CtBattle *b, EventVm *v)
{
    unsigned i;
    if (b->action_landed) {
        const CtBattleHit *h = b->pending_hits + b->victim;
        unsigned set = b->script.show_set;
        if (b->choreographed == 2 && h->strikes && set < h->strikes) {
            popup(b->units + b->victim, v->actors + b->units[b->victim].actor,
                  h->strike_damage[set], (h->strike_miss & (1u << set)) ? 1 : 0);
            b->animation_events |= CT_ANIM_STRIKE;
            ++b->animation_strikes;
            ++b->revision;
        }
        return;
    }
    b->action_landed = 1;
    b->animation_events |= CT_ANIM_STRIKE;
    ++b->animation_strikes;
    b->last_actor = b->actor;
    b->last_target = b->victim;
    b->last_missed = b->last_critical = 0;
    if (b->action_kind == 6) {
        CtBattleUnit *t = b->units + b->victim;
        const EventActor *ta = v->actors + t->actor;
        if (b->status_is_regen == STATUS_REVIVE) {
            popup(t, ta, revive_amount(&t->stats), 2);
        } else if (b->status_is_regen) {
            popup(t, ta, 5, 2);
        } else {
            popup(t, ta, b->status_amount[b->victim], 0);
        }
        ++b->revision;
        return;
    }
    if (b->action_kind >= 4) {
        ++b->revision;
        return;
    }
    if (b->action_kind == 3) {
        if (!use_item(b, v)) {
            b->last_missed = 1;
        }
        popup(b->units + b->victim, v->actors + b->units[b->victim].actor, b->damage,
              b->last_missed ? 1 : 2);
        persistent(b, v);
    } else {
        for (i = 0; i < 11; i++) {
            if ((b->hit_set & (1u << i)) && b->units[i].present) {
                CtBattleUnit *u = b->units + i;
                const CtBattleHit *hit = b->pending_hits + i;
                if (hit->strikes) {
                    popup(u, v->actors + u->actor, hit->strike_damage[0],
                          (hit->strike_miss & 1) ? 1 : 0);
                } else if (hit->damage || hit->mp_restore || hit->mp_damage || hit->missed) {
                    popup(u, v->actors + u->actor,
                          hit->damage       ? hit->damage
                          : hit->mp_restore ? hit->mp_restore
                                            : hit->mp_damage,
                          hit->missed    ? 1
                          : hit->healing ? 2
                                         : 0);
                }
                if (hit->drain_hp || hit->drain_mp) {
                    popup(b->units + b->actor, v->actors + b->units[b->actor].actor,
                          hit->drain_hp ? hit->drain_hp : hit->drain_mp, 2);
                }
                if (!hit->missed && !hit->healing && hit->damage && b->choreographed != 2 &&
                    !(b->choreographed && b->animation.kind == CT_ANIM_ENEMY_TECH &&
                      b->animation.argument == 0x10)) {
                    u->flash = 9;
                    u->hurt = 15;
                    battle_anim_pose_begin(&u->pose, v->actors + u->actor, CT_BATTLE_HURT,
                                           CT_POSE_ONCE);
                    battle_anim_pose_tick(&u->pose, v->actors + u->actor);
                }
            }
        }
        b->damage = b->pending_hits[b->victim].damage;
        b->last_missed = b->pending_hits[b->victim].missed;
        b->last_critical = b->pending_hits[b->victim].critical;
        if (b->actor < 3) {
            ++b->attacks;
        } else {
            ++b->enemy_attacks;
        }
    }
    ++b->revision;
}

static void record_enemy_reaction(const CtBattle *battle, CtBattleUnit *recipient)
{
    enum {
        TECH_COMMAND = 2,
        SECOND_ATTACK = 1,
        PC_ACTION_CLASS = 2,
        ENEMY_ACTION_CLASS = 1,
        ENEMY_ACTION_ELEMENT = 2,
    };

    const CtBattleUnit *attacker = battle->units + battle->actor;
    const uint8_t *action;
    unsigned selector;
    unsigned action_class;
    unsigned element;

    if (battle->actor < BATTLE_PARTY_SEATS) {
        selector = battle->action_kind == TECH_COMMAND ? battle->action_item
                                                       : ct_battle_pc_action_selector[attacker->id];
        action = ct_battle_pc_actions[selector];
        action_class = action[PC_ACTION_CLASS];
        element = battle->effect.element;
    } else {
        const CtDreamAttack *added = added_enemy(attacker) && battle->action_kind == TECH_COMMAND
                                         ? dream_battle_attack(battle->action_item)
                                         : 0;

        if (added) {
            action_class = added->action_class;
            element = added->element;
        } else {
            selector = enemy_attack_selector(attacker, battle->action_item == SECOND_ATTACK);
            action = battle->action_kind == TECH_COMMAND
                         ? ct_battle_tech_actions[battle->action_item]
                         : ct_battle_enemy_actions[selector];
            action_class = action[ENEMY_ACTION_CLASS];
            element = action[ENEMY_ACTION_ELEMENT];
        }
    }
    /* C1:D508 records every recipient's command, including allied enemy techs
       and CC effect FF. C1:8682 scans those same targets for reactions. */
    recipient->last_attacker = battle->actor;
    ct_battle_ai_reaction(&recipient->ai, (uint8_t)action_class,
                          battle->action_kind == TECH_COMMAND ? battle->action_item : 0);
    ct_battle_ai_element(&recipient->ai, (uint8_t)element);
}

/* C1:8626 looks for reactions once, over the targets of the action a turn
   committed. Counters run inside that scan, so an enemy's counter arms no
   other. C1:8E97 leaves out an enemy tech whose element has bit 3, such as a
   heal, and C1:8657 leaves out everything a confused enemy does. */
static int action_arms_reactions(const CtBattle *b, const EventVm *v)
{
    enum {
        TECH_COMMAND = 2,
        ITEM_COMMAND = 3,
        SUPPORT_ELEMENT = 8,
        BATTLE_FLAGS = 0x2989,
        NO_REACTIONS = 0x20
    };

    if (b->action_kind == ITEM_COMMAND || (v->system[BATTLE_FLAGS] & NO_REACTIONS)) {
        return 0;
    }
    if (b->actor < BATTLE_PARTY_SEATS) {
        return 1;
    }
    if (b->action_counter || (b->units[b->actor].stats.ailments & CONFUSED)) {
        return 0;
    }
    return b->action_kind != TECH_COMMAND || !(b->effect.element & SUPPORT_ELEMENT);
}

static unsigned enemies_awaiting_death_reaction(const CtBattle *b)
{
    unsigned waiting = 0;

    for (unsigned seat = BATTLE_PARTY_SEATS; seat < BATTLE_UNITS; ++seat) {
        if (b->units[seat].ai.dying) {
            waiting |= 1u << seat;
        }
    }
    return waiting;
}

/* A death reaction runs from the same C1:8626 scan as any other. An enemy the
   closing action felled has none unless it was a target of an action that arms
   reactions: Atropos XR's last tech (76) does not target her, and the blast 7F
   and every counter arm nothing. earlier holds the enemies already waiting. */
static void withdraw_unscanned_death_reactions(CtBattle *b, const EventVm *v, unsigned earlier)
{
    unsigned scanned = action_arms_reactions(b, v) ? b->hit_set : 0;
    unsigned unscanned = enemies_awaiting_death_reaction(b) & ~(earlier | scanned);

    for (unsigned seat = BATTLE_PARTY_SEATS; seat < BATTLE_UNITS; ++seat) {
        if (unscanned & (1u << seat)) {
            b->units[seat].counter = 0;
            b->units[seat].ai.dying = 0;
        }
    }
}

static void close_arrival(CtBattle *b, EventVm *v);

static void close_action(CtBattle *b, EventVm *v)
{
    CtBattleUnit *u = b->units + b->actor;
    unsigned i, drain_hp = 0, drain_mp = 0, sacrifice = 0, awaiting_death;
    if (!b->action_landed) {
        fault(b, 0xfe);
        return;
    }
    if (brings_enemies(b->action_kind)) {
        close_arrival(b, v);
        return;
    }
    if (b->action_kind == 6) {
        /* The HP goes at the span's end, as an action's does: measured at the
           close on the SNES, 65 frames after the popup. */
        CtBattleUnit *t = b->units + b->victim;
        if (b->status_is_regen == STATUS_REVIVE) {
            revive(b, v, b->victim);
        } else if (b->status_is_regen) {
            unsigned mp = t->stats.mp + 5u;
            t->stats.mp = (uint16_t)(mp > t->stats.max_mp ? t->stats.max_mp : mp);
        } else if (live(t)) {
            unsigned amount = b->status_amount[b->victim];
            if (amount >= t->stats.hp) {
                die(b, v, b->victim);
            } else {
                t->stats.hp -= (uint16_t)amount;
            }
        }
        persistent(b, v);
        b->action = 0;
        b->animation_events |= CT_ANIM_COMPLETE;
        ++b->animation_completions;
        if (!b->dying) {
            outcome(b, v);
        }
        ++b->revision;
        return;
    }
    if (b->action_kind >= 4) {
        /* The source animation has finished before the ordinary battle
           scanner can declare victory. A departure earns no KO rewards. */
        b->action = 0;
        u->planned = u->counter = u->ai.dying = 0;
        u->pose.mode = CT_POSE_OFF;
        v->actors[u->actor].visible = 0;
        b->dying &= (uint16_t)~(1u << b->actor);
        if (b->death_actor == b->actor) {
            b->death_actor = BATTLE_NONE;
        }
        b->animation_events |= CT_ANIM_COMPLETE;
        ++b->animation_completions;
        outcome(b, v);
        ++b->revision;
        return;
    }
    awaiting_death = enemies_awaiting_death_reaction(b);
    if (b->action_kind != 3) {
        for (i = 0; i < 11; i++) {
            if ((b->hit_set & (1u << i)) && b->units[i].present) {
                CtBattleUnit *t = b->units + i;
                const CtBattleHit *hit = b->pending_hits + i;
                unsigned amount = hit->damage;
                /* C1/D508 records the command even on a miss; reactions use the
                   last attempted command, not an earlier hit's attacker/tech. */
                if (i >= BATTLE_PARTY_SEATS) {
                    record_enemy_reaction(b, t);
                }
                if (hit->missed) {
                    continue;
                }
                if (hit->charm && i >= 3) {
                    /* C1/E9D5: the charm item while it is still there (even an
                       empty one), else the drop; C1/BC20 then reports the item, or
                       message 13 when there was none to take. */
                    const uint8_t *r = enemy_rewards(t);
                    unsigned item = 0;
                    if (hit->charm == 2 && !(t->loot_taken & ENEMY_CHARM_TAKEN)) {
                        item = r[5];
                        t->loot_taken |= ENEMY_CHARM_TAKEN;
                        source_divergence_charm_taken(v, t->actor);
                    } else if (!(t->loot_taken & ENEMY_DROP_TAKEN)) {
                        item = enemy_drop(t);
                        t->loot_taken |= ENEMY_DROP_TAKEN;
                    }
                    if (item) {
                        add_item(v, item);
                        items_refresh(b, v);
                    }
                    system_message(
                        b, v, item ? CT_BATTLE_SYSTEM_GOT_ITEM : CT_BATTLE_SYSTEM_THOUGHT_COUNTED,
                        item);
                }
                if (hit->lethal) {
                    die(b, v, i);
                } else if (hit->healing) {
                    unsigned hp = t->stats.hp + amount;
                    int was_dead = !live(t);
                    t->stats.hp = (uint16_t)(hp > t->stats.max_hp ? t->stats.max_hp : hp);
                    if (t->stats.hp) {
                        t->stats.status &= 0x7F;
                        if (was_dead) {
                            pose(b, v, i, 3);
                            battle_math_atb_finish(&t->atb, &t->stats);
                        }
                    }
                } else if (live(t)) {
                    if (amount >= t->stats.hp) {
                        die(b, v, i);
                    } else {
                        t->stats.hp -= (uint16_t)amount;
                    }
                    if (i < 3 && b->actor >= 3 && !b->action_counter && amount && live(t) &&
                        !(t->stats.ailments & 0x8F) &&
                        battle_mirror_counter(&t->stats, &b->effect, &b->rng)) {
                        t->counter = b->actor + 1;
                    }
                }
                if (hit->mp_restore) {
                    unsigned mp = t->stats.mp + hit->mp_restore;
                    t->stats.mp = (uint16_t)(mp > t->stats.max_mp ? t->stats.max_mp : mp);
                }
                if (hit->mp_damage) {
                    t->stats.mp =
                        (uint16_t)(hit->mp_damage >= t->stats.mp ? 0
                                                                 : t->stats.mp - hit->mp_damage);
                }
                drain_hp += hit->drain_hp;
                drain_mp += hit->drain_mp;
                sacrifice |= hit->sacrifice;
            }
        }
    }
    if (sacrifice && live(u)) {
        die(b, v, b->actor);
    }
    withdraw_unscanned_death_reactions(b, v, awaiting_death);
    if (drain_hp) {
        unsigned hp = u->stats.hp + drain_hp;
        u->stats.hp = (uint16_t)(hp > u->stats.max_hp ? u->stats.max_hp : hp);
    }
    if (drain_mp) {
        unsigned mp = u->stats.mp + drain_mp;
        u->stats.mp = (uint16_t)(mp > u->stats.max_mp ? u->stats.max_mp : mp);
    }
    if (b->actor < 3 && !b->choreographed) {
        v->actors[u->actor].facing = b->action_facing;
    }
    persistent(b, v);
    b->action = 0;
    pose(b, v, b->actor, 3);
    b->animation_events |= CT_ANIM_COMPLETE;
    ++b->animation_completions;
    if (!b->action_counter) {
        battle_math_atb_finish(&u->atb, &u->stats);
        if (b->actor >= 3) {
            u->planned = 0;
        }
    } else if (b->actor >= BATTLE_PARTY_SEATS) {
        if (u->ai.counter_pending) {
            u->counter = 1;
        } else {
            u->ai.dying = 0;
        }
    }
    if (!b->action_counter || b->actor >= 3) {
        u->queued = 0;
    }
    if (b->actor < 3 && b->action_kind == 2) {
        CtBattleTechMembers m;
        unsigned k;
        battle_tech_members(b, v, b->action_item, &m);
        for (k = 0; k < m.count; k++) {
            if (m.seat[k] < 3) {
                unsigned seat = m.seat[k], factor = 0, reload;
                CtBattleUnit *p = b->units + seat;
                p->queued = 0;
                p->queued_members = 0;
                battle_math_atb_finish(&p->atb, &p->stats);
                if (k) {
                    factor = ct_battle_bank_cc[(k == 1 ? 0x2BDC : 0x2BEB) + b->action_item] & 15;
                }
                reload = p->atb.remaining + p->atb.remaining * factor / 10;
                p->atb.remaining = (uint8_t)(reload > 255 ? 255 : reload);
                p->atb.bar = p->atb.remaining; /* C1/BE17 mirrors it to $9F22 */
                if (live(p)) {
                    v->actors[p->actor].facing = b->member_facing[seat];
                    pose(b, v, seat, 3);
                }
            }
        }
    }
    if (action_arms_reactions(b, v)) {
        for (i = BATTLE_PARTY_SEATS; i < BATTLE_UNITS; ++i) {
            if ((b->hit_set & (1u << i)) && live(b->units + i) &&
                !(b->units[i].stats.ailments & 0x8F)) {
                b->units[i].counter = 4;
            }
        }
    }
    if (b->selected == b->actor && !b->action_counter) {
        /* A list left open with nobody choosing would hold Wait mode's gauges. */
        b->selected = BATTLE_NONE;
        b->menu = BATTLE_COMMAND;
        b->menu_open = 0;
    }
    if (!b->dying) {
        outcome(b, v);
    }
    ++b->revision;
}

/* CD:0453 uploads $0F80 bytes in $0400-byte chunks (CD:3F47), then
   CD:048C waits once, CD:0492 waits fifteen times, and CD:04A2 waits once.
   A negative arena kind skips the display restore and its sixteen waits. */
static uint8_t effect_recovery_frames(const CtBattle *battle, const EventVm *events)
{
    enum {
        ARENA_RESTORE_BYTES = 0x0F80,
        DMA_CHUNK_BYTES = 0x0400,
        PALETTE_COMMIT_FRAMES = 1,
        DISPLAY_COMMIT_FRAMES = 1,
        DISPLAY_SETTLE_FRAMES = 15,
        ARENA_KEEP_DISPLAY = 0x80,
        NO_EFFECT = 0xFF,
    };

    const CtBattleProgram *program = &battle->script.program;
    unsigned frames;

    if (events->scene == BATTLE_STAGE_SCENE || !program->done || program->fx == NO_EFFECT) {
        return 0;
    }
    frames = (ARENA_RESTORE_BYTES + DMA_CHUNK_BYTES - 1) / DMA_CHUNK_BYTES;
    frames += PALETTE_COMMIT_FRAMES;
    if (!(program->arena_kind & ARENA_KEEP_DISPLAY)) {
        frames += DISPLAY_COMMIT_FRAMES + DISPLAY_SETTLE_FRAMES;
    }
    return (uint8_t)frames;
}

/* What op F8 (CD/17BE) asked for: one room colour over another, in the base palette page and
   the live one, marked for upload. */
static void room_colour_copy(CtBattleProgram *program, uint8_t *system)
{
    enum { BASE_PAGE = 0x2000, LIVE_PAGE = 0x2200, MARKS = 0x3A00 };

    unsigned from = program->copied_from, to = program->copied_to;

    if (!to) {
        return;
    }
    memcpy(system + BASE_PAGE + to * 2, system + BASE_PAGE + from * 2, 2);
    memcpy(system + LIVE_PAGE + to * 2, system + LIVE_PAGE + from * 2, 2);
    system[MARKS + to / 8] |= (uint8_t)(1u << (to & 7));
    program->copied_to = 0;
}

static void action_tick(CtBattle *b, EventVm *v)
{
    CtBattleUnit *u = b->units + b->actor;
    EventActor *a = v->actors + u->actor;
    ++b->action_frame;
    if (b->choreographed == 2) {
        unsigned events = battle_script_tick(&b->script);
        if ((events & CT_SCRIPT_PALETTE_SWAP) && v->scene != 172) {
            event_battle_palette_swap(v);
        }
        room_colour_copy(&b->script.program, v->system);
        script_sync(b, v, 0);
        if (events & CT_SCRIPT_SHOW) {
            strike(b, v);
        }
        if (events & (CT_SCRIPT_END | CT_SCRIPT_FAULT)) {
            if (events & CT_SCRIPT_FAULT) {
                b->unsupported_op = b->script.fault_op;
            }
            if (!b->action_landed) {
                strike(b, v);
            }
            b->effect_recovery = effect_recovery_frames(b, v);
            script_sync(b, v, 1);
            b->script.on = 0;
            close_action(b, v);
        }
        return;
    }
    if (b->choreographed) {
        unsigned events = battle_anim_tick(&b->animation, a);
        b->animation_events |= (uint8_t)events;
        if (events & (CT_ANIM_TARGET_FLINCH | CT_ANIM_TARGET_IDLE)) {
            unsigned i;
            for (i = 0; i < 11; i++) {
                if ((b->hit_set & (1u << i)) && live(b->units + i)) {
                    CtBattleUnit *t = b->units + i;
                    if (events & CT_ANIM_TARGET_FLINCH) {
                        /* Song track3 uses loop09 (window24), not the ordinary
                           damage hurt14. No source flash69 accompanies it. */
                        t->hurt = 181;
                        battle_anim_pose_begin(&t->pose, v->actors + t->actor, CT_BATTLE_FLINCH,
                                               CT_POSE_LOOP);
                        battle_anim_pose_tick(&t->pose, v->actors + t->actor);
                    } else {
                        /* Source06:03 requests this exact first idle cell even
                           below the normal low-HP/status idle threshold. */
                        t->hurt = 0;
                        battle_anim_pose_begin(&t->pose, v->actors + t->actor, CT_BATTLE_IDLE,
                                               CT_POSE_HOLD);
                        battle_anim_pose_tick(&t->pose, v->actors + t->actor);
                    }
                }
            }
        }
        if (events & CT_ANIM_TARGET_BLINK) {
            /* Op 6C's white half: four frames on, the next five off. */
            unsigned i;
            for (i = 0; i < 11; i++) {
                if ((b->hit_set & (1u << i)) && live(b->units + i)) {
                    b->units[i].flash = 4;
                }
            }
        }
        if (events & CT_ANIM_STRIKE) {
            strike(b, v);
        }
        if (events & CT_ANIM_BEAT) {
            unsigned i;
            for (i = 0; i < 11; i++) {
                if ((b->hit_set & (1u << i)) && !b->pending_hits[i].missed) {
                    b->units[i].flash = 9;
                }
            }
        }
        if (events & CT_ANIM_COMPLETE) {
            close_action(b, v);
        }
        return;
    }
    /* Special-tech/effect tracks outside the first slice retain the bounded
       previous host while their command dispatcher is ported. */
    if (!b->action_stage) {
        EventActor *ta = v->actors + b->units[b->victim].actor;
        int gx = ta->x + (a->x < ta->x ? -16 : 16), gy = ta->y;
        if (b->action_kind == 3 || b->action_kind == 2 || step(a, gx, gy)) {
            b->action_stage = 1;
            b->action_frame = 0;
            pose(b, v, b->actor, b->actor < 3 ? 49 : 2);
        }
        return;
    }
    if (b->action_stage == 1) {
        if (b->action_frame == 15) {
            strike(b, v);
        }
        if (b->action_frame < 35) {
            return;
        }
        b->action_stage = 2;
        b->action_frame = 0;
        pose(b, v, b->actor, b->actor < 3 ? 6 : 1);
    }
    if (step(a, b->action_x, b->action_y)) {
        close_action(b, v);
    }
}
