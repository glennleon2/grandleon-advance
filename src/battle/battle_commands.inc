/* The player's commands: tech lists, cursors, aiming and the queue. Part of battle.c. */

static unsigned remembered(const CtBattle *b, const EventVm *v, unsigned slot)
{
    unsigned id = b->units[b->selected].id;
    if (id > 6 || !(v->system[SAVED_SCREEN_OPTIONS] & (slot ? 0x80 : 0x40))) {
        return 0;
    }
    return cursor_memory[id][slot];
}

/* C1/CBF6: a Silver Stud (A2) halves a cost, rounding up, and a Gold Stud (A3)
   halves it twice. */
unsigned battle_tech_charge(unsigned cost, unsigned accessory)
{
    const CtArenaEquipment *gear = arena_equipment(accessory);
    if (accessory == 0xA2 || accessory == 0xA3 || (gear && gear->effect == CT_GEAR_HALF_MP)) {
        cost = (cost + 1) >> 1;
    }
    return accessory == 0xA3 ? (cost + 1) >> 1 : cost;
}

/* C1/CB93: the participants are CC/249F[(CC/1BEB[id*11] & 7F) * 3 + k]
   (characters, FF none); C1/CB48-CB7A: participant k pays
   CC/253B[CC/1BF0[id*11 + k] & 7F]. */
void battle_tech_members(const CtBattle *b, const EventVm *v, unsigned id, CtBattleTechMembers *out)
{
    unsigned group = ct_battle_pc_actions[id][0] & 0x7F, k, s;
    out->count = 0;
    for (k = 0; k < 3; k++) {
        unsigned c = ct_battle_bank_cc[0x249F + group * 3 + k], cost, accessory;
        if (c == 0xFF) {
            break;
        }
        cost = ct_battle_tech_mp[ct_battle_pc_actions[id][5 + k] & 0x7F];
        accessory = c < 7 ? v->system[SAVED_SHEETS + c * 80 + 0x2A] : 0;
        cost = battle_tech_charge(cost, accessory);
        for (s = 0; s < 3; s++) {
            if (b->units[s].present && b->units[s].id == c) {
                break;
            }
        }
        out->seat[k] = (uint8_t)(s < 3 ? s : BATTLE_NONE);
        out->cost[k] = (uint8_t)cost;
        out->count = (uint8_t)(k + 1);
    }
}

/* A partner is available while it waits in the ready queue (C1/103E). */
static int ready(const CtBattle *b, unsigned s)
{
    return s < 3 && live(b->units + s) && !(b->units[s].stats.ailments & 0x86) &&
           !berserk(&b->units[s].stats) && b->units[s].atb.phase == CT_ATB_READY &&
           !b->units[s].queued;
}

/* FD:AB30: when its gauge fills, a berserk member attacks a random living
   enemy, and a confused one attacks any living unit but itself. */
static int uncontrolled_attack(CtBattle *b, EventVm *v, unsigned seat)
{
    enum { ATTACK = 1 };

    const CtBattleUnit *u = b->units + seat;
    unsigned first = berserk(&u->stats) ? BATTLE_PARTY_SEATS : 0;
    unsigned victim;

    if ((!first && !(u->stats.ailments & CONFUSED)) || (u->stats.ailments & ASLEEP_OR_STOPPED) ||
        !live(u) || u->queued || u->atb.phase != CT_ATB_READY ||
        target(b, v, seat, BATTLE_PARTY_SEATS, BATTLE_UNITS, 6) == BATTLE_NONE) {
        return 0;
    }
    do {
        victim = battle_math_random(&b->rng, BATTLE_UNITS, (uint8_t)first);
    } while (victim == seat || !live(b->units + victim));
    b->action_counter = 0;
    start_action(b, v, seat, victim, ATTACK, 0);
    return 1;
}

/* 0 usable, else the message saying why: 1 someone is short of MP, 4 a
   partner is not ready, 5 Grand Dream without the Grandleon. */
static unsigned tech_block(const CtBattle *b, const EventVm *v, unsigned id)
{
    CtBattleTechMembers m;
    unsigned k, s, block = 0;
    battle_tech_members(b, v, id, &m);
    for (k = 0; k < m.count; k++) {
        s = m.seat[k];
        if (s >= 3) {
            return 4; /* not in the party: no record lists it */
        }
        if (b->units[s].stats.ailments & 8) {
            return 3;
        }
        if (b->units[s].stats.mp < m.cost[k]) {
            block = 1;
        } else if (s != b->selected && !ready(b, s) && !block) {
            block = 4;
        }
    }
    /* C1/0FE3: Grand Dream also needs Frog's Grandleon ($1C48 holds each
       seat's weapon, filled from the sheet's +29). */
    if (id == 0x74 && v->system[SAVED_SHEETS + 4 * 80 + 0x29] != 0x42 && !block) {
        block = 5;
    }
    return block;
}

int battle_tech_usable(const CtBattle *b, const EventVm *v, unsigned id)
{
    return !tech_block(b, v, id);
}

enum {
    COMBO_CHARACTERS = 7,
    COMBO_FIRST_DUAL = CT_TECH_FIRST_DUAL,
    COMBO_FIRST_TRIPLE = CT_TECH_FIRST_TRIPLE,
    COMBO_END = CT_TECH_END,
    COMBO_MAX_DUALS = 6
};

/* Each character's party seat, the first that holds them; BATTLE_NONE for the absent. */
static void party_seats(const CtBattle *b, uint8_t seats[COMBO_CHARACTERS])
{
    unsigned s;

    memset(seats, BATTLE_NONE, COMBO_CHARACTERS);
    for (s = 3; s--;) {
        if (b->units[s].present && b->units[s].id < COMBO_CHARACTERS) {
            seats[b->units[s].id] = (uint8_t)s;
        }
    }
}

/* Whether combo `id` has exactly `count` members, all in the party and one of them in seat
   `selected` (BATTLE_NONE: whoever chooses). battle_tech_members' records without the
   prices, which only a listed combo needs. */
static int combo_seated(const uint8_t *seats, unsigned id, unsigned count, unsigned selected)
{
    const uint8_t *members = ct_battle_bank_cc + 0x249F + (ct_battle_pc_actions[id][0] & 0x7F) * 3;
    int chosen = selected == BATTLE_NONE;
    unsigned k;

    for (k = 0; k < count; k++) {
        if (members[k] >= COMBO_CHARACTERS || seats[members[k]] == BATTLE_NONE) {
            return 0;
        }
        chosen |= seats[members[k]] == selected;
    }
    return chosen && (count == 3 || members[count] == 0xFF);
}

/* C1/CA1A: learned duals ($283E + n, three bits per pair record, MSB
   first) whose two characters are both in the party, one of them this
   member, six at most; C1/CCCB: then the first learned triple ($284D + n,
   bit 7) whose three characters are all in the party. */
static unsigned combos(const CtBattle *b, const EventVm *v, uint8_t *ids, uint8_t *split)
{
    const uint8_t *duals = v->system + SAVED_COMBOS;
    const uint8_t *triples = v->system + 0x284D;
    uint8_t seats[COMBO_CHARACTERS];
    unsigned id = COMBO_FIRST_DUAL;
    unsigned n = 0;

    party_seats(b, seats);
    for (; id < COMBO_FIRST_TRIPLE && n < COMBO_MAX_DUALS; duals++) {
        unsigned bit;

        for (bit = 0x80; bit >= 0x20 && n < COMBO_MAX_DUALS; bit >>= 1, id++) {
            if ((*duals & bit) && combo_seated(seats, id, 2, b->selected)) {
                if (ids) {
                    ids[n] = (uint8_t)id;
                }
                ++n;
            }
        }
    }
    if (split) {
        *split = (uint8_t)n;
    }
    for (id = COMBO_FIRST_TRIPLE; id < COMBO_END; id++, triples++) {
        if ((*triples & 0x80) && combo_seated(seats, id, 3, BATTLE_NONE)) {
            if (ids) {
                ids[n] = (uint8_t)id;
            }
            ++n;
            break;
        }
    }
    return n;
}

int battle_combos_learned(const EventVm *v)
{
    unsigned i;
    for (i = 0x283E; i < 0x285C; i++) {
        if (v->system[i]) {
            return 1;
        }
    }
    return 0;
}

unsigned battle_party_size(const CtBattle *b)
{
    unsigned s, n = 0;
    for (s = 0; s < 3; s++) {
        n += b->units[s].present != 0;
    }
    return n;
}

int battle_combo_shown(const CtBattle *b, const EventVm *v)
{
    return battle_party_size(b) >= 2 && battle_combos_learned(v);
}

/* Whether a combo tab (0 Double, 1 Triple) exists for this party and holds
   something that can be chosen now; downed or unready partners grey it. */
int battle_combo_tab_usable(const CtBattle *b, const EventVm *v, unsigned tab)
{
    uint8_t ids[8], split;
    unsigned n, i;
    if (b->selected >= 3 || battle_party_size(b) < (tab ? 3u : 2u)) {
        return 0;
    }
    n = combos(b, v, ids, &split);
    for (i = tab ? split : 0; i < (tab ? n : split); i++) {
        if (!tech_block(b, v, ids[i])) {
            return 1;
        }
    }
    return 0;
}

int battle_command_usable(const CtBattle *b, const EventVm *v, unsigned command)
{
    uint8_t ids[8];
    unsigned n = 0, i;
    if (b->selected >= 3) {
        return 0;
    }
    if (command == BATTLE_TECH) {
        unsigned id = b->units[b->selected].id, base = ct_battle_tech_ranges[id][0];
        for (n = 0; n < v->system[SAVED_TECH_COUNTS + id] && n < 8; n++) {
            ids[n] = (uint8_t)(base + n);
        }
    } else if (command == BATTLE_COMBO) {
        if (!battle_combo_shown(b, v)) {
            return 0;
        }
        n = combos(b, v, ids, 0);
    } else {
        return 1;
    }
    for (i = 0; i < n; i++) {
        if (!tech_block(b, v, ids[i])) {
            return 1;
        }
    }
    return 0;
}

unsigned battle_combo_count(const CtBattle *b, const EventVm *v)
{
    return b->selected < 3 && battle_combo_shown(b, v) ? combos(b, v, 0, 0) : 0;
}

/* Attack can always be chosen, Item while anything is in stock, Tech and
   Combo while lit. */
static int command_enabled(const CtBattle *b, const EventVm *v, unsigned c)
{
    return c == BATTLE_ATTACK || (c == BATTLE_ITEM ? b->has_items : battle_command_usable(b, v, c));
}

/* The remembered command, unless it is Combo and no combo is left, or it
   is greyed now (the cursor then starts on Attack). */
static unsigned command_memory(const CtBattle *b, const EventVm *v)
{
    unsigned c = remembered(b, v, 0);
    if (c == BATTLE_COMBO && !battle_combo_count(b, v)) {
        c = BATTLE_TECH;
    }
    return command_enabled(b, v, c) ? c : BATTLE_ATTACK;
}

/* A list entry the cursor may rest on: items always, techs and combos
   while they can be chosen. */
static int entry_enabled(const CtBattle *b, const EventVm *v, unsigned at)
{
    return b->menu == BATTLE_ITEMS || !tech_block(b, v, b->choice_items[at]);
}

/* The open list's entries: the whole list, or the combo tab's part. */
static void list_range(const CtBattle *b, unsigned *lo, unsigned *hi)
{
    *lo = 0;
    *hi = b->choice_count;
    if (b->menu == BATTLE_COMBOS) {
        if (b->combo_tab) {
            *lo = b->combo_split;
        } else {
            *hi = b->combo_split;
        }
    }
}

static void list_scroll(CtBattle *b)
{
    unsigned lo, hi, row;
    list_range(b, &lo, &hi);
    row = (b->choice_cursor - lo) / BATTLE_LIST_COLUMNS;
    if (row < b->choice_top) {
        b->choice_top = (uint8_t)row;
    } else if (row >= b->choice_top + (unsigned)BATTLE_LIST_ROWS) {
        b->choice_top = (uint8_t)(row - BATTLE_LIST_ROWS + 1);
    }
}

/* Left/Right step through the entries in reading order, Up/Down change
   line in the same column; both wrap. */
static unsigned list_step(unsigned c, unsigned n, unsigned pressed)
{
    unsigned rows = (n + BATTLE_LIST_COLUMNS - 1) / BATTLE_LIST_COLUMNS,
             row = c / BATTLE_LIST_COLUMNS;
    if (pressed & GAME_KEY_LEFT) {
        return c ? c - 1 : n - 1;
    }
    if (pressed & GAME_KEY_RIGHT) {
        return c + 1 < n ? c + 1 : 0;
    }
    if (pressed & GAME_KEY_UP) {
        row = row ? row - 1 : rows - 1;
    } else if (pressed & GAME_KEY_DOWN) {
        row = row + 1 < rows ? row + 1 : 0;
    } else {
        return c;
    }
    c = row * BATTLE_LIST_COLUMNS + c % BATTLE_LIST_COLUMNS;
    return c < n ? c : n - 1;
}

static void choices(CtBattle *b, const EventVm *v, unsigned command)
{
    unsigned i, row;
    b->choice_count = b->choice_cursor = b->choice_top = b->combo_split = b->combo_tab = 0;
    if (command == BATTLE_TECH) {
        unsigned id = b->units[b->selected].id, base = ct_battle_tech_ranges[id][0],
                 n = v->system[SAVED_TECH_COUNTS + id];
        for (i = 0; i < n && i < 8; i++) {
            b->choice_items[b->choice_count++] = (uint8_t)(base + i);
        }
    } else if (command == BATTLE_COMBO) {
        b->choice_count = (uint8_t)combos(b, v, b->choice_items, &b->combo_split);
    } else {
        for (i = 0; i < 54; i++) {
            if ((ct_battle_item_battle[i][0] & 0x80) && event_item_count(v, 0xbc + i)) {
                b->choice_items[b->choice_count++] = (uint8_t)(0xbc + i);
            }
        }
    }
    row = remembered(b, v, command);
    if (row < b->choice_count) {
        b->choice_cursor = (uint8_t)row;
    }
    if (command == BATTLE_COMBO) {
        /* Open on the remembered tab unless only the other can be used. */
        unsigned tab = b->choice_cursor >= b->combo_split;
        if (!battle_combo_tab_usable(b, v, tab) && battle_combo_tab_usable(b, v, !tab)) {
            tab = !tab;
            b->choice_cursor = tab ? b->combo_split : 0;
        }
        b->combo_tab = (uint8_t)tab;
    }
    if (command != BATTLE_ITEM) {
        /* Start on a usable entry of the open part (tab) of the list. */
        unsigned lo = 0, hi = b->choice_count, k;
        if (command == BATTLE_COMBO) {
            if (b->combo_tab) {
                lo = b->combo_split;
            } else {
                hi = b->combo_split;
            }
        }
        if (b->choice_cursor < lo || b->choice_cursor >= hi ||
            tech_block(b, v, b->choice_items[b->choice_cursor])) {
            for (k = lo; k < hi; k++) {
                if (!tech_block(b, v, b->choice_items[k])) {
                    b->choice_cursor = (uint8_t)k;
                    break;
                }
            }
        }
    }
    list_scroll(b);
}

/* The target group of the action being aimed (CC/1ACB for techs; items
   carry bit 8 over their CC/1BB5 group). */
static unsigned aim_group(const CtBattle *b)
{
    unsigned id = b->choice_items[b->choice_cursor];
    if (b->cursor == BATTLE_ATTACK) {
        return 7;
    }
    if (b->cursor == BATTLE_ITEM) {
        return 0x100 | (ct_battle_item_targets[id - 0xBC] & 0x7F);
    }
    return ct_battle_bank_cc[0x1acb + id * 2] & 0x7F;
}

static int pc_side(unsigned g)
{
    g &= 0xFF;
    return g == 0 || g == 1 || g == 3 || g == 4;
}

static int aim_valid(const CtBattle *b, unsigned g, unsigned t)
{
    if (!pc_side(g)) {
        return t >= 3 && live(b->units + t);
    }
    g &= 0xFF;
    /* Groups 03/04 reach the fallen (Life), the others the living. */
    return t < 3 && (g == 3 || g == 4 ? fallen(b->units + t) : live(b->units + t));
}

/* C1/1F79's lit set for that group: one unit (07, 00, 03), every enemy
   (08/0A) or member (01/04) with no cursor, the radius around the cursor
   (12/1A: 3 or 5 tiles), around a party member with no cursor (11 the
   chooser, 13/14 Robo's seat, 1B Magus's: 4 or 5 tiles), the cursor's
   row (0F: within 32 lines) or a band through the cursor (0B-0D). */
static void aim_set(const CtBattle *b, const EventVm *v, uint16_t *set, uint8_t *all)
{
    unsigned g = aim_group(b), t = b->target;
    *set = 0;
    *all = 0;
    if (g & 0x100) {
        *all = (g & 0xFF) == 1 || (g & 0xFF) == 4;
        if (t < 3) {
            *set = item_mask(b, b->choice_items[b->choice_cursor], t);
        }
        return;
    }
    *set = tech_set(b, v, g, b->selected, t, all);
}

/* C1/1F79's list at $99C0, which the cursor walks: the seats the group can
   aim at in seat order. A group that aims at one member (00, C1/203A) puts
   the chooser ahead of the others. */
static unsigned aim_seats(const CtBattle *b, unsigned g, uint8_t seats[BATTLE_UNITS])
{
    int chooser_first = (g & 0xFF) == 0 && aim_valid(b, g, b->selected);
    unsigned count = 0, seat;

    if (chooser_first) {
        seats[count++] = b->selected;
    }
    for (seat = 0; seat < BATTLE_UNITS; ++seat) {
        if (aim_valid(b, g, seat) && !(chooser_first && seat == b->selected)) {
            seats[count++] = (uint8_t)seat;
        }
    }
    return count;
}

/* Put the cursor on its place in the list ($9614). Units that fall or join
   move the list under it; past the end it goes back to the first seat. */
static void aim_settle(CtBattle *b)
{
    uint8_t seats[BATTLE_UNITS];
    unsigned count = aim_seats(b, aim_group(b), seats);

    if (b->aim_slot >= count) {
        b->aim_slot = 0;
    }
    b->target = count ? seats[b->aim_slot] : BATTLE_NONE;
}

static unsigned lowest_seat(unsigned set)
{
    for (unsigned seat = 0; seat < BATTLE_UNITS; ++seat) {
        if (set & (1u << seat)) {
            return seat;
        }
    }
    return BATTLE_NONE;
}

/* Which way the pad moves along the list. The radius and row groups' own
   handlers (C1/225F, C1/22F5) take Up and Right forward, the band groups'
   (C1/2169, C1/21AF, C1/2203) every direction, the common one (C1/1561)
   Down and Right. */
static int aim_direction(unsigned g, unsigned pressed)
{
    if (g == 0x0B || g == 0x0C || g == 0x0D) {
        return 1;
    }
    if (g == 0x0F || g == 0x12 || g == 0x1A) {
        return (pressed & (GAME_KEY_UP | GAME_KEY_RIGHT)) ? 1 : -1;
    }
    return (pressed & (GAME_KEY_DOWN | GAME_KEY_RIGHT)) ? 1 : -1;
}

static void aim_step(CtBattle *b, unsigned pressed)
{
    uint8_t seats[BATTLE_UNITS];
    unsigned g = aim_group(b);
    int count = (int)aim_seats(b, g, seats);

    if (count) {
        b->aim_slot = (uint8_t)((b->aim_slot + aim_direction(g, pressed) + count) % count);
        b->target = seats[b->aim_slot];
    }
}

/* Finds the cursor's seat and the lit seats again. Returns whether the choice reaches anyone. */
static int aim_update(CtBattle *b, const EventVm *v, uint16_t *set, uint8_t *all)
{
    aim_settle(b);
    aim_set(b, v, set, all);
    if (*all) {
        b->target = (uint8_t)lowest_seat(*set);
    }
    return b->target != BATTLE_NONE;
}

/* C1/1369 and C1/1498: targeting opens on the first seat of the list. With nobody to reach
   ($9613 bit 7) the list stays open instead. */
void battle_aim_open(CtBattle *b, const EventVm *v)
{
    unsigned list = b->menu;
    uint16_t set;
    uint8_t all;

    b->menu = BATTLE_TARGET;
    b->aim_slot = 0;
    if (!aim_update(b, v, &set, &all)) {
        b->menu = (uint8_t)list;
    }
}

/* C1/1577: back to the list or the command the aim came from. */
static void aim_close(CtBattle *b)
{
    b->menu = b->cursor == BATTLE_ITEM    ? BATTLE_ITEMS
              : b->cursor == BATTLE_TECH  ? BATTLE_TECHS
              : b->cursor == BATTLE_COMBO ? BATTLE_COMBOS
                                          : BATTLE_COMMAND;
}

/* Rebuilt every update while aiming, as C1/1561 reruns C1/1F79: units
   move into and out of a radius, and fall. An aim that reaches nobody any
   more closes (C1/1564). */
static void refresh_aim(CtBattle *b, const EventVm *v)
{
    uint16_t set = 0;
    uint8_t all = 0, partners = 0;
    unsigned k;
    if (b->selected < 3 && b->menu == BATTLE_TARGET) {
        unsigned aimed = b->target;
        if (!aim_update(b, v, &set, &all)) {
            aim_close(b);
        }
        if (b->target != aimed) {
            ++b->revision;
        }
    }
    if (b->selected < 3 &&
        (b->menu == BATTLE_COMBOS || (b->menu == BATTLE_TARGET && b->cursor == BATTLE_COMBO)) &&
        b->choice_count) {
        /* C1/180F: the partners of the combo under the cursor get hands. */
        CtBattleTechMembers m;
        battle_tech_members(b, v, b->choice_items[b->choice_cursor], &m);
        for (k = 0; k < m.count; k++) {
            if (m.seat[k] < 3 && m.seat[k] != b->selected) {
                partners |= (uint8_t)(1u << m.seat[k]);
            }
        }
    }
    if (set != b->target_set || all != b->target_all || partners != b->combo_partners) {
        b->target_set = set;
        b->target_all = all;
        b->combo_partners = partners;
        ++b->revision;
    }
}

/* Everything the open menu greys, packed: Tech and Combo (bits 0-1), the
   Double/Triple tabs (2-3), the open list's techs or combos (4-11) and each
   member's readiness (12-14). Partners ready, fall, revive or regain MP
   while the menu is open; a changed mask redraws it at once. */
/* usable_mask scans every tech and combo, about 120,000 cycles, every frame a menu is
   open. Its answer depends only on what this signature holds, so an unchanged
   signature returns the last answer: the menu, the party's seats (presence, id,
   standing, ailments, MP, gauge), the learned techs and combos, the accessories that
   discount MP and Frog's weapon. */
enum { USABLE_SIGNATURE = 6 + 8 + 3 * 9 + (0x285C - 0x2830) + 8 };

static uint8_t usable_signature[USABLE_SIGNATURE];
static unsigned usable_cached, usable_valid;
static unsigned usable_scan(const CtBattle *b, const EventVm *v);

static void usable_forget(void)
{
    usable_valid = 0;
}

static unsigned usable_mask(const CtBattle *b, const EventVm *v)
{
    uint8_t sig[USABLE_SIGNATURE];
    unsigned n = 0, i, c;
    if (b->selected >= 3 || (!b->menu_open && b->menu == BATTLE_COMMAND)) {
        return 0;
    }
    sig[n++] = b->selected;
    sig[n++] = b->menu;
    sig[n++] = b->menu_open;
    sig[n++] = b->cursor;
    sig[n++] = b->choice_count;
    sig[n++] = b->combo_tab;
    for (i = 0; i < 8; i++) {
        sig[n++] = i < b->choice_count ? b->choice_items[i] : 0;
    }
    for (i = 0; i < 3; i++) {
        const CtBattleUnit *u = b->units + i;
        sig[n++] = u->present;
        sig[n++] = u->id;
        sig[n++] = (uint8_t)live(u);
        sig[n++] = u->stats.ailments;
        sig[n++] = (uint8_t)u->stats.mp;
        sig[n++] = (uint8_t)(u->stats.mp >> 8);
        sig[n++] = u->atb.phase;
        sig[n++] = u->queued;
        sig[n++] = u->hidden;
    }
    for (i = 0x2830; i < 0x285C; i++) {
        sig[n++] = v->system[i];
    }
    for (c = 0; c < 7; c++) {
        sig[n++] = v->system[SAVED_SHEETS + c * 80 + 0x2A];
    }
    sig[n++] = v->system[SAVED_SHEETS + 4 * 80 + 0x29];
    if (usable_valid) {
        for (i = 0; i < sizeof(sig) && sig[i] == usable_signature[i]; i++) {}
        if (i == sizeof(sig)) {
            return usable_cached;
        }
    }
    memcpy(usable_signature, sig, sizeof(sig));
    usable_valid = 1;
    return usable_cached = usable_scan(b, v);
}

static unsigned usable_scan(const CtBattle *b, const EventVm *v)
{
    unsigned m = 0, i;
    m = (unsigned)battle_command_usable(b, v, BATTLE_TECH);
    if (battle_combo_shown(b, v)) {
        uint8_t ids[8], split;
        unsigned count = combos(b, v, ids, &split);
        unsigned usable_tabs = 0;
        /* The command and both tabs read the same list and eligibility state. */
        for (unsigned choice = 0; choice < count; ++choice) {
            unsigned tab = choice >= split;
            if (!(usable_tabs & (1u << tab)) && !tech_block(b, v, ids[choice])) {
                usable_tabs |= 1u << tab;
            }
        }

        enum { COMBO_COMMAND_BIT = 1 << 1, COMBO_TAB_SHIFT = 2 };

        if (usable_tabs) {
            m |= COMBO_COMMAND_BIT;
        }
        m |= (usable_tabs & (battle_party_size(b) >= 3 ? 3u : 1u)) << COMBO_TAB_SHIFT;
    }
    if (b->menu == BATTLE_TECHS || b->menu == BATTLE_COMBOS ||
        (b->menu == BATTLE_TARGET && b->cursor != BATTLE_ATTACK && b->cursor != BATTLE_ITEM)) {
        for (i = 0; i < b->choice_count && i < 8; i++) {
            m |= (unsigned)!tech_block(b, v, b->choice_items[i]) << (4 + i);
        }
    }
    for (i = 0; i < 3; i++) {
        m |= (unsigned)ready(b, i) << (12 + i);
    }
    return m;
}

/* Commit the selected member's choice: command cursor (Attack/Tech/Item/
   Combo), its tech or item id and the target. From the menu, a blocked tech
   or item sets the message and returns 0; a queued record (the attract
   demo's) skips the menu's learned and MP checks, as C1/B725's queue does. */
static int queue_choice_from(CtBattle *b, EventVm *v, unsigned cursor, unsigned arg,
                             unsigned target, int menu)
{
    CtBattleUnit *u = b->units + b->selected;
    u->queued_members = (uint8_t)(1u << b->selected);
    if (cursor == BATTLE_TECH || cursor == BATTLE_COMBO) {
        CtBattleEffect e;
        CtBattleTechMembers m;
        unsigned k, block = menu ? tech_block(b, v, arg) : 0;
        if (block) {
            b->message = (uint8_t)block;
            ++b->revision;
            return 0;
        }
        battle_tech_members(b, v, arg, &m);
        for (k = 0; k < m.count; k++) {
            if (battle_stats_tech_effect((uint8_t)arg, k, &e) && !battle_effect_supported(&e)) {
                b->message = 3;
                ++b->revision;
                return 0;
            }
        }
        for (k = 0; k < m.count; k++) {
            if (m.seat[k] < 3) {
                unsigned seat = m.seat[k];
                u->queued_members |= (uint8_t)(1u << seat);
                if (seat != b->selected) {
                    b->units[seat].queued = 2;
                    battle_math_atb_commit(&b->units[seat].atb);
                }
            }
        }
    }
    if (cursor == BATTLE_ITEM && (u->stats.ailments & 8)) {
        b->message = 3;
        ++b->revision;
        return 0;
    }
    if (cursor == BATTLE_ITEM && !(ct_battle_item_amounts[arg - 0xbc][0] & 0xC4)) {
        b->message = 3;
        ++b->revision;
        return 0;
    }
    u->queued = 1;
    u->command = (uint8_t)(cursor == BATTLE_ITEM                               ? 3
                           : (cursor == BATTLE_TECH || cursor == BATTLE_COMBO) ? 2
                                                                               : 1);
    u->target = (uint8_t)target;
    if (menu && u->id < 7) {
        cursor_memory[u->id][0] = (uint8_t)cursor;
        if (cursor) {
            cursor_memory[u->id][cursor] = b->choice_cursor;
        }
    }
    /* Queue carries one byte of command identity per PC; no heap. */
    u->ai.args[4] = (uint8_t)arg;
    battle_math_atb_commit(&u->atb);
    b->selected = BATTLE_NONE;
    b->menu = BATTLE_COMMAND;
    return 1;
}

static int queue_choice(CtBattle *b, EventVm *v, unsigned cursor, unsigned arg, unsigned target)
{
    return queue_choice_from(b, v, cursor, arg, target, 1);
}
#ifdef CTA_DEVELOPER_MENU
/* Host tests (tools/checks/tech_sweep_diff.py) choose a member's command here in
   place of the menu: [0] 1 = pending, [1] seat, [2] menu cursor
   (BATTLE_ATTACK/TECH/ITEM/COMBO), [3] tech or item id, [4] target. The
   choice is committed by the menu's own queue_choice once that member is
   ready; [0] then reads 2, or 3 when the choice was refused. */
volatile uint8_t g_battle_choice[8];

static void developer_lab_turn(CtBattle *b, EventVm *v, unsigned pressed)
{
    unsigned seat;
    if (pressed & GAME_KEY_SELECT) {
        g_battle_lab.pending = 1;
    }
    if (g_battle_lab.pending) {
        unsigned victim = g_battle_lab.target;
        g_battle_lab.pending = 0;
        battle_lab_restore(b);
        if (victim >= BATTLE_UNITS || !b->units[victim].present) {
            victim = g_battle_lab.mode == BATTLE_LAB_PLAYER ? 3 : 0;
        }
        if (g_battle_lab.mode != BATTLE_LAB_PLAYER) {
            /* Synthetic partner seats keep multi-actor enemy scripts visible. */
            b->enemy_co_actor[0] = b->units[4].present ? 4 : BATTLE_NONE;
            b->enemy_co_actor[1] = b->units[5].present ? 5 : BATTLE_NONE;
            b->action_counter = 0;
            start_action(b, v, 3, victim, g_battle_lab.mode == BATTLE_LAB_ENEMY_TECH ? 2 : 1,
                         g_battle_lab.action);
            return;
        }
        unsigned group = ct_battle_bank_cc[0x1ACB + g_battle_lab.action * 2] & 0x7F;
        if (group == 3 && victim < 3 && victim != 0) {
            b->units[victim].stats.hp = 0;
            b->units[victim].stats.status = 0x80;
            pose(b, v, victim, 8);
        }
        b->selected = 0;
        queue_choice(b, v, g_battle_lab.action < 0x39 ? BATTLE_TECH : BATTLE_COMBO,
                     g_battle_lab.action, victim);
    }
    for (seat = 0; seat < 3; ++seat) {
        CtBattleUnit *unit = b->units + seat;
        if (unit->queued == 1) {
            b->action_counter = 0;
            start_action(b, v, seat, unit->target, unit->command, unit->ai.args[4]);
            return;
        }
    }
    if (b->selected == BATTLE_NONE) {
        b->selected = 0;
        ++b->revision;
    }
}

static void developer_choice(CtBattle *b, EventVm *v)
{
    unsigned seat = g_battle_choice[1];
    if (g_battle_choice[0] != 1 || seat >= 3 || !live(b->units + seat) || b->units[seat].queued ||
        b->units[seat].atb.phase != CT_ATB_READY) {
        return;
    }
    b->selected = (uint8_t)seat;
    g_battle_choice[0] =
        (uint8_t)(queue_choice(b, v, g_battle_choice[2], g_battle_choice[3], g_battle_choice[4])
                      ? 2
                      : 3);
    if (g_battle_choice[0] == 3) {
        b->selected = BATTLE_NONE;
        b->menu = BATTLE_COMMAND;
    }
    ++b->revision;
}
#endif
/* The directions that repeat while held: up and down in the lists. */
static uint16_t list_repeating_keys(const CtBattle *b)
{
    int listing = b->menu == BATTLE_ITEMS || b->menu == BATTLE_TECHS || b->menu == BATTLE_COMBOS;

    return b->selected != BATTLE_NONE && listing ? GAME_KEY_UP | GAME_KEY_DOWN : 0;
}

/* C1/1B55: the cursor's sound, which every accepted button of the menu plays. */
static void menu_sound(CtBattle *b)
{
    battle_script_sound(&b->script, 0x19, 0x00, 0x80);
}

static void input(CtBattle *b, EventVm *v, unsigned keys, unsigned pressed)
{
    unsigned i, before0, before1, before2;
    int step;
    if (b->selected == BATTLE_NONE) {
        return;
    }
    if (b->units[b->selected].stats.ailments & 0x86) {
        b->selected = BATTLE_NONE;
        b->menu = BATTLE_COMMAND;
        b->menu_open = 0;
        ++b->revision;
        return;
    }
    if (!pressed) {
        return;
    }
    before0 = b->selected | ((unsigned)b->menu << 8) | ((unsigned)b->cursor << 16) |
              ((unsigned)b->target << 24);
    before1 = b->menu_open | ((unsigned)b->choice_cursor << 8) | ((unsigned)b->choice_top << 16) |
              ((unsigned)b->combo_tab << 24);
    before2 = b->message;
    /* A ready member is highlighted with its menu closed; A opens it. L/R
       move the highlight to the previous/next member whose gauge is full,
       or hand an open menu to that member (cursor on Attack). Inside Tech,
       Item or targeting the member keeps the turn; in Combo they turn the
       Double/Triple tab. Both held together is the escape command, so
       neither acts then. */
    step = (pressed & GAME_KEY_L) && !(keys & GAME_KEY_R)   ? 2
           : (pressed & GAME_KEY_R) && !(keys & GAME_KEY_L) ? 1
                                                            : 0;
    if (step && b->menu == BATTLE_COMMAND) {
        for (i = 1; i < 3; i++) {
            unsigned s = (b->selected + i * (unsigned)step) % 3;
            if (live(b->units + s) && b->units[s].atb.phase == CT_ATB_READY &&
                !b->units[s].queued) {
                b->selected = (uint8_t)s;
                b->cursor = (uint8_t)command_memory(b, v);
                menu_sound(b);
                break;
            }
        }
        ++b->revision;
        return;
    }
    if (b->menu == BATTLE_COMMAND && !b->menu_open) {
        if (pressed & GAME_KEY_A) {
            b->menu_open = 1;
            b->cursor = (uint8_t)command_memory(b, v);
        }
    } else if (b->menu == BATTLE_COMMAND) {
        /* Attack and Tech share the top line, Item and Combo the bottom
           one. Without a combo the cursor skips Combo: Item alone sits
           below, and Up returns to the column Down came from. */
        unsigned c = b->cursor,
                 combo = (pressed & (GAME_KEY_LEFT | GAME_KEY_RIGHT | GAME_KEY_UP | GAME_KEY_DOWN))
                             ? battle_combo_count(b, v) != 0
                             : 0;
        if (pressed & GAME_KEY_B) {
            b->menu_open = 0;
        } else if (pressed & (GAME_KEY_LEFT | GAME_KEY_RIGHT)) {
            c = c < 2 || combo ? c ^ 1 : (pressed & GAME_KEY_LEFT) ? BATTLE_ATTACK : BATTLE_TECH;
        } else if ((pressed & GAME_KEY_DOWN) && c < 2) {
            b->command_column = (uint8_t)c;
            c = c == BATTLE_TECH && combo ? BATTLE_COMBO : BATTLE_ITEM;
        } else if ((pressed & GAME_KEY_UP) && c >= 2) {
            c = combo ? c - 2 : b->command_column;
        } else if ((pressed & GAME_KEY_A) && command_enabled(b, v, c)) {
            /* A greyed Tech or Combo cannot be chosen. */
            if (c == BATTLE_ATTACK) {
                battle_aim_open(b, v);
            } else {
                b->menu = c == BATTLE_TECH   ? BATTLE_TECHS
                          : c == BATTLE_ITEM ? BATTLE_ITEMS
                                             : BATTLE_COMBOS;
                choices(b, v, c);
            }
        }
        /* The cursor never rests on a greyed Tech or Combo: sideways it
           stays, up or down it takes that line's left entry instead. */
        if (c != b->cursor && !command_enabled(b, v, c)) {
            c = (pressed & (GAME_KEY_UP | GAME_KEY_DOWN)) ? c & ~1u : b->cursor;
        }
        /* That left entry is Item when the bag is empty: stay put then. */
        if (!command_enabled(b, v, c)) {
            c = b->cursor;
        }
        b->cursor = (uint8_t)c;
    } else if (b->menu == BATTLE_ITEMS || b->menu == BATTLE_TECHS || b->menu == BATTLE_COMBOS) {
        unsigned lo, hi;
        list_range(b, &lo, &hi);
        if (pressed & GAME_KEY_B) {
            b->menu = BATTLE_COMMAND;
        } else if (step && b->menu == BATTLE_COMBOS) {
            /* L and R both turn to the other tab, unless it is hidden (no
               third member) or greyed (nothing in it can be chosen). */
            if (battle_combo_tab_usable(b, v, !b->combo_tab)) {
                b->combo_tab ^= 1;
                b->choice_cursor = b->combo_tab ? b->combo_split : 0;
                b->choice_top = 0;
            }
        } else if (hi > lo) {
            /* Steps pass over greyed entries; with none usable it stays. */
            unsigned at = b->choice_cursor - lo, k;
            for (k = 0; k < hi - lo; k++) {
                at = list_step(at, hi - lo, pressed);
                if (at == b->choice_cursor - lo || entry_enabled(b, v, lo + at)) {
                    break;
                }
            }
            if (entry_enabled(b, v, lo + at)) {
                b->choice_cursor = (uint8_t)(lo + at);
            }
            list_scroll(b);
            if (pressed & GAME_KEY_A) {
                /* C1/1369: a grey tech does not open targeting; say why. */
                unsigned block = b->menu == BATTLE_ITEMS
                                     ? 0
                                     : tech_block(b, v, b->choice_items[b->choice_cursor]);
                if (block) {
                    b->message = (uint8_t)block;
                } else {
                    battle_aim_open(b, v);
                    if (b->menu != BATTLE_TARGET) {
                        menu_sound(b);
                    }
                }
            }
        }
    } else {
        if (pressed & GAME_KEY_B) {
            aim_close(b);
        }
        if (!b->target_all &&
            (pressed & (GAME_KEY_DOWN | GAME_KEY_RIGHT | GAME_KEY_UP | GAME_KEY_LEFT))) {
            aim_step(b, pressed);
        }
        if ((pressed & GAME_KEY_A) && b->target != BATTLE_NONE &&
            !queue_choice(b, v, b->cursor, b->cursor ? b->choice_items[b->choice_cursor] : 0,
                          b->target)) {
            return;
        }
    }
    if (before0 != (b->selected | ((unsigned)b->menu << 8) | ((unsigned)b->cursor << 16) |
                    ((unsigned)b->target << 24)) ||
        before1 != (b->menu_open | ((unsigned)b->choice_cursor << 8) |
                    ((unsigned)b->choice_top << 16) | ((unsigned)b->combo_tab << 24))) {
        menu_sound(b);
        ++b->revision;
    } else if (before2 != b->message) {
        ++b->revision;
    }
}
