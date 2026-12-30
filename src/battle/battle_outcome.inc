/* Rewards, revival and defeat of a combatant. Part of battle.c. */

static void persistent(CtBattle *b, EventVm *v)
{
    unsigned i;
    for (i = 0; i < 3; i++) {
        if (b->units[i].present) {
            CtBattleUnit *u = b->units + i;
            uint8_t *s = v->system + SAVED_SHEETS + u->id * 80;
            store16(s + 3, u->stats.hp);
            store16(s + 7, u->stats.mp);
            s[0x1d] = u->stats.status;
        }
    }
    v->system[SAVED_DEMO_BATTLE + 1] = b->rng.index;
}

static void add_item(EventVm *v, unsigned id)
{
    unsigned i, empty = 256;
    if (!id) {
        return;
    }
    for (i = 0; i < 256; i++) {
        if (v->system[SAVED_ITEM_IDS + i] == id) {
            if (v->system[SAVED_ITEM_COUNTS + i] < 99) {
                ++v->system[SAVED_ITEM_COUNTS + i];
            }
            extras_register_item(v->system + 0x2F00, id);
            return;
        }
        if (empty == 256 && !v->system[SAVED_ITEM_IDS + i]) {
            empty = i;
        }
    }
    if (empty < 256) {
        v->system[SAVED_ITEM_IDS + empty] = (uint8_t)id;
        v->system[SAVED_ITEM_COUNTS + empty] = 1;
        extras_register_item(v->system + 0x2F00, id);
    }
}

int battle_scripted_loss_effect(const EventVm *v)
{
    return !battle_magus_stage(v) && (v->system[SAVED_BATTLE_ROOM_FLAGS] & 0x20) &&
           (v->system[SAVED_BATTLE_RESULT_FLAGS] & 0x11);
}

/* C1:F9EB checks recruited bits and B1BE's inverse battle-seat map.
   An active member remains excluded even when knocked out. */
enum { TECH_SET_BYTES = (CT_TECH_END + 7) / 8 };

static void tech_set_add(uint8_t set[TECH_SET_BYTES], unsigned tech)
{
    set[tech / 8] |= (uint8_t)(1u << tech % 8);
}

/* Every tech the save knows: $2837 + character holds the single ones, $283E + pair three
   duals and $284D + trio one triple, all from bit 7 down. */
static void known_techs(const EventVm *v, uint8_t set[TECH_SET_BYTES])
{
    enum { DUALS_A_PAIR = 3, SAVED_TRIPLES = 0x284D };

    unsigned character, i, tech;

    memset(set, 0, TECH_SET_BYTES);
    for (character = 0; character < CT_BATTLE_PC_COUNT; ++character) {
        for (i = 0; i < ct_battle_tech_ranges[character][1]; ++i) {
            if (v->system[SAVED_TECHS + character] & (0x80u >> i)) {
                tech_set_add(set, ct_battle_tech_ranges[character][0] + i);
            }
        }
    }
    for (tech = CT_TECH_FIRST_DUAL; tech < CT_TECH_FIRST_TRIPLE; ++tech) {
        i = tech - CT_TECH_FIRST_DUAL;
        if (v->system[SAVED_COMBOS + i / DUALS_A_PAIR] & (0x80u >> i % DUALS_A_PAIR)) {
            tech_set_add(set, tech);
        }
    }
    for (tech = CT_TECH_FIRST_TRIPLE; tech < CT_TECH_END; ++tech) {
        if (v->system[SAVED_TRIPLES + tech - CT_TECH_FIRST_TRIPLE] & 0x80) {
            tech_set_add(set, tech);
        }
    }
}

/* List the techs known now and not `before`: singles, then duals, then triples. */
static void list_new_techs(CtBattle *b, const EventVm *v, const uint8_t before[TECH_SET_BYTES])
{
    uint8_t now[TECH_SET_BYTES];
    unsigned tech;

    known_techs(v, now);
    b->learned_count = 0;
    for (tech = 0; tech < CT_TECH_END && b->learned_count < BATTLE_LEARNED_TECHS; ++tech) {
        if ((now[tech / 8] & ~before[tech / 8]) >> tech % 8 & 1) {
            b->learned_techs[b->learned_count++] = (uint8_t)tech;
        }
    }
}

static void reserve_rewards(const CtBattle *battle_state, EventVm *events)
{
    enum { RECRUITED = 0x29AF, FIRST_MEMBER = 0x80 };

    unsigned character;

    for (character = 0; character < CT_BATTLE_PC_COUNT; ++character) {
        unsigned seat;

        if (!(events->system[RECRUITED] & (FIRST_MEMBER >> character))) {
            continue;
        }
        for (seat = 0; seat < BATTLE_PARTY_SEATS; ++seat) {
            const CtBattleUnit *member = battle_state->units + seat;

            if (member->present && member->id == character) {
                break;
            }
        }
        if (seat == BATTLE_PARTY_SEATS) {
            battle_stats_reserve_reward(events, (uint8_t)character, battle_state->reward_xp);
        }
    }
}

static void outcome(CtBattle *b, EventVm *v)
{
    enum { VICTORY_POSE = 10, NO_VICTORY_POSE = 1 };
#ifdef CTA_DEVELOPER_MENU
    if (g_battle_lab.active) {
        return;
    }
#endif
    unsigned i, pcs = 0, enemies = 0;
    if (b->effect_recovery || b->revives) {
        return;
    }
    for (i = 3; i < 11; i++) {
        if (b->units[i].ai.dying && b->units[i].counter) {
            return;
        }
    }
    for (i = 0; i < 11; i++) {
        if (live(b->units + i)) {
            if (i < 3) {
                ++pcs;
            } else {
                ++enemies;
            }
        }
    }
    if (pcs && enemies) {
        return;
    }
    persistent(b, v);
    b->timer = 58;
    b->selected = BATTLE_NONE;
    b->menu = BATTLE_COMMAND;
    b->phase = pcs ? BATTLE_VICTORY : BATTLE_DEFEAT;
    /* C1:813D/817A publishes the outcome independently of the field's
       later acknowledgment. Gato's script branches on this byte. */
    v->global[STORY_BATTLE_LOST] = (uint8_t)!pcs;
    /* C1:814F's eight visits, then 3557's 64-frame ladder. CD:03B4
       adds the end-of-battle staging before the special defeat fade. */
    if (!pcs) {
        b->timer = (uint16_t)(battle_scripted_loss_effect(v) ? 103 : 81);
    }
    for (i = 0; !pcs && i < BATTLE_PARTY_SEATS; ++i) {
        if (b->units[i].disarmed && standing(b->units + i)) {
            pose(b, v, i, CT_BATTLE_FALLEN_POSE); /* C1:B7F2 lays every member down */
        }
    }
    if (pcs && !b->rewards_applied) {
        b->rewards_applied = 1;
        if (!(v->system[SAVED_BATTLE_FLAGS] & 0x20) && !v->system[0x2880]) {
            uint32_t gold = event_gold(v) + b->reward_gold;
            uint8_t known[TECH_SET_BYTES];
            known_techs(v, known);
            if (gold > 9999999) {
                gold = 9999999;
            }
            v->system[SAVED_GOLD] = (uint8_t)gold;
            v->system[SAVED_GOLD + 1] = (uint8_t)(gold >> 8);
            v->system[SAVED_GOLD + 2] = (uint8_t)(gold >> 16);
            for (i = 0; i < 3; i++) {
                if (live(b->units + i)) {
                    b->learned |=
                        (uint8_t)battle_stats_reward(v, b->units[i].id, b->reward_xp, b->reward_tp);
                }
            }
            list_new_techs(b, v, known);
            for (i = 3; i < 11; i++) {
                if (b->units[i].present && !b->units[i].stats.hp &&
                    !(b->units[i].loot_taken & (ENEMY_DROP_TAKEN | ENEMY_ROSTER_REMOVED))) {
                    add_item(v, enemy_drop(b->units + i));
                }
            }
            reserve_rewards(b, v);
            battle_results_plan(b);
        }
        /* C1:35A9: a fight whose flags have bit 0, as each of the Lavos shell's forms, ends
           with the party as it stood. */
        int posed = !b->core.on && !(v->system[SAVED_BATTLE_FLAGS] & NO_VICTORY_POSE);
        for (i = 0; posed && i < BATTLE_PARTY_SEATS; ++i) {
            if (live(b->units + i)) {
                pose(b, v, i, VICTORY_POSE);
            }
        }
    }
    ++b->revision;
}

/* C1:B30F: GreenDream's flag in +22; a fall spends it for the rest of the fight. */
enum {
    AUTO_REVIVE = 0x80,
    REVIVE_TECH = 0x7A,
    STATUS_POISON = 0,
    STATUS_REGEN = 1,
    STATUS_REVIVE = 2
};

/* C1:B31C: the fallen wearer comes back with five times its magic in HP. */
static unsigned revive_amount(const CtBattleStats *s)
{
    unsigned amount = s->magic * 5u;
    return amount > s->max_hp ? s->max_hp : amount;
}

static void revive(CtBattle *b, EventVm *v, unsigned seat)
{
    enum { STANDING = 3 };

    CtBattleUnit *u = b->units + seat;

    u->stats.hp = (uint16_t)revive_amount(&u->stats);
    u->stats.status &= (uint8_t)~0x80u;
    pose(b, v, seat, STANDING);
    battle_math_atb_finish(&u->atb, &u->stats);
}

/* C0:05B2-05C2: an object the script loads as a type 6 enemy enters the fight
   with bit 40 of $29C6 set, and CF:FE48 then skips its death effect. The body
   stays standing for the scene that follows. */
static int body_stays(const EventVm *v, const CtBattleUnit *u)
{
    enum { OBJECT_TYPE = 0x1100, STANDING_ENEMY = 6 };

    return v->system[OBJECT_TYPE + u->actor * 2] == STANDING_ENEMY;
}

static void die(CtBattle *b, EventVm *v, unsigned t)
{
#ifdef CTA_DEVELOPER_MENU
    /* Samples retain their actor and palette after lethal presentations. */
    if (g_battle_lab.active) {
        b->units[t].stats.hp = 1;
        return;
    }
#endif
    CtBattleUnit *u = b->units + t;
    unsigned i, k;
    if (!u->stats.hp) {
        return;
    }
    u->stats.hp = 0;
    u->stats.status |= 0x80;
    u->queued = 0;
    u->counter = 0;
    if (t >= 3) {
        const uint8_t *r = enemy_rewards(u);
        b->reward_xp += ct_battle_u16(r);
        b->reward_gold += ct_battle_u16(r + 2);
        b->reward_tp += r[6];
        b->defeated |= (uint8_t)(1u << (t - 3));
        /* The original scans corpses one at a time after the action closes. */
        if (dream_devourer(u)) {
            /* DS 02142B60 dispatches the enemy knockout sequence before
               the result scan. Atel592:0382 reuses the body after battle. */
            b->dying |= 1u << t;
            u->pose.mode = CT_POSE_OFF;
            return;
        }
        if (!body_stays(v, u)) {
            b->dying |= 1u << t;
        }
        if (ct_battle_ai_begin_death(&u->ai)) {
            u->counter = 4;
        }
        u->pose.mode = CT_POSE_OFF;
    } else {
        /* A reserved partner falling cancels the queued command atomically.
           MP is charged only at dispatch, so cancellation needs no refund. */
        for (i = 0; i < 3; i++) {
            if ((i == t || b->units[i].queued == 1) && (b->units[i].queued_members & (1u << t))) {
                unsigned members = b->units[i].queued_members;
                for (k = 0; k < 3; k++) {
                    if (members & (1u << k)) {
                        b->units[k].queued = 0;
                        b->units[k].queued_members = 0;
                        battle_math_atb_finish(&b->units[k].atb, &b->units[k].stats);
                    }
                }
            }
        }
        if (u->stats.immunity[0] & AUTO_REVIVE) {
            u->stats.immunity[0] &= (uint8_t)~AUTO_REVIVE;
            b->revives |= (uint8_t)(1u << t);
        }
        pose(b, v, t, 8);
        if (b->selected == t) {
            b->selected = BATTLE_NONE;
            b->menu = BATTLE_COMMAND;
        }
    }
}

/* C1:8AF3: HP Down takes a point with no action, number or pause. Returns
   whether the seat fell. */
static int leak_hp(CtBattle *b, EventVm *v, unsigned seat)
{
    CtBattleUnit *u = b->units + seat;

    if (!battle_status_leak(&u->stats)) {
        return 0;
    }
    ++b->revision;
    if (u->stats.hp > 1) {
        --u->stats.hp;
        return 0;
    }
    die(b, v, seat);
    return 1;
}

static int step(EventActor *a, int x, int y)
{
    int dx = x - a->x, dy = y - a->y;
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
    position(a, a->x + dx, a->y + dy);
    return a->x == x && a->y == y;
}
