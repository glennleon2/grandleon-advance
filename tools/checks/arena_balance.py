"""Measure what cheering is worth in the Arena's solo matches.

Repeats the formulas of src/bonus/arena_match.c on the generated monster, rival and
technique tables. For every tier the stable monster first gets the strength
that wins a chosen share of matches without cheering; the same matches are then
played with each kind of cheering. See docs/arena-of-the-ages.md.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass, field
import math
from multiprocessing import Pool
from pathlib import Path
import random
import re
import toolpath  # noqa: F401

ROOT = Path(__file__).resolve().parents[2]
TABLES = ROOT / "build/generated/dream_route_assets.c"
HP, STRENGTH, SPEED, DODGE, MAGIC_GUARD, CRITICAL, MAGIC, GUARD, TRUST = range(9)
NO_ITEM, HAWK_TALON, SHIELD_CLOAK, FERAL_WRATH = 8, 5, 6, 7
ELEMENTS = range(1, 5)
ACTION_FRAMES = 56
FRAME_RATE = 59.7275
CHEERS, CHEER_POWER = 3, 7 / 5
CHARGE_SCALE = 0.7
GAUGE_PIXELS, WINDOW_PIXELS = 104, 11
TYPICAL_SPEED = 15
# The class that suits each tier, and species of that class.
TIER_CLASS = (0, 0, 1, 1, 2, 3)
CLASS_SPECIES = (
    (1, 2, 3, 4),
    (5, 7, 14, 16, 23, 32, 41),
    (9, 11, 18, 20, 27, 36, 45),
    (13, 22, 31, 40, 49),
)
TIER_TRUST = (8, 15, 25, 40, 60, 75)
SUPPLY_ORDER = (1, 2, 3, 4, FERAL_WRATH, HAWK_TALON)


def _body(text, name):
    start = text.index("=", text.index(name))
    return text[start + 1 : text.index(";", start)]


def _nested(text, name):
    body = re.sub(r"\[\w+\]\s*=", "", _body(text, name))
    return eval(body.strip().replace("{", "[").replace("}", "]"), {"__builtins__": {}})


def _bytes(text, name):
    body, table = _body(text, name), [0] * 256
    named = re.findall(r"\[(\w+)\]\s*=\s*(\w+)", body)
    values = named or enumerate(re.findall(r"\w+", body))
    for index, value in values:
        table[int(str(index), 0)] = int(value, 0)
    return table


class Tables:
    def __init__(self, path=TABLES):
        text = path.read_text(encoding="latin-1")
        self.species = _nested(text, "ct_arena_species[64]")
        self.roster = _nested(text, "ct_arena_solo_roster")
        self.modifiers = _nested(text, "ct_arena_solo_modifiers")
        self.profiles = _nested(text, "ct_arena_solo_profiles")
        self.choices = _nested(text, "ct_arena_solo_ai")
        self.power = _bytes(text, "ct_arena_tech_power")
        self.ailment = _bytes(text, "ct_arena_tech_ailment")


@dataclass
class Policy:
    """How often a cheered turn is good, and how often it is spent for nothing."""

    good: float = 0.0
    bad: float = 0.0


@dataclass
class Fighter:
    species: int
    stats: list
    elements: int
    command: int = NO_ITEM
    boost: int = 0
    charge: int = 0
    cheers: int = CHEERS
    ailments: list = field(default_factory=lambda: [0, 0, 0])

    def __post_init__(self):
        self.hp = self.stats[HP]
        self.limit = int((19 / (1 + self.stats[SPEED]) + 3.7) * 120 * CHARGE_SCALE)


def attack(rng, tables, actor, target, command, power):
    elemental = command in ELEMENTS
    spell = elemental and actor.elements >> (command - 1) & 1
    dodge = 0 if target.ailments[0] else target.stats[DODGE]
    if rng.random() * 100 >= int(100 - 0.4 * dodge):
        return 0
    critical = (
        rng.random() * 100 < actor.stats[CRITICAL]
        and not actor.ailments[0]
        and (not elemental or spell)
    )
    row, rival = tables.species[actor.species], tables.species[target.species]
    technique = row[5][command - 1] if spell else row[4]
    force = actor.stats[MAGIC if spell else STRENGTH]
    if actor.boost == HAWK_TALON and not spell:
        force += 5
    guard = target.stats[MAGIC_GUARD if spell else GUARD]
    base = 10 * tables.power[technique] if spell else 60
    damage = (2 - guard / 100) * force * (rng.randint(base, base + 20) / 10)
    if critical:
        damage *= 4 if actor.boost == FERAL_WRATH else 2
    if spell and row[2] == command - 1:
        damage *= 2
    if spell and rival[2] == command - 1:
        damage /= 2
    if target.boost == SHIELD_CLOAK:
        damage = damage * 2 / 3
    ailment = tables.ailment[technique]
    if 0 < ailment <= 3:
        target.ailments[ailment - 1] = 3
    return max(1, int(int(damage) * power))


def act(rng, tables, actor, target, cheered):
    command = actor.command
    ignores = actor.ailments[1] or rng.random() * 100 >= 60 + actor.stats[TRUST] // 3
    if command != NO_ITEM and not cheered and ignores:
        command = NO_ITEM
    power = CHEER_POWER if cheered else 1
    if command == 0:
        healing = int(actor.stats[HP] * (0.1 + actor.stats[TRUST] / 1000)) * power
        actor.hp = min(actor.stats[HP], actor.hp + int(healing))
    elif command in (HAWK_TALON, SHIELD_CLOAK, FERAL_WRATH):
        actor.boost = command
    else:
        target.hp -= attack(rng, tables, actor, target, command, power)
        actor.boost = 0
    if command != NO_ITEM:
        actor.command = NO_ITEM
    actor.ailments = [max(0, turns - 1) for turns in actor.ailments]
    actor.charge = 0


def rival_choice(rng, weights, frames, fighter):
    """The rival readies an item again after each random delay."""
    while frames > 0:
        frames -= rng.randrange(120) + 1
        selection = rng.random() * 100
        for item, weight in enumerate(weights):
            if selection < weight:
                fighter.command = item
                break
            selection -= weight


def charge(rng, fighters):
    rates = [1 if fighter.ailments[2] else 2 for fighter in fighters]
    frames = max(
        1,
        min(
            -(-(fighter.limit + 1 - fighter.charge) // rate)
            for fighter, rate in zip(fighters, rates)
        ),
    )
    for fighter, rate in zip(fighters, rates):
        fighter.charge += frames * rate
    ready = [fighter.charge > fighter.limit for fighter in fighters]
    if all(ready):
        first, second = (fighter.stats[SPEED] for fighter in fighters)
        return frames, rng.randrange(2) if first == second else int(first < second)
    return frames, ready.index(True)


def bout(rng, tables, fighters, weights, policy, supplies):
    supplies, frames, turns = dict.fromkeys(supplies, 1), 0, 0
    while True:
        waited, side = charge(rng, fighters)
        frames += waited + ACTION_FRAMES
        rival_choice(rng, weights, waited, fighters[1])
        actor, target, cheered = fighters[side], fighters[1 - side], False
        if side == 0:
            turns += 1
            item = next(
                (
                    item
                    for item in supplies
                    if supplies[item] and not (item >= HAWK_TALON and actor.boost)
                ),
                None,
            )
            if actor.command == NO_ITEM and item is not None:
                actor.command, supplies[item] = item, 0
            press = rng.random()
            if actor.cheers and press < policy.good + policy.bad:
                actor.cheers -= 1
                cheered = press < policy.good
        act(rng, tables, actor, target, cheered)
        if target.hp <= 0:
            return side == 0, frames, turns


def play(tables, tier, strength, policy, supplies, count, seed):
    rng, rank = random.Random(seed * 7919 + tier), TIER_CLASS[tier]
    wins, seconds, turns = 0, [], 0
    for _ in range(count):
        species = rng.choice(CLASS_SPECIES[rank])
        base = tables.species[species][1]
        stats = [max(1, int(base[HP] * (1 + strength * 0.03)))]
        stats += [min(99, max(0, int(value + strength))) for value in base[1:TRUST]]
        stats.append(min(99, base[TRUST] + TIER_TRUST[tier]))
        roster, profile = tables.roster[tier][rank], tables.profiles[rank][tier]
        rival = roster[1 + rng.randrange(roster[0])]
        modifier = tables.modifiers[rng.randint(profile[0], profile[1])]
        rival_stats = [
            max(int(stat == HP), value + modifier[stat])
            for stat, value in enumerate(tables.species[rival][1])
        ]
        fighters = [Fighter(species, stats, 15 if supplies else 0), Fighter(rival, rival_stats, 15)]
        weights = tables.choices[rng.randint(profile[2], profile[3])]
        won, frames, own_turns = bout(rng, tables, fighters, weights, policy, supplies)
        wins += won
        turns += own_turns
        seconds.append(frames / FRAME_RATE)
    seconds.sort()
    return 100 * wins / count, sum(seconds) / count, turns / count, seconds[int(count * 0.95)]


def even_strength(tables, tier, share, supplies):
    low, high = -25.0, 70.0
    for step in range(9):
        middle = (low + high) / 2
        if play(tables, tier, middle, Policy(), supplies, 1500, step + 5)[0] < share:
            low = middle
        else:
            high = middle
    return (low + high) / 2


def timing(spread_ms, forgotten):
    """The chance to press in the mark with a normally distributed error."""
    frames = CHARGE_SCALE * (19 / (1 + TYPICAL_SPEED) + 3.7) * 60 * WINDOW_PIXELS / GAUGE_PIXELS
    hit = math.erf(frames * 1000 / FRAME_RATE / 2 / spread_ms / math.sqrt(2))
    return Policy((1 - forgotten) * hit, (1 - forgotten) * (1 - hit))


POLICIES = {
    "never": Policy(),
    "mashing": Policy(0, 1),
    "poor": timing(200, 0.1),
    "average": timing(100, 0.1),
    "perfect": Policy(1, 0),
}


def measure(job):
    tier, share, supplies, count = job
    tables = Tables()
    strength = even_strength(tables, tier, share, supplies)
    return job, {
        name: play(tables, tier, strength, policy, supplies, count, 3)
        for name, policy in POLICIES.items()
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--matches", type=int, default=4000)
    parser.add_argument("--jobs", type=int, default=5)
    args = parser.parse_args()
    jobs = [
        (tier, share, supplies, args.matches)
        for supplies in ((), SUPPLY_ORDER)
        for share in (25, 50, 75)
        for tier in range(6)
    ]
    with Pool(args.jobs) as pool:
        results = pool.map(measure, jobs, 1)
    print(
        "supplies share tier "
        + " ".join(f"{name:>8}" for name in POLICIES)
        + "   seconds turns 95th"
    )
    for (tier, share, supplies, _), rates in results:
        _, seconds, turns, longest = rates["never"]
        print(
            f"{'used' if supplies else 'none':>8} {share:>5} {tier + 1:>4} "
            + " ".join(f"{rate[0]:8.1f}" for rate in rates.values())
            + f"   {seconds:7.0f} {turns:5.1f} {longest:4.0f}"
        )
    for start in range(0, len(results), 6):
        rows = [rates for _, rates in results[start : start + 6]]
        print(
            "mean",
            results[start][0][1],
            " ".join(f"{name} {sum(row[name][0] for row in rows) / 6:.1f}" for name in POLICIES),
        )


if __name__ == "__main__":
    main()
