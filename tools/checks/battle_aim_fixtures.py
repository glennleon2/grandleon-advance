"""Write tests/battle_aim_fixtures.inc from the original targeting routine.

C1/1F79 builds the list a target cursor walks and the set of lit seats, and
C1/1561 reads the pad. Both run here from the ROM on random arenas, one
target group at a time. The ARM unit test aims the same action in the same
arena and compares the cursor and the lit seats after every press.

    python tools/checks/battle_aim_fixtures.py
"""

from __future__ import annotations

import random
from pathlib import Path

import toolpath  # noqa: F401
from snes_leaf import ROM, Leaf

OUT = Path(__file__).resolve().parents[2] / "tests/battle_aim_fixtures.inc"
RIGHT, LEFT, DOWN, UP = 1, 2, 4, 8
PARTY, UNITS, NONE = 3, 11, 0xFF
ARENAS_PER_GROUP = 12
PRESSES = 6
ATTACK_GROUP = 7
BUILD_LIST, READ_PAD, PAD_READ = 0x1F79, 0x1561, 0x179C


def group_techs() -> dict[int, int]:
    """One player tech for each target group in use (CC:1ACB)."""
    techs: dict[int, int] = {}
    for tech in range(1, 0x75):
        techs.setdefault(ROM[0xC0000 + 0x1ACB + tech * 2] & 0x7F, tech)
    return techs


def arena(rng: random.Random, group: int) -> dict:
    roster = rng.sample(range(7), PARTY)
    if group in (0x0D, 0x13) and 3 not in roster:
        roster[rng.randrange(PARTY)] = 3
    if group == 0x1B and 6 not in roster:
        roster[rng.randrange(PARTY)] = 6
    chooser = rng.randrange(PARTY)
    fallen = 0
    if group in (0, 3):
        fallen = rng.choice([seat for seat in range(PARTY) if seat != chooser])
        fallen = 1 << fallen if group == 3 or rng.random() < 0.5 else 0
    present = 7 | rng.randrange(1, 256) << PARTY
    feet = [(rng.randrange(24, 232), rng.randrange(48, 208)) for _ in range(UNITS)]
    return {
        "roster": roster,
        "chooser": chooser,
        "present": present,
        "fallen": fallen,
        "feet": feet,
        "presses": [rng.choice((RIGHT, LEFT, DOWN, UP)) for _ in range(PRESSES)],
    }


def look(cpu: Leaf) -> tuple[int, int]:
    lit = [cpu.read(0xA62D + place, 8) for place in range(UNITS)]
    if cpu.read(0x9613, 8) & 0x80:
        return NONE, 0
    return lit[0], sum(1 << seat for seat in set(lit) if seat < UNITS)


def original(group: int, setup: dict) -> list[tuple[int, int]]:
    """The cursor's seat and the lit seats on opening and after each press."""
    cpu = Leaf()
    for seat in range(UNITS):
        down = setup["fallen"] >> seat & 1
        cpu.write(0x96F5 + seat, setup["present"] >> seat & 1, 8)
        cpu.write(0xA0A8 + seat, down, 8)
        cpu.write(0x5E4A + seat * 0x80, 0x80 if down else 0, 8)
        cpu.write(0x1D0C + seat, setup["feet"][seat][0], 8)
        cpu.write(0x1D23 + seat, setup["feet"][seat][1], 8)
    for seat, member in enumerate(setup["roster"]):
        cpu.write(0x2980 + seat, member, 8)
    cpu.write(0x95D5, setup["chooser"], 8)
    cpu.write(0x960D, group, 8)
    cpu.write(0x9609, 1, 8)
    cpu.write(0xA86B, 1, 8)
    cpu.run(BUILD_LIST)
    seen = [look(cpu)]
    for press in setup["presses"]:
        for pad in (press, 0):
            cpu.write(0xEE, 0, 8)
            cpu.write(0xEF, pad, 8)
            cpu.run(READ_PAD, PAD_READ)
        seen.append(look(cpu))
    return seen


def row(tech: int, setup: dict, seen: list[tuple[int, int]]) -> str:
    def braces(values) -> str:
        return "{" + ", ".join(str(value) for value in values) + "}"

    fields = [
        str(tech),
        str(setup["chooser"]),
        braces(setup["roster"]),
        f"0x{setup['present']:03X}",
        f"0x{setup['fallen']:X}",
        braces(x for x, _ in setup["feet"]),
        braces(y for _, y in setup["feet"]),
        braces(setup["presses"]),
        braces(cursor for cursor, _ in seen),
        braces(f"0x{lit:03X}" for _, lit in seen),
    ]
    return "    {" + ", ".join(fields) + "},"


def main() -> None:
    rng = random.Random(0x1F79)
    rows = []
    for group, tech in sorted(group_techs().items()):
        for _ in range(ARENAS_PER_GROUP):
            setup = arena(rng, group)
            rows.append(row(0 if group == ATTACK_GROUP else tech, setup, original(group, setup)))
    lines = [
        "/* Written by tools/checks/battle_aim_fixtures.py from C1/1F79 and C1/1561.",
        "   Tech 0 is the plain attack. Presses: 1 Right, 2 Left, 4 Down, 8 Up. */",
        "/* clang-format off */",
        f"enum {{ AIM_PRESSES = {PRESSES} }};",
        "static const struct AimFixture {",
        "    uint8_t tech, chooser, roster[3];",
        "    uint16_t present, fallen;",
        "    uint8_t x[BATTLE_UNITS], y[BATTLE_UNITS], presses[AIM_PRESSES];",
        "    uint8_t cursor[AIM_PRESSES + 1];",
        "    uint16_t lit[AIM_PRESSES + 1];",
        "} aim_fixtures[] = {",
        *rows,
        "};",
        "/* clang-format on */",
    ]
    OUT.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(f"{len(rows)} arenas written to {OUT.name}")


if __name__ == "__main__":
    main()
