/* Native arithmetic adapted from BelthasarProject 9dcdf626, src/battle/battle.c
   (MIT, third_party/belthasar/LICENSE), checked against the original USA ROM.
   Only the values actually needed by combat are retained. No CPU/WRAM image,
   floating point, heap allocation, or per-frame multiplication is required. */
#include "battle_math.h"
#include "arena.h"
#include "battle_stats.h"
#include "sanctum.h"

#include <string.h>

enum {
    ELEMENT_LIGHT = 0x80,
    ELEMENT_SHADOW = 0x40,
    ELEMENT_WATER = 0x20,
    ELEMENT_FIRE = 0x10,
    ELEMENT_PHYSICAL = 0x04,
    BOSS_FLAGS = 3,
    PERCENT = 100,
    STRIKE_FLAGS = 8, /* header byte 8 ($AEEE) */
    USES_WEAPON = 0x80,
    MOST_DAMAGE = 9999,
};

/* n / d, for n below 2^31 and d not zero. A triple tech resolves eighteen hits in one frame,
   and the software division runs from the cartridge; the console's own runs from its BIOS. */
static unsigned quotient(unsigned n, unsigned d)
{
#ifdef __thumb__
    register unsigned r0 __asm__("r0") = n;
    register unsigned r1 __asm__("r1") = d;

    __asm__ volatile("swi 0x06" : "+r"(r0), "+r"(r1) : : "r2", "r3", "cc");
    return r0;
#else
    return n / d;
#endif
}

int battle_mirror_counter(const CtBattleStats *wearer, const CtBattleEffect *effect,
                          CtBattleRng *rng)
{
    static const uint8_t elements[] = {ELEMENT_LIGHT, ELEMENT_WATER, ELEMENT_FIRE, ELEMENT_SHADOW};
    const CtArenaEquipment *gear = arena_equipment(wearer->equipment[3]);
    if (!gear || gear->effect < CT_ARENA_GEAR_LIGHT) {
        return 0;
    }
    if (gear->effect > CT_ARENA_GEAR_PHYSICAL) {
        if (gear->effect != CT_GEAR_COUNTER) {
            return 0;
        }
    } else if (gear->effect == CT_ARENA_GEAR_PHYSICAL) {
        if (effect->element & ELEMENT_PHYSICAL) {
            return 0;
        }
    } else if (effect->element & elements[gear->effect - CT_ARENA_GEAR_LIGHT]) {
        return 0;
    }
    return battle_math_random(rng, PERCENT, 0) < gear->chance;
}

/* raw % span. A byte holds few of a wide span, and taking them off is quicker than the
   software division: a tech on every enemy draws a dozen numbers in one frame. */
static unsigned random_within(unsigned raw, unsigned span)
{
    enum { WIDE_SPAN = 32 };

    if (span < WIDE_SPAN) {
        return raw - quotient(raw, span) * span;
    }
    while (raw >= span) {
        raw -= span;
    }
    return raw;
}

uint8_t battle_math_random(CtBattleRng *rng, uint8_t count, uint8_t base)
{
    unsigned span;
    uint8_t raw;
    /* C1/AF22 has genuine non-advancing exits. A singleton ordinary range
       DOES advance; a 255-byte span returns the raw byte without advancing. */
    if (base == 0xFF) {
        return count;
    }
    if (!count) {
        return 0;
    }
    if (count == base) {
        return count;
    }
    span = (uint8_t)(count - base);
    raw = rng->table[rng->index];
    if (span == 0xFF) {
        return raw;
    }
    ++rng->index;
    return (uint8_t)(random_within(raw, span) + base);
}

uint8_t battle_math_critical_random(CtBattleRng *rng)
{
    uint8_t v = rng->table[rng->crit_index];
    ++rng->crit_index;
    return (uint8_t)random_within(v, 100);
}

uint8_t battle_math_enemy_bonus(uint8_t attack)
{
    /* C1/C02A: truncation occurs AFTER this shift/subtract chain. */
    unsigned v = (unsigned)attack << 8;
    return (uint8_t)(((v >> 2) - (v >> 5) - (v >> 6) - (v >> 9) - (v >> 10)) >> 8);
}

static unsigned stat_scale(unsigned v, unsigned factor)
{
    return (uint8_t)(quotient(v * factor, 20) + 1u);
}

uint8_t *battle_stat_byte(CtBattleStats *s, unsigned offset)
{
    if (offset >= 0x3F && offset <= 0x42) {
        return s->resistance + offset - 0x3F;
    }
    if (offset >= 0x22 && offset <= 0x24) {
        return s->immunity + offset - 0x22;
    }
    if (offset >= 0x27 && offset <= 0x2A) {
        return s->equipment + offset - 0x27;
    }
    switch (offset) {
    case 0:
        return &s->identity;
    case 1:
        return &s->innate;
    case 0x12:
        return &s->level;
    case 0x19:
        return &s->enemy_class;
    case 0x1D:
        return &s->status;
    case 0x1E:
        return &s->ailments;
    case 0x1F:
        return &s->status2;
    case 0x20:
        return &s->buff20;
    case 0x21:
        return &s->buff21;
    case 0x25:
        return &s->buff25;
    case 0x26:
        return &s->buff26;
    case 0x36:
        return &s->power;
    case 0x37:
        return &s->vigor;
    case 0x38:
        return &s->speed;
    case 0x39:
        return &s->magic;
    case 0x3A:
        return &s->hit;
    case 0x3B:
        return &s->evade;
    case 0x3C:
        return &s->magic_defence;
    case 0x3D:
        return &s->attack;
    case 0x3E:
        return &s->defence;
    case 0x43:
        return &s->weapon;
    case 0x45:
        return &s->critical_rate;
    default:
        return 0;
    }
}

int battle_stat_read(const CtBattleStats *s, unsigned offset)
{
    const uint8_t *p;
    unsigned value;
    if (!s) {
        return -1;
    }
    if (offset >= 3 && offset <= 10) {
        value = offset < 5 ? s->hp : offset < 7 ? s->max_hp : offset < 9 ? s->mp : s->max_mp;
        return (value >> ((offset - 3) & 1 ? 8 : 0)) & 255;
    }
    p = battle_stat_byte((CtBattleStats *)s, offset);
    return p ? *p : -1;
}

static unsigned hit_stat(const CtBattleStats *a, unsigned value)
{
    if (a->ailments & 0x05) {
        return stat_scale(value, 5);
    }
    if (a->ailments & 0x40) {
        return stat_scale(value, 15);
    }
    return value;
}

static unsigned evade_stat(const CtBattleStats *t, unsigned v)
{
    uint8_t buff = t->buff20 | t->buff25;
    /* C1/DEF0. The 2x arm keeps the low byte, unlike the capped 5/2 arm. */
    if (buff & 0x40) {
        v = v * 5u / 2u;
        return v >= 255u ? 255u : v;
    }
    if (buff & 0x01) {
        return (uint8_t)(v * 2u);
    }
    if (t->ailments & 0x82) {
        return stat_scale(v, 4);
    }
    if (t->ailments & 0x05) {
        return stat_scale(v, 10);
    }
    if (t->ailments & 0x20) {
        v = stat_scale(v, 15);
    }
    if (t->ailments & 0x40) {
        v = stat_scale(v, 10);
    }
    return v;
}

static unsigned attack_modifiers(unsigned v, const CtBattleStats *a)
{
    uint8_t buff = a->buff21 | a->buff26;
    /* C1/E575. The 80 arm returns immediately; the others also process
       poison, slow, then chaos. Preserve division before multiplication. */
    if (buff & 0x80) {
        return (uint16_t)(v + (v >> 1));
    }
    if (buff & 0x08) {
        v = (uint16_t)(v / 2u * 3u);
    } else if (buff & 0x02) {
        v = (uint16_t)(v / 4u * 5u);
    }
    if (a->ailments & 0x40) {
        v = (uint16_t)quotient(v * 8u, 10);
    }
    if (a->ailments & 0x20) {
        v = (uint16_t)quotient(v * 8u, 10);
    }
    if (a->ailments & 0x04) {
        v /= 4u;
    }
    return v;
}

static unsigned target_defence(const CtBattleStats *t, unsigned selector)
{
    unsigned d = selector;
    if (selector == 0x3E) {
        d = t->defence;
    } else if (selector == 0x3C) {
        d = t->magic_defence * 5u / 2u;
    }
    /* C1/E65F's status terms, shared by physical and magical damage. */
    if (t->ailments & 0x82) {
        d = quotient((uint8_t)d * 16u, 20);
    } else {
        if (t->ailments & 0x40) {
            d = quotient((uint8_t)d * 18u, 20);
        }
        if (t->ailments & 0x05) {
            d = quotient((uint8_t)d * 18u, 20);
        }
        if (t->ailments & 0x20) {
            d = quotient((uint8_t)d * 18u, 20);
        }
    }
    return d >= 255u ? 255u : d;
}

enum { HP_DOWN_PERIOD = 30 }; /* $B12C, the same for every seat. */

/* C1/DBAA and E006. Timers retain the original ten-expiry durations;
   sleep/chaos have no expiry and are cleared by the damage wake handler. */
int battle_status_inflict(CtBattleStats *t, unsigned cat, unsigned mask)
{
    uint8_t *p;
    unsigned timer = 8;
    if (cat > 5) {
        return 0;
    }
    if (cat == 5) {
        t->immunity[0] |= (uint8_t)mask;
        return 1;
    } /* C1/DC42: no timer. */
    if (cat < 3 && t->immunity[cat] & mask) {
        return 0;
    }
    p = cat == 0   ? &t->status
        : cat == 1 ? &t->ailments
        : cat == 2 ? &t->status2
        : cat == 3 ? &t->buff20
                   : &t->buff21;
    *p |= (uint8_t)mask;
    if (cat == 1) {
        if (mask & 0x80) {
            timer = 0;
        } else if (mask & 0x40) {
            timer = 1;
        } else if (mask & 0x20) {
            timer = 2;
        } else if (mask & 0x10) {
            t->leak_timer = HP_DOWN_PERIOD; /* C1:E062 */
        }
    } else if (cat == 3) {
        if (mask & 0x80) {
            t->ailments &= 0xDF;
            timer = 3;
        } else if (mask & 0x40) {
            timer = 4;
        }
    } else if (cat == 4) {
        if (mask & 0x40) {
            timer = 5;
        } else if (mask & 0x20) {
            timer = 6;
        } else if (mask & 4) {
            timer = 7;
        }
    }
    /* DBAA's Slow/Haste arbitration belongs only to categories0..2.
       DC28's buff path returns directly after E006. E006 re-arms the
       period without rewriting FD/B0E0's remaining-expiry count. */
    if (cat < 3) {
        if ((t->ailments & 0x20) && !(t->buff25 & 0x80)) {
            t->buff20 &= 0x7F;
        } else {
            t->ailments &= 0xDF;
        }
    }
    if (timer < 8) {
        t->status_timer[timer] = 0;
        if (!t->status_count[timer]) {
            t->status_count[timer] = 10;
        }
        if (timer == 6) {
            t->regen_period = 25;
        }
    }
    return 1;
}

unsigned battle_status_leak(CtBattleStats *t)
{
    enum { FALLEN = 0x80, HP_DOWN = 0x10, SLOW = 0x20, HASTE = 0x80 };

    if (!t->hp || (t->status & FALLEN) || !(t->ailments & HP_DOWN)) {
        return 0;
    }
    if (!t->leak_timer) {
        t->leak_timer = HP_DOWN_PERIOD;
    }
    if (--t->leak_timer) {
        return 0;
    }
    /* C1:8AC0: Haste halves the reload; Slow is tested last and wins. The
       status has no expiry count. */
    if (t->ailments & SLOW) {
        t->leak_timer = HP_DOWN_PERIOD * 2;
    } else if ((t->buff20 | t->buff25) & HASTE) {
        t->leak_timer = HP_DOWN_PERIOD / 2;
    } else {
        t->leak_timer = HP_DOWN_PERIOD;
    }
    return 1;
}

void battle_status_rearm_regen(CtBattleStats *t)
{
    /* C1/8B2C: the +20 Haste read is overwritten by +25; Slow takes
       precedence and reloads twice the original base, not twice Haste. */
    t->regen_period = (t->ailments & 0x20) ? 50 : (t->buff25 & 0x80) ? 12 : 25;
}

static unsigned status_tick(CtBattleStats *t, unsigned *regen, unsigned pending, int deferred)
{
    static const uint8_t period[8] = {60, 150, 90, 110, 90, 60, 25, 60};
    unsigned i, damage = 0;
    uint8_t mask[8] = {0x80, 0x40, 0x20, 0x80, 0x40, 0x40, 0x20, 4};
    uint8_t *p[8] = {&t->ailments, &t->ailments, &t->ailments, &t->buff20,
                     &t->buff20,   &t->buff21,   &t->buff21,   &t->buff21};
    if (!t->hp || t->status & 0x80) {
        return 0;
    }
    for (i = 0; i < 8; i++) {
        if ((i == 6 ? t->buff21 | t->buff26 : *p[i]) & mask[i]) { /* C1/8B7C: $5E4E|$5E53 */
            unsigned ticks = period[i];
            if (i == 6 && t->regen_period) {
                ticks = t->regen_period;
            }
            if (deferred && ((i == 1 && (pending & 1)) || (i == 6 && (pending & 2)))) {
                continue;
            }
            if (i == 1) {
                ticks = (uint8_t)(ticks + t->vigor);
            }
            if (!t->status_count[i]) {
                t->status_count[i] = 10;
            }
            if (++t->status_timer[i] < ticks) {
                continue;
            }
            t->status_timer[i] = 0;
            if (i == 1) {
                damage += t->max_hp / ((t->vigor >> 1) + 8);
                continue;
            }
            if (i == 6 && deferred) {
                *regen = 1;
                continue;
            }
            if (i == 6) {
                battle_status_rearm_regen(t);
            }
            if (--t->status_count[i]) {
                continue;
            }
            t->status_count[i] = 10;
            if (i == 6) {
                *regen = 1; /* the host's status action restores the MP */
            } else if (i != 2) {
                *p[i] &= (uint8_t)~mask[i]; /* Source Slow bit survives its tenth expiry. */
            }
        }
    }
    return damage;
}

unsigned battle_status_tick(CtBattleStats *t, unsigned *regen)
{
    return status_tick(t, regen, 0, 0);
}

unsigned battle_status_tick_deferred(CtBattleStats *t, unsigned *regen, unsigned pending)
{
    return status_tick(t, regen, pending, 1);
}

int battle_effect_supported(const CtBattleEffect *e)
{
    static const CtBattleStats empty;
    unsigned flags = e->header[7] | e->action_flags, type = e->header[5];
    if (e->header[0] == 255) {
        return 1; /* Native enemy effect-FF sentinel. */
    }
    if (e->header[0] == 6) {
        return e->extra_routine == 12;
    }
    if (e->header[0] == 5) {
        return (e->header[1] & 0xC0) == 0x80 || (e->header[1] & 0xC0) == 0x40;
    }
    if (e->header[0] == 7) {
        return 1; /* C1/D3F4: heal, then sacrifice the caster. */
    }
    if (e->header[0] == 8) {
        CtBattleEffect single = *e;
        if (!e->header[1] || e->header[1] > 4) {
            return 0;
        }
        single.header[0] = 3;
        return battle_effect_supported(&single);
    }
    if (e->header[0] < 3) {
        return e->header[0] != 2 || e->header[1] < 6;
    }
    if (e->header[0] != 3 ||
        (!(flags & 0x20) && (battle_stat_read(&empty, e->header[3]) < 0 ||
                             battle_stat_read(&empty, e->header[4]) < 0)) ||
        type > 6 || (!type && e->header[9]) || (flags & 2)) {
        return 0;
    }
    if (!e->extra_effect || e->extra_effect == 1) {
        return 1;
    }
    return e->extra_routine == 2 || (e->extra_routine >= 3 && e->extra_routine <= 5) ||
           e->extra_routine == 7 || e->extra_routine == 16 || e->extra_routine == 19 ||
           e->extra_routine == 6 || e->extra_routine == 8 || e->extra_routine == 9 ||
           e->extra_routine == 10 || e->extra_routine == 11 || e->extra_routine == 14 ||
           (e->extra_routine == 15 && (e->extra_a == 0x21 || e->extra_a == 0x23)) ||
           e->extra_routine == 17 || e->extra_routine == 18;
}

typedef struct Strike {
    const CtBattleStats *attacker;
    CtBattleStats *target;
    const CtBattleEffect *effect;
    CtBattleRng *rng;
    CtBattleHit *hit;
    unsigned damage;
    int bypass_protect;
} Strike;

static int chance(Strike *s, unsigned percent)
{
    return battle_math_random(s->rng, PERCENT, 0) <= percent;
}

static void add_ailment(Strike *s, unsigned mask)
{
    s->hit->status_changed = (uint8_t)battle_status_inflict(s->target, 1, mask);
}

/* The action's element against the target's four resistances. */
static void element_damage(Strike *s)
{
    for (unsigned element = 0; element < 4; ++element) {
        unsigned resistance = s->target->resistance[element], divisor = resistance & 63;

        if (!(s->effect->element & (0x80u >> element))) {
            continue;
        }
        if (resistance & 64) {
            divisor = (uint8_t)(divisor - 2);
        }
        s->damage = divisor ? quotient((uint16_t)(s->damage * 4u), divisor) : 0;
        s->hit->healing = (uint8_t)((resistance & 128) != 0);
        return;
    }
}

static void random_ailment(Strike *s)
{
    unsigned roll = battle_math_random(s->rng, 101, 0);

    add_ailment(s, roll < 0x28 ? 4 : roll < 0x41 ? 128 : roll < 0x5A ? 2 : roll < 0x64 ? 64 : roll);
}

/* C1:EE27, Wondershot. Digits 5 and 6 add half of the damage; the original
   adds half of a leftover work word there (DIV-019). */
static unsigned clock_damage(unsigned damage, unsigned digit)
{
    static const uint8_t halves[10] = {0, 1, 1, 2, 2, 3, 3, 4, 4, 6};

    return digit ? damage * halves[digit % 10] / 2 : quotient(damage, 10);
}

static void clear_flags(Strike *s, unsigned offset, unsigned mask)
{
    uint8_t *flags = offset == 0x21 ? &s->target->buff21 : &s->target->immunity[1];
    unsigned before = *flags;

    *flags &= (uint8_t)~mask;
    s->hit->status_changed = (uint8_t)(before != *flags);
}

static void remove_or_miss(Strike *s, unsigned percent)
{
    if (!(s->target->enemy_class & 128) && chance(s, percent)) {
        s->hit->lethal = 1;
        return;
    }
    s->hit->missed = 1;
    s->hit->script_flags |= CT_HIT_REMOVE_TARGET;
    s->damage = 0;
}

/* The Graedus' routine 14. Creatures of class 80 take the plain shot, as in the
   ROM. A boss, by either flag of its record, takes nothing, and
   without damage or a miss no number shows. */
static void halve_hp(Strike *s, unsigned percent)
{
    enum { NOT_HALVED = 0x80 };

    if (s->target->enemy_flags & BOSS_FLAGS) {
        s->damage = 0;
    } else if (!(s->target->enemy_class & NOT_HALVED) && chance(s, percent)) {
        s->damage = s->target->hp >> 1;
    }
}

/* C1:FA61's handlers, by the first byte of a CC:2A05 row. Routine 21 is the
   DS release's: routine 16 with the attacker's MP. */
static void extra_effect(Strike *s, unsigned routine, unsigned a, unsigned b)
{
    enum { ROBOT_STOP_CHANCE = 0x50, ALWAYS_MOST = 1 };

    switch (routine) {
    case 2:
    case 11:
        s->damage = b ? quotient((uint16_t)(s->damage * a), b) : s->damage;
        if (routine == 11) {
            element_damage(s);
        }
        break;
    case 3:
        if (s->target->enemy_class & a) {
            s->damage = (uint16_t)(s->damage * b / 2);
        }
        break;
    case 4:
        s->damage = (uint16_t)(s->damage * (s->effect->party_gaps + 1u));
        break;
    case 5:
        s->damage = (uint16_t)clock_damage(s->damage, s->effect->clock_digit);
        break;
    case 6:
        random_ailment(s);
        break;
    case 7:
        if (chance(s, ROBOT_STOP_CHANCE) && (s->target->enemy_class & a)) {
            add_ailment(s, b);
        }
        break;
    case 8:
        if (chance(s, a)) {
            add_ailment(s, b);
        }
        break;
    case 9:
        if (chance(s, a)) {
            s->damage = (uint16_t)(s->target->hp - 1u);
            s->bypass_protect = 1;
            s->hit->script_flags |= CT_HIT_PROTECTION_OFF;
        }
        break;
    case 10:
        element_damage(s);
        break;
    case 14:
        halve_hp(s, a);
        break;
    case 15:
        clear_flags(s, a, b);
        break;
    case 16:
        s->damage = (uint16_t)(s->attacker->hp % 10u * s->damage / b);
        break;
    case 17:
        if (b) {
            s->hit->lethal = 1;
        } else {
            s->hit->sacrifice = 1;
        }
        break;
    case 18:
        remove_or_miss(s, a);
        break;
    case 19:
        if (s->hit->critical) {
            s->damage = b == ALWAYS_MOST ? MOST_DAMAGE : (uint16_t)(s->damage * 2u);
        }
        break;
    case 21:
        s->damage = (uint16_t)(s->attacker->mp % 10u * s->damage / b);
        break;
    default:
        break;
    }
}

/* DS overlay 03:02129690, on the finished damage in this order: the Master's
   Crown, the Venus Bow and Nu Arcana. The last two answer basic attacks only.
   The guard bits are battle block +1A, from enemy record byte 21. */
static unsigned added_gear_damage(const Strike *s, unsigned damage)
{
    enum { HELMET, WEAPON = 2, ACCESSORY, CROWN_PERCENT = 125, VENUS_DAMAGE = 777 };

    const CtBattleStats *attacker = s->attacker, *target = s->target;
    const CtSanctumItem *helmet, *weapon;

    if (attacker->is_enemy) {
        return damage;
    }
    helmet = sanctum_item(attacker->equipment[HELMET]);
    weapon = sanctum_item(attacker->equipment[WEAPON]);
    if (helmet && helmet->common.effect == CT_GEAR_DAMAGE_UP) {
        damage = quotient(damage * CROWN_PERCENT, PERCENT);
    }
    if (!s->effect->critical_multiplier) {
        return damage;
    }
    if (weapon && weapon->common.effect == CT_GEAR_FIXED_DAMAGE) {
        damage = VENUS_DAMAGE;
    }
    if (attacker->equipment[ACCESSORY] == CT_ARENA_NU_ARCANA && target->is_enemy && target->hp &&
        !(target->enemy_flags & BOSS_FLAGS) &&
        battle_math_random(s->rng, PERCENT, 0) < arena_equipment(CT_ARENA_NU_ARCANA)->chance) {
        damage = (uint16_t)(target->hp - 1u);
    }
    return damage;
}

int battle_math_resolve(const CtBattleStats *a, CtBattleStats *t, const CtBattleEffect *e,
                        CtBattleRng *rng, CtBattleHit *out)
{
    if (!battle_effect_supported(e)) {
        memset(out, 0, sizeof(*out));
        out->unsupported = 1;
        return 0;
    }
    battle_math_strike(a, t, e, rng, out);
    return 1;
}

__attribute__((optimize("O2"))) void
battle_math_strike(const CtBattleStats *a, CtBattleStats *t, const CtBattleEffect *e,
                   CtBattleRng *rng, CtBattleHit *out)
{
    enum { MISS_ON_CLASS = 0x40, MISS_ON_EVADE = 0x80 };

    unsigned i, type = e->header[5], power = e->header[9], flags = e->header[7] | e->action_flags;
    unsigned base, bonus_max, def, damage;
    Strike strike;
    const uint8_t *weapon_effect;
    memset(out, 0, sizeof(*out));
    if (e->header[0] == 255) {
        return;
    }
    if (e->header[0] == 6) {
        unsigned chance = e->header[1];
        if (a->equipment[3] == 0xA5) {
            chance = (uint8_t)(chance * 3);
        }
        out->hit_roll = battle_math_random(rng, 100, 0);
        out->hit_percent = (uint8_t)chance;
        if (out->hit_roll > chance) {
            out->missed = 1;
            return;
        }
        out->charm = (uint8_t)(1 + (battle_math_random(rng, 100, 0) < e->extra_a));
        return;
    }
    if (e->header[0] == 8) {
        CtBattleEffect single = *e;
        CtBattleHit hit;
        unsigned hits = e->header[1], landed = 0;
        single.header[0] = 3;
        out->missed = 1;
        out->strikes = (uint8_t)hits;
        for (i = 0; i < hits; i++) {
            /* C1/D44A overwrites AE4D after a landed hit: subsequent
               strikes omit accuracy/class/status gates, keeping variance. */
            if (landed) {
                single.header[7] = 0x20;
                single.action_flags = 0;
            }
            battle_math_strike(a, t, &single, rng, &hit);
            out->strike_damage[i] = hit.damage;
            if (hit.missed) {
                out->strike_miss |= (uint8_t)(1u << i);
            }
            out->damage = (uint16_t)(out->damage + hit.damage);
            out->missed &= hit.missed;
            out->woke |= hit.woke;
            out->critical |= hit.critical;
            out->script_flags |= hit.script_flags;
            out->status_changed |= hit.status_changed;
            out->lethal |= hit.lethal;
            out->sacrifice |= hit.sacrifice;
            out->base = hit.base;
            out->bonus = hit.bonus;
            if (!hit.missed) {
                landed = 1;
            }
        }
        return;
    }
    if (e->header[0] == 5) {
        unsigned resource;
        /* C1/D371 -> E77B: max resource*header[2]/20, plus a
           0..(base/10+2) draw, floor1, then clamp to the resource held.
           The attacker restore and victim loss are separate span-end slots. */
        for (resource = 0; resource < 2; resource++) {
            if (e->header[1] & (resource ? 0x40 : 0x80)) {
                unsigned maximum = resource ? t->max_mp : t->max_hp,
                         current = resource ? t->mp : t->hp;
                unsigned amount = (uint16_t)((uint32_t)maximum * e->header[2] / 20u);
                amount =
                    (uint16_t)(amount + battle_math_random(rng, (uint8_t)(amount / 10u + 3u), 0));
                if (!amount) {
                    amount = 1;
                }
                if (amount > current) {
                    amount = current;
                }
                if (resource) {
                    out->mp_damage = out->drain_mp = (uint16_t)amount;
                } else {
                    out->damage = out->drain_hp = (uint16_t)amount;
                }
            }
        }
        out->woke = t->ailments & 6;
        t->ailments &= 0xF9;
        return;
    }
    if (e->header[0] < 3 || e->header[0] == 7) {
        unsigned kind = e->header[0] == 7 ? 0 : e->header[0], mult = e->header[1] & 31, amount = 0;
        if (e->header[0] == 7) {
            out->sacrifice = 1;
        }
        if (kind == 2) {
            if (!(flags & 0x20)) {
                unsigned accuracy =
                    (uint8_t)(e->header[5] + (e->header[6] ? a->magic / e->header[6] : 0));
                out->hit_roll = battle_math_random(rng, 100, 0);
                out->hit_percent = (uint8_t)accuracy;
                if (out->hit_roll > accuracy) {
                    out->missed = 1;
                    return;
                }
            }
            out->status_changed = (uint8_t)battle_status_inflict(t, e->header[1], e->header[2]);
            return;
        }
        if (kind == 1) {
            t->status &= (uint8_t)(e->header[1] & 128 ? 0x40 : 0xC0);
            t->ailments = 0;
            t->status2 &= 0xC2;
            out->status_changed = 1;
        }
        if (kind == 0 || (e->header[1] & 0x40)) {
            if (e->header[2] & 128) {
                amount = mult == 15 ? t->max_hp : a->magic * mult;
                if (mult != 15 && amount % 50) {
                    amount += battle_math_random(rng, a->magic, 0);
                }
                if (!t->is_enemy && amount > 999) {
                    amount = 999;
                }
            }
            if (e->header[2] & 64) {
                out->mp_restore = (uint16_t)(mult == 15 ? t->max_mp : 10u * mult);
            }
        }
        out->damage = (uint16_t)amount;
        out->healing = 1;
        return;
    }
    if (!(flags & 0x10) && t->is_enemy && (e->header[10] & t->enemy_class)) {
        out->missed = 1;
        out->immune = 1;
        if (e->header[11] & MISS_ON_CLASS) {
            out->script_flags |= CT_HIT_MISS_VARIANT;
        }
        return;
    }
    if (!(flags & 0x20)) {
        unsigned hit = hit_stat(a, (unsigned)battle_stat_read(a, e->header[3])),
                 evade = evade_stat(t, (unsigned)battle_stat_read(t, e->header[4]));
        /* C1/DFD3's second divide reads the first divide's retained high
           word8000. Its low quotient byte affects evade ONLY on a carry.
           Preserve this original quirk without emulating either divider. */
        if (a->level >= t->level) {
            unsigned q = quotient((unsigned)(a->level - t->level), 20);
            if (q && (uint8_t)((0x80000000u + q) / 20u) + evade > 255u) {
                evade = 255;
            }
        }
        unsigned pct = hit >= evade ? 99u : quotient(hit * 100u, evade);
        out->hit_percent = (uint8_t)pct;
        out->hit_roll = battle_math_random(rng, 100, 0);
        if (pct < out->hit_roll) {
            out->missed = 1;
            if (e->header[11] & MISS_ON_EVADE) {
                out->script_flags |= CT_HIT_MISS_VARIANT;
            }
            return;
        }
    }
    switch (type) {
    case 0:
        /* C1/E42F: power * indexed weapon byte /18, then the attacker's
           +36 power stat *77/256 selects the bonus range. With header
           power0 the indexed read cannot affect the product; keep its
           bonus draw and the shared min-one floor. Other type0 records
           still need the original indexed weapon operands. */
        base = 0;
        bonus_max = a->power * 77u >> 8;
        break;
    case 1:
        base = quotient(power * (a->power * 12u + a->weapon * 5u), 18);
        bonus_max = quotient(a->power, 3);
        break;
    case 2:
        base = quotient(power * (a->hit * 8u + a->weapon * 8u), 18);
        bonus_max = a->hit * 77u >> 8;
        break;
    case 3:
        base = quotient(power * 12u * (a->level + a->magic), 15);
        bonus_max = a->magic * 77u >> 8;
        break;
    case 4:
        base = quotient(power * a->attack * 2u, 18);
        bonus_max = battle_math_enemy_bonus(a->attack) + 1u;
        break;
    case 5: /* Ayla */
        base = quotient(power * (a->power * 16u + quotient((unsigned)a->level * a->level, 5)), 20);
        bonus_max = quotient(a->level, 3);
        break;
    default: { /* C1/E36D: Frog Squash, maxHP-currentHP in sixteen bits. */
        unsigned d = (uint16_t)(a->max_hp - a->hp);
        base = (uint16_t)((uint32_t)d * (uint16_t)(a->vigor * power) / 140u);
        bonus_max = (uint8_t)((d >> 3) - (d >> 6) - (d >> 7) - (d >> 10));
        break;
    }
    }
    /* Source E63B wakes before damage: later evade has already been tested. */
    if (type != 3) {
        out->woke = t->ailments & 0x06;
        t->ailments &= 0xF9;
    }
    out->bonus = battle_math_random(rng, (uint8_t)(bonus_max + 1u), 0);
    base = attack_modifiers((uint16_t)base, a);
    out->base = (uint16_t)base;
    def = target_defence(t, e->header[6]);
    out->defence = (uint8_t)def;
    /* Native 32-bit product; source low-word result after /256 and +bonus. */
    damage = (uint16_t)(((uint32_t)(uint16_t)base * (256u - def) >> 8) + out->bonus);
    if (!damage) {
        damage = 1;
    }
    t->ailments &= 0xF9;
    if (e->critical_multiplier) {
        out->critical_roll = battle_math_critical_random(rng);
        if (out->critical_roll <= a->critical_rate) {
            out->critical = 1;
            damage = (uint16_t)(damage * e->critical_multiplier);
        }
    }
    strike = (Strike){a, t, e, rng, out, damage, e->protection_off};
    if (e->extra_effect > 1) {
        extra_effect(&strike, e->extra_routine, e->extra_a, e->extra_b);
    }
    /* C1:EB1C: the attacker's weapon adds its own effect after the action's. */
    weapon_effect = e->header[STRIKE_FLAGS] & USES_WEAPON ? battle_stats_weapon_effect(a) : 0;
    if (weapon_effect) {
        extra_effect(&strike, weapon_effect[0], weapon_effect[1], weapon_effect[2]);
    }
    damage = strike.damage;
    /* Source Protect/Magic Wall round down BEFORE multiplying by seven.
       C1:DD11 skips both once $B1FC bit 0 is set. Routine 9 (C1:EF30) sets it
       and no code clears it, so it holds until the battle ends. */
    if (!strike.bypass_protect && !(flags & 0x40) && ((t->buff21 | t->buff26) & 0x04)) {
        damage = quotient(damage, 10) * 7u;
    } else if (!strike.bypass_protect && !(flags & 0x80) && ((t->buff21 | t->buff26) & 0x40)) {
        damage = quotient(damage, 10) * 7u;
    }
    damage = added_gear_damage(&strike, damage);
    if (damage >= 9999u) {
        damage = 9999u;
    }
    out->damage = t->hp && !out->lethal ? (uint16_t)damage : 0;
    if ((flags & 4) && battle_math_random(rng, 100, 0) <= e->header[1]) {
        out->status_changed = (uint8_t)battle_status_inflict(t, 1, e->header[2]);
    }
}

uint8_t battle_math_reload(uint8_t speed, uint8_t battle_speed, const uint8_t table[128])
{
    if (speed > 16) {
        speed = 16;
    }
    if (!speed) {
        speed = 1;
    }
    return (uint8_t)(105u - 6u * speed + table[(battle_speed & 7u) * 16u + speed - 1u]);
}

uint8_t battle_math_reload_status(uint8_t reload, const CtBattleStats *s)
{
    unsigned v = reload;
    if ((s->buff20 | s->buff25) & 0x80) {
        v >>= 1;
    }
    if (s->ailments & 0x20) {
        v <<= 1;
        if (v > 255) {
            v = 255;
        }
    }
    return (uint8_t)(v ? v : 1u);
}

void battle_math_atb_initial(CtBattleAtb *t, uint16_t present, unsigned count)
{
    unsigned i, min;
    if (!count) {
        return;
    }
    if (count > 11) {
        count = 11;
    }
    min = t[0].reload;
    for (i = 1; i < count; ++i) {
        if ((present & (1u << i)) && t[i].reload && t[i].reload < min) {
            min = t[i].reload;
        }
    }
    /* Slot 0 seeds the original minimum unconditionally (FD/B8FD). */
    min = (uint8_t)(min - 1u);
    for (i = 0; i < count; ++i) {
        t[i].phase = CT_ATB_CHARGING;
        t[i].remaining = (present & (1u << i)) && t[i].reload ? (uint8_t)(t[i].reload - min) : 255;
        t[i].bar = t[i].remaining;
    }
}

int battle_math_atb_tick(CtBattleAtb *t, const CtBattleStats *s)
{
    if (t->phase != CT_ATB_CHARGING || !s->hp || (s->status & 0x80) || (s->ailments & 0x82)) {
        return 0;
    }
    if (t->remaining) {
        --t->remaining;
    }
    if (t->remaining) {
        return 0;
    }
    t->phase = CT_ATB_READY;
    return 1;
}

int battle_math_atb_commit(CtBattleAtb *t)
{
    if (t->phase != CT_ATB_READY) {
        return 0;
    }
    t->phase = CT_ATB_COMMITTED;
    return 1;
}

void battle_math_atb_finish(CtBattleAtb *t, const CtBattleStats *s)
{
    t->remaining = battle_math_reload_status(t->reload, s);
    t->bar = t->remaining;
    t->phase = CT_ATB_CHARGING;
}

unsigned battle_math_atb_fill(const CtBattleAtb *t, unsigned width)
{
    unsigned bar = t->bar ? t->bar : 1, left = (unsigned)t->remaining * width / bar;
    return left >= width ? 0 : width - left;
}
