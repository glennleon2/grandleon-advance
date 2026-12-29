#ifndef CHRONO_ADVANCE_BATTLE_MATH_H
#define CHRONO_ADVANCE_BATTLE_MATH_H
#include <stdint.h>

/* Native battle operands. These are values, not a desktop WRAM address space.
   The parenthesized offsets name the original derived battle-block fields. */
typedef struct CtBattleStats {
    uint16_t hp, max_hp, mp, max_mp;
    uint8_t level, power, vigor, speed, magic, hit, evade, magic_defence;
    uint8_t attack, defence, weapon, critical_rate;                    /* +3D,+3E,+43,+45 */
    uint8_t status, ailments, status2, buff20, buff21, buff25, buff26; /* +1D..+21,+25,+26 */
    uint8_t enemy_class, is_enemy;
    uint8_t resistance[4], immunity[3]; /* Original +3F..42 and +22..24. */
    uint8_t status_timer[8], status_count[8];
    uint8_t identity, innate, equipment[4]; /* Original +00,+01,+27..2A. */
    uint8_t regen_period;                   /* AF8A reload, fixed when its handler is serviced. */
    uint8_t enemy_flags; /* Enemy record byte 21, projected to battle block +1A. */
    uint8_t leak_timer;  /* $AF7F: ticks until HP Down takes its next point. */
} CtBattleStats;

typedef struct CtBattleRng {
    const uint8_t *table; /* 256 original FD/BA61 bytes in cartridge ROM. */
    uint8_t index, crit_index;
} CtBattleRng;

typedef struct CtBattleEffect {
    uint8_t header[12]; /* Original CC/213F, CC/89C6 or CC/7AC9 record. */
    uint8_t action_flags, critical_multiplier, extra_effect, element;
    uint8_t extra_routine, extra_a, extra_b;
    uint8_t party_gaps;     /* C1:EDFD: party seats fallen or empty (AEFF = FF) */
    uint8_t clock_digit;    /* C1:EE27: last digit of the play clock's seconds */
    uint8_t protection_off; /* $B1FC bit 0, set earlier in this battle */
} CtBattleEffect;

enum { CT_HIT_MISS_VARIANT = 1, CT_HIT_REMOVE_TARGET = 2, CT_HIT_PROTECTION_OFF = 4 };

typedef struct CtBattleHit {
    uint16_t damage, base, mp_restore;
    uint16_t drain_hp, drain_mp, mp_damage; /* C1/E77B's two staged sides. */
    uint8_t bonus, defence, hit_percent, hit_roll, critical_roll;
    uint8_t missed, critical, unsupported, woke, healing, status_changed, lethal, sacrifice;
    uint8_t immune;       /* C1/DE87: missed on the target's class, not on evade. */
    uint8_t charm;        /* 0 none, 1 drop preference, 2 charm-item preference. */
    uint8_t script_flags; /* C1:E8E2 miss variant / C1:F132 target-mask removal. */
    uint16_t strike_damage[4];
    uint8_t strikes, strike_miss; /* Kind08's original popup sets0..3. */
} CtBattleHit;

/* A failed resolve sets unsupported and consumes no random bytes. The caller
   must expose the boundary instead of substituting invented damage. */
int battle_math_resolve(const CtBattleStats *attacker, CtBattleStats *target,
                        const CtBattleEffect *effect, CtBattleRng *rng, CtBattleHit *out);
/* The same for an effect battle_effect_supported has accepted: a caller with many targets
   checks it once. */
void battle_math_strike(const CtBattleStats *attacker, CtBattleStats *target,
                        const CtBattleEffect *effect, CtBattleRng *rng, CtBattleHit *out);
/* Header kinds 00/01/02 and damage share the source dispatch. */
int battle_effect_supported(const CtBattleEffect *effect);
/* Roll an equipped DS Mirror's counter against a landed hostile attack. */
int battle_mirror_counter(const CtBattleStats *wearer, const CtBattleEffect *effect,
                          CtBattleRng *rng);
/* Source battle-block vocabulary shared by accuracy, AI and dispel effects.
   Unknown offsets return -1; no substitute stat is selected. */
int battle_stat_read(const CtBattleStats *stats, unsigned offset);
uint8_t *battle_stat_byte(CtBattleStats *stats, unsigned offset);
int battle_status_inflict(CtBattleStats *target, unsigned category, unsigned mask);
/* One idle logic visit; returns periodic HP loss, staged by the host. */
unsigned battle_status_tick(CtBattleStats *target, unsigned *regen);
/* Host mode: queue individual poison/regen timer expiries for their source
   status-channel cursors. Bits 0/1 hold already-pending expiries. */
unsigned battle_status_tick_deferred(CtBattleStats *target, unsigned *regen, unsigned pending);
/* C1:8A9F: one status tick of HP Down (+1E bit $10). Returns the HP it takes, 0 or 1. */
unsigned battle_status_leak(CtBattleStats *target);
/* C1/8B2C reloads the MP-regen timer from the live Haste/Slow state. */
void battle_status_rearm_regen(CtBattleStats *target);
uint8_t battle_math_random(CtBattleRng *rng, uint8_t count, uint8_t base);
uint8_t battle_math_critical_random(CtBattleRng *rng);
uint8_t battle_math_enemy_bonus(uint8_t attack);

/* Each call is one original battle-loop logic iteration, NOT one VBlank.
   Readiness is latched until finish: committing does not refill the gauge. */
enum { CT_ATB_CHARGING, CT_ATB_READY, CT_ATB_COMMITTED };

/* bar is $9F22: the timer's last load, the gauge's full scale (FD/B93B, C1/BDA4). */
typedef struct CtBattleAtb {
    uint8_t reload, remaining, phase, bar;
} CtBattleAtb;

/* A charging gauge's fill in pixels of `width`, empty when just loaded. C1/0745
   rounds to 32 cells; the port's wider bar shows every timer step instead. */
unsigned battle_math_atb_fill(const CtBattleAtb *timer, unsigned width);
uint8_t battle_math_reload(uint8_t speed, uint8_t battle_speed, const uint8_t reload_table[128]);
uint8_t battle_math_reload_status(uint8_t reload, const CtBattleStats *stats);
void battle_math_atb_initial(CtBattleAtb *timers, uint16_t present, unsigned count);
int battle_math_atb_tick(CtBattleAtb *timer, const CtBattleStats *stats);
int battle_math_atb_commit(CtBattleAtb *timer);
void battle_math_atb_finish(CtBattleAtb *timer, const CtBattleStats *stats);

#endif
