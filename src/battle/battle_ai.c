#include "battle_ai.h"
#include "battle_data.h"

/* Native cursor interpreter, reviewed against BelthasarProject 9dcdf626
   src/battle/battle.c aiWalk/aiCommit/aiTurnOp (MIT: third_party/belthasar/LICENSE),
   and the original CC scripts / FD:BA4A action lengths. Deliberately bounded:
   another condition/action reports a boundary instead of guessing behaviour. */
enum {
    AI_SCAN_LIMIT = 128,
    AI_FIRST_SCRIPT = 0x8D08,
    AI_RANGE_SQUARED = 48 * 48,
    AI_BANK_BYTES = 65536,
    AI_CONDITION_BYTES = 4,
    AI_PAIR_ACTION_OFFSET = 2 * AI_CONDITION_BYTES + 1,
    AI_CONDITION_PRESENCE = 4,
    AI_OTHER_ENEMIES = 0x15,
    AI_ACTION_TECH = 2,
    AI_ACTION_RANDOM = 4,
    AI_ACTION_TARGET_OPERAND = 2,
    AI_CONDITIONS_CURSOR_MOVED = 2,
};

static int fail(CtBattleAi *s)
{
    s->unsupported = 1;
    s->counter_pending = 0;
    return -1;
}

uint8_t ct_battle_status_cursor(const uint8_t order[11], const uint8_t after[8], uint16_t pending,
                                uint8_t *cursor)
{
    unsigned p = *cursor;
    if (!pending) {
        *cursor = 0;
        return 255;
    }
    /* C1/82B3 reads before testing the eleven-entry bound. */
    while (p < 19) {
        unsigned seat = p < 11 ? order[p] : after[p - 11];
        ++p;
        if (seat < 11 && (pending & (1u << seat))) {
            *cursor = (uint8_t)p;
            return (uint8_t)seat;
        }
        if (p >= 11) {
            *cursor = 0;
            return 255;
        }
    }
    *cursor = 0;
    return 255;
}

/* C1/9D1B and9D72 address derived battle-block bytes. Keep that source
   vocabulary at this boundary and mutate the actual native stat operands. */
static uint8_t *stat_byte(CtBattleStats *s, unsigned offset)
{
    return battle_stat_byte(s, offset);
}

int ct_battle_ai_stat_read(const CtBattleStats *s, unsigned offset)
{
    return battle_stat_read(s, offset);
}

int ct_battle_ai_stat_action(CtBattleStats *s, unsigned op, unsigned offset, unsigned value,
                             unsigned merge)
{
    uint8_t *p = stat_byte(s, offset);
    unsigned n;
    if (!p) {
        return 0;
    }
    if (op == 0x0B || op == 0x11 || op == 0x12 || op == 0x16) {
        *p = (uint8_t)(merge ? *p | value : value);
        return 1;
    }
    if (op != 0x0C && op != 0x14 && op != 0x15) {
        return 0;
    }
    if (value & 128) {
        /* Source SBC tests N, not borrow: positive wrapped differences
           survive, and any result with its sign bit set becomes zero. */
        n = (*p - (value & 127)) & 255;
        if ((op == 0x0C || *p < (value & 127)) && (n & 128)) {
            n = 0;
        }
    } else {
        n = *p + value;
        if (n > 255) {
            n = 255;
        }
    }
    *p = (uint8_t)n;
    return 1;
}

int ct_battle_ai_stat_pairs(CtBattleStats *s, unsigned op, const uint8_t *pairs, unsigned count)
{
    unsigned i;
    /* Validate the complete typed destination set before applying any pair.
       Repeated destinations execute in their original left-to-right order. */
    for (i = 0; i < count; i++) {
        if (!stat_byte(s, pairs[i * 2])) {
            return 0;
        }
    }
    for (i = 0; i < count; i++) {
        if (!ct_battle_ai_stat_action(s, op, pairs[i * 2], pairs[i * 2 + 1], 0)) {
            return 0;
        }
    }
    return 1;
}

static unsigned action_length(unsigned op)
{
    unsigned expected;
    switch (op) {
    case 0x00:
    case 0x01:
        expected = 4;
        break;
    case 0x02:
        expected = 6;
        break;
    case 0x07:
        expected = 4;
        break;
    case 0x09:
        expected = 2;
        break;
    case 0x0A:
        expected = 3;
        break;
    case 0x0B:
        expected = 5;
        break;
    case 0x0C:
        expected = 4;
        break;
    case 0x04:
        return 1; /* C1/98C5's four-way branch marker, not a turn. */
    case 0x0D:
        expected = 3;
        break;
    case 0x0F:
        expected = 2;
        break;
    case 0x10:
        expected = 4;
        break;
    case 0x11:
    case 0x14:
        expected = 10;
        break;
    case 0x12:
    case 0x15:
        expected = 16;
        break;
    case 0x16:
        expected = 12;
        break;
    default:
        return 0;
    }
    return ct_battle_ai_action_lengths[op] == expected ? expected : 0;
}

/* C1:98C5 selects one entry before its action planner runs. */
static int select_action(CtBattleAi *state, unsigned *cursor)
{
    unsigned pick;
    unsigned length;
    unsigned position = *cursor;

    if (state->bank[position] != AI_ACTION_RANDOM) {
        return 1;
    }
    if (!state->rng) {
        return fail(state);
    }
    pick = battle_math_random(state->rng, 100, 0) / 25u;
    ++position;
    while (pick--) {
        length = action_length(state->bank[position]);
        if (!length || position + length >= AI_BANK_BYTES) {
            return fail(state);
        }
        position += length;
    }
    *cursor = position;
    return 1;
}

/* C1:874E/8769 plans each passing condition before combining its result.
   A discarded plan still resolves its target and advances the random stream. */
static int preview_condition_action(CtBattleAi *state, unsigned cursor, const CtBattleAiHost *host)
{
    unsigned op;

    if (!host) {
        return 1;
    }
    if (select_action(state, &cursor) < 0) {
        return -1;
    }
    op = state->bank[cursor];
    if (op <= AI_ACTION_TECH) {
        host->target(host->context, state->bank[cursor + AI_ACTION_TARGET_OPERAND]);
    }
    return 1;
}

/* Structural scans step over whole entries: FE/FF can occur in operands. */
static int skip_actions(CtBattleAi *s, unsigned *cursor, unsigned *budget)
{
    unsigned p = *cursor;
    while (*budget) {
        unsigned length, op;
        --*budget;
        if (p >= 65536u) {
            return fail(s);
        }
        op = s->bank[p];
        if (op == 0xFE) {
            *cursor = p + 1;
            return 1;
        }
        length = action_length(op);
        if (!length || p + length > 65536u) {
            s->op = (uint8_t)op;
            return fail(s);
        }
        p += length;
    }
    return fail(s);
}

/* The introductory scripts use one condition. The original section format
   permits two four-byte conditions; for this subset both must hold. */
static const CtBattleStats *condition_stats(CtBattleAi *s, const CtBattleAiHost *host,
                                            unsigned selector, int *missing)
{
    int seat;
    *missing = 0;
    if (selector == 3) {
        return s->self_stats;
    }
    if (!host) {
        return 0;
    }
    seat = host->target(host->context, selector);
    if (seat == 255) {
        *missing = 1;
    }
    return seat >= 0 && seat < 11 ? host->stats(host->context, (unsigned)seat) : 0;
}

/* C1:8EAB keeps the listed units at half HP or less that are not down, and
   passes when any remain. Selector 15 lists the other living enemies. */
static int other_enemy_weakened(const CtBattleAi *s, const CtBattleAiHost *host)
{
    enum { FIRST_ENEMY = 3, SEATS = 11, KNOCKED_OUT = 0x80 };

    unsigned own_seat = s->self_slot + (unsigned)FIRST_ENEMY;

    for (unsigned seat = FIRST_ENEMY; seat < SEATS; ++seat) {
        const CtBattleStats *stats;

        if (seat == own_seat || !(host->living & (1u << seat))) {
            continue;
        }
        stats = host->stats(host->context, seat);
        if (stats && stats->hp <= stats->max_hp / 2 && !(stats->ailments & KNOCKED_OUT)) {
            return 1;
        }
    }
    return 0;
}

static int conditions(CtBattleAi *s, unsigned *cursor, unsigned *budget, int evaluate,
                      int is_counter, int *passes, const CtBattleAiHost *host)
{
    unsigned p = *cursor, n = 0;
    unsigned paired =
        p < AI_BANK_BYTES - AI_CONDITION_BYTES && s->bank[p + AI_CONDITION_BYTES] != 0xFE;
    unsigned first_action = p + AI_PAIR_ACTION_OFFSET;
    /* Presence condition 04 commits directly through C1:8C3E. It does not
       use the comparison helpers' combined-condition publication gate. */
    unsigned paired_commits = paired && s->bank[p + AI_CONDITION_BYTES] == AI_CONDITION_PRESENCE;
    int section_passes = 1;
    int last_passes = 0;
    *passes = 1;
    while (*budget) {
        unsigned op;
        --*budget;
        if (p >= 65536u) {
            return fail(s);
        }
        op = s->bank[p];
        if (op == 0xFE) {
            if (!n || p == 65535u) {
                return fail(s);
            }
            *passes = section_passes;
            *cursor = p + 1;
            return paired_commits && !section_passes && last_passes ? AI_CONDITIONS_CURSOR_MOVED
                                                                    : 1;
        }
        if (n == 2 || p + 4 > 65536u) {
            return fail(s);
        }
        if (evaluate) {
            *passes = 1;
            if (op == 0x20) {
                if (!s->dying) {
                    *passes = 0;
                }
            } else if (op == 0x00) {               /* C1:8EA7: unconditional commit */
            } else if (op == 0x16 || op == 0x19) { /* Source always-commit aliases. */
            } else if (op == 1 && s->bank[p + 1] == AI_OTHER_ENEMIES && host) {
                *passes = other_enemy_weakened(s, host);
            } else if (op == 1 || op == 8) {
                int missing;
                const CtBattleStats *stats = condition_stats(s, host, s->bank[p + 1], &missing);
                unsigned limit;
                if (missing) {
                    section_passes = 0;
                    last_passes = 0;
                    *passes = 0;
                    p += 4;
                    ++n;
                    continue;
                }
                if (!stats) {
                    s->op = (uint8_t)op;
                    return fail(s);
                }
                limit = op == 1 ? stats->max_hp / 2 : ct_battle_u16(s->bank + p + 2);
                if (stats->hp > limit || (op == 1 && (stats->ailments & 128))) {
                    *passes = 0;
                }
            } else if (op == 9 || op == 0x0A || op == 0x0B) {
                int missing;
                const CtBattleStats *stats = condition_stats(s, host, s->bank[p + 1], &missing);
                int value = ct_battle_ai_stat_read(stats, s->bank[p + 2]);
                if (missing) {
                    section_passes = 0;
                    last_passes = 0;
                    *passes = 0;
                    p += 4;
                    ++n;
                    continue;
                }
                if (value < 0) {
                    s->op = (uint8_t)op;
                    return fail(s);
                }
                if (op == 0x0A ? !(value & s->bank[p + 3])
                    : op == 9  ? value < s->bank[p + 3]
                               : value > s->bank[p + 3]) {
                    *passes = 0;
                }
            } else if (op == 0x18 || (op >= 0x23 && op <= 0x28)) {
                int missing;
                const CtBattleStats *stats = condition_stats(s, host, s->bank[p + 2], &missing);
                int value = ct_battle_ai_stat_read(stats, s->bank[p + 3]);
                if (missing) {
                    section_passes = 0;
                    last_passes = 0;
                    *passes = 0;
                    p += 4;
                    ++n;
                    continue;
                }
                if (value < 0) {
                    s->op = (uint8_t)op;
                    return fail(s);
                }
                if (value != s->bank[p + 1]) {
                    *passes = 0;
                }
            } else if (op == 3 && (s->bank[p + 1] == 0x17 || s->bank[p + 1] == 0x18)) {
                unsigned id = s->bank[p + 1] == 0x17 ? s->nearest_enemy_id : s->farthest_enemy_id;
                if (id == 255 || id != s->bank[p + 2]) {
                    *passes = 0;
                }
            } else if (op == 0x04) {
                /* The byte the SNES leaves zero is an added enemy's ID high byte. */
                unsigned k, found = 0, id = (unsigned)s->bank[p + 1] << 8 | s->bank[p + 2];
                for (k = 0; k < 8; k++) {
                    if (s->enemy_ids[k] == id) {
                        found = 1;
                        break;
                    }
                }
                if (found ? s->bank[p + 3] != 0 : s->bank[p + 3] == 0) {
                    *passes = 0;
                }
            } else if (op == 0x07) {
                unsigned limit = s->bank[p + 1];
                if (s->bank[p + 2] == 1 ? s->turn_count > limit : s->turn_count < limit) {
                    *passes = 0;
                }
            } else if (op == 0x10) {
                unsigned b2 = s->bank[p + 2], b3 = s->bank[p + 3];
                int inside = b3 ? (b2 ? s->screen_x >= 0xB0 : s->screen_x < 0x50)
                                : (b2 ? s->screen_y < 0x80 : s->screen_y >= 0x80);
                if (!inside) {
                    *passes = 0;
                }
            } else if ((op == 0x11 || op == 0x12) && s->bank[p + 1] < 2) {
                unsigned cls = s->bank[p + 1] ? 0x50 : 0x40;
                unsigned match = s->reaction_class == cls;
                if (op == 0x12) {
                    match = match && s->reaction_action == s->bank[p + 2];
                }
                /* The inverted source arm is AND of the mismatches, not
                   the inverse of the matching arm (C1/94A4). */
                if (s->bank[p + 3]) {
                    match = s->reaction_class != cls &&
                            (op != 0x12 || s->reaction_action != s->bank[p + 2]);
                }
                if (!match) {
                    *passes = 0;
                }
            } else if (op == 0x17) {
                if (!s->rng) {
                    return fail(s);
                }
                if (battle_math_random(s->rng, 100, 0) >= s->bank[p + 1]) {
                    *passes = 0;
                }
            } else if (op == 0x13) {
                unsigned difference = (s->reaction_class & 0x10) ^ ((s->bank[p + 1] & 1) << 4);
                if (s->bank[p + 3] ? !difference : !!difference) {
                    *passes = 0;
                }
            } else if (op == 0x15) {
                unsigned mask = s->bank[p + 1], all = (s->reaction_element & mask) == mask;
                if (s->bank[p + 3] ? all : !all) {
                    *passes = 0;
                }
            } else if (op == 0x1B) {
                if (s->pc_count >= (uint8_t)(s->bank[p + 1] + 1u)) {
                    *passes = 0;
                }
            } else if (op == 0x02 && s->bank[p + 2] < 10) {
                unsigned mask = s->bank[p + 3], offset = 0x1D + s->bank[p + 2], found = 0, k;
                if (host) {
                    unsigned first = s->bank[p + 1] ? 3 : 0, end = first ? 11 : 3;
                    for (k = first; k < end; k++) {
                        if (host->living & (1u << k)) {
                            int st = battle_stat_read(host->stats(host->context, k), offset);
                            if (st < 0) {
                                s->op = (uint8_t)op;
                                return fail(s);
                            }
                            if (((unsigned)st & mask) == mask) {
                                found = 1;
                            }
                        }
                    }
                } else {
                    unsigned st = s->bank[p + 1] ? s->enemy_ailments : s->pc_ailments;
                    /* The compact context is exact only for a single ailment bit. */
                    if (offset != 0x1E || (mask && (mask & (mask - 1)))) {
                        s->op = (uint8_t)op;
                        return fail(s);
                    }
                    found = (st & mask) == mask;
                }
                if (!found) {
                    *passes = 0;
                }
            } else if (op == 0x1A) {
                unsigned k, found = 0;
                for (k = 0; k < 8; k++) {
                    if (s->enemy_ids[k] != 255 && s->enemy_ids[k] != s->bank[p + 1] &&
                        (!s->bank[p + 2] || k != s->self_slot)) {
                        found = 1;
                        break;
                    }
                }
                if (found ? s->bank[p + 3] == 0 : s->bank[p + 2] != 0) {
                    *passes = 0;
                }
            } else if (op == 0x05) {
                if (s->enemy_count > s->bank[p + 1]) {
                    *passes = 0;
                }
            } else if ((op == 0x1F || op == 0x0C) && is_counter &&
                       (s->bank[p + 1] == 0x06 || s->bank[p + 1] == 4 || s->bank[p + 1] == 0x17)) {
                uint32_t d = s->bank[p + 1] == 4      ? s->reaction_distance_sq
                             : s->bank[p + 1] == 0x17 ? s->enemy_distance_sq
                                                      : s->distance_sq;
                int in_range = d <= (op == 0x0C ? 32u * 32u : AI_RANGE_SQUARED);
                /* No living target fails even an inverted range test. */
                if (d == UINT32_MAX) {
                    *passes = 0;
                } else if (s->bank[p + 2] ? in_range : !in_range) {
                    *passes = 0;
                }
            } else {
                s->op = (uint8_t)op;
                return fail(s);
            }
            if (paired_commits && *passes && (!n || !section_passes)) {
                if (preview_condition_action(s, first_action, host) < 0) {
                    return -1;
                }
            }
            last_passes = *passes;
            section_passes &= *passes;
        }
        p += 4;
        ++n;
    }
    return fail(s);
}

/* C1/B49A finds the counter sections after the first FF byte. It scans
   byte by byte: the Blue Beast's (enemy 127) last action list ends in FF
   with no FE, which an entry-wise scan cannot pass. */
static int counter_start(CtBattleAi *s)
{
    unsigned p = s->start;
    while (p < 65535u && s->bank[p] != 0xFF) {
        ++p;
    }
    if (p >= 65535u) {
        return fail(s);
    }
    s->counter_start = (uint16_t)(p + 1);
    return 1;
}

int ct_battle_ai_begin_death(CtBattleAi *s)
{
    CtBattleAi probe = *s;
    unsigned p, budget = AI_SCAN_LIMIT;
    if (probe.unsupported) {
        return 0;
    }
    if (!probe.counter_start && counter_start(&probe) < 0) {
        return 0;
    }
    p = probe.counter_start;
    while (budget && p < 65536u && s->bank[p] != 255) {
        unsigned at = p;
        int unused, declared = 0;
        if (conditions(&probe, &p, &budget, 0, 1, &unused, 0) < 0) {
            return 0;
        }
        while (at + 4 <= p) {
            if (s->bank[at] == 0x20) {
                declared = 1;
            }
            at += 4;
        }
        if (declared) {
            s->counter_start = probe.counter_start;
            s->counter_pending = 0;
            s->dying = 1;
            return 1;
        }
        if (skip_actions(&probe, &p, &budget) < 0) {
            return 0;
        }
    }
    return 0;
}

static int select_section(CtBattleAi *s, int is_counter, uint16_t *selected,
                          const CtBattleAiHost *host)
{
    unsigned p = is_counter ? s->counter_start : s->start, budget = AI_SCAN_LIMIT;
    while (budget) {
        int passes;
        int result;
        if (p >= 65536u) {
            return fail(s);
        }
        if (s->bank[p] == 0xFF) {
            return 0;
        }
        result = conditions(s, &p, &budget, 1, is_counter, &passes, host);
        if (result < 0) {
            return -1;
        }
        if (passes) {
            if (is_counter && (s->bank[p] & 0x80)) {
                return 0;
            }
            *selected = (uint16_t)p;
            return 1;
        }
        if (skip_actions(s, &p, &budget) < 0) {
            return -1;
        }
        /* C1:87BA-87D9 scans from the last planner's operand cursor when
           only the second condition passed. Its second FE scan passes the
           following section's conditions before dispatch resumes. */
        if (result == AI_CONDITIONS_CURSOR_MOVED) {
            if (p >= 65536u || s->bank[p] == 0xFF) {
                return 0;
            }
            if (conditions(s, &p, &budget, 0, is_counter, &passes, host) < 0) {
                return -1;
            }
        }
    }
    return fail(s);
}

void ct_battle_ai_init_program(CtBattleAi *s, const uint8_t *bank, uint16_t start)
{
    static const uint16_t nobody[8] = {255, 255, 255, 255, 255, 255, 255, 255};
    unsigned i;
    uint8_t *bytes = (uint8_t *)s;
    for (i = 0; i < sizeof(*s); ++i) {
        bytes[i] = 0;
    }
    s->enemy_ids = nobody;
    s->bank = bank;
    s->start = start;
    s->distance_sq = UINT32_MAX;
    s->reaction_distance_sq = UINT32_MAX;
    s->enemy_distance_sq = UINT32_MAX;
    s->nearest_enemy_id = s->farthest_enemy_id = 255;
    s->op = 0xFF;
    s->self_slot = 255;
}

void ct_battle_ai_init(CtBattleAi *s, uint8_t enemy_id)
{
    ct_battle_ai_init_program(s, ct_battle_bank_cc,
                              ct_battle_u16(ct_battle_ai_pointers + (unsigned)enemy_id * 2));
    if (s->start < AI_FIRST_SCRIPT || s->start == 0xFFFF) {
        s->unsupported = 1;
    }
}

void ct_battle_ai_roster(CtBattleAi *s, const uint16_t ids[8])
{
    s->enemy_ids = ids;
}

void ct_battle_ai_reaction(CtBattleAi *s, uint8_t cls, uint8_t action)
{
    s->reaction_class = cls & 0xF0;
    s->reaction_action = action;
}

void ct_battle_ai_element(CtBattleAi *s, uint8_t element)
{
    s->reaction_element = element;
}

void ct_battle_ai_self(CtBattleAi *s, const CtBattleStats *stats, uint8_t slot)
{
    s->self_stats = stats;
    s->self_slot = slot;
}

int ct_battle_ai_flag(CtBattleAi *s, uint8_t flags)
{
    /* C1/9DCE processes the first set bit only. The slot-vs-seat status
       writes (20/02), and shared damage reset (08), need host context. */
    if (flags & 0x80) {
        return 1;
    }
    if (flags & 0x40) {
        s->turn_count = 0;
        return 1;
    }
    if (flags & 0x20) {
        return 0;
    }
    if (flags & 0x10) {
        return 1;
    }
    if (flags & 0x08) {
        return 0;
    }
    if (flags & 0x04) {
        ++s->turn_count;
        return 1;
    }
    return !(flags & 0x02);
}

void ct_battle_ai_spatial(CtBattleAi *s, uint8_t x, uint8_t y, uint16_t near_id, uint16_t far_id,
                          uint32_t d)
{
    s->screen_x = x;
    s->screen_y = y;
    s->nearest_enemy_id = near_id;
    s->farthest_enemy_id = far_id;
    s->enemy_distance_sq = d == UINT32_MAX ? UINT32_MAX : (uint16_t)d;
}

void ct_battle_ai_set_distance(CtBattleAi *s, uint32_t distance_sq)
{
    /* C1/2BA2 adds the squared byte axes in16 bits and drops carry. */
    s->distance_sq = distance_sq == UINT32_MAX ? UINT32_MAX : (uint16_t)distance_sq;
    s->reaction_distance_sq = s->distance_sq;
}

void ct_battle_ai_context(CtBattleAi *s, CtBattleRng *rng, unsigned pcs, unsigned pa, unsigned ea,
                          unsigned other, unsigned enemies, uint32_t reaction)
{
    s->rng = rng;
    s->pc_count = (uint8_t)pcs;
    s->pc_ailments = (uint8_t)pa;
    s->enemy_ailments = (uint8_t)ea;
    s->other_enemy = (uint8_t)other;
    s->enemy_count = (uint8_t)enemies;
    s->reaction_distance_sq = reaction == UINT32_MAX ? UINT32_MAX : (uint16_t)reaction;
}

int ct_battle_ai_next_host(CtBattleAi *s, int is_counter, const CtBattleAiHost *host)
{
    unsigned i, p, length;
    int result;
    s->op = 0xFF;
    for (i = 0; i < sizeof(s->args); ++i) {
        s->args[i] = 0;
    }
    if (s->unsupported) {
        return -1;
    }
    if (is_counter) {
        if (!s->counter_start && counter_start(s) < 0) {
            return -1;
        }
        if (!s->counter_pending) {
            result = select_section(s, 1, &s->counter_actions, host);
            if (result <= 0) {
                return result;
            }
            s->counter_pc = s->counter_actions;
        }
        p = s->counter_pc;
    } else {
        uint16_t section;
        result = select_section(s, 0, &section, host);
        if (result <= 0) {
            return result;
        }
        if (s->actions != section) {
            s->actions = section;
            s->pc = section;
        }
        p = s->bank[s->actions] == 4 ? s->actions : s->pc;
        /* C1/8CAC: any byte from $80 up ends the list (FE, or the FF that
           closes the Blue Beast's), and the turn starts it over. */
        if (s->bank[p] & 0x80) {
            p = s->actions;
        }
    }
    if (select_action(s, &p) < 0) {
        return -1;
    }
    s->op = s->bank[p];
    length = action_length(s->op);
    /* The largest supported action is sixteen bytes: op + args[15]. */
    if (!length || p + length >= 65536u) {
        return fail(s);
    }
    for (i = 1; i < length; ++i) {
        s->args[i - 1] = s->bank[p + i];
    }
    if (is_counter) {
        s->counter_pc = (uint16_t)(p + length);
        s->counter_pending = (uint8_t)(s->bank[p + length] != 0xFE);
    } else {
        s->pc = (uint16_t)(p + length);
    }
    return 1;
}

int ct_battle_ai_next(CtBattleAi *s, int is_counter)
{
    return ct_battle_ai_next_host(s, is_counter, 0);
}
