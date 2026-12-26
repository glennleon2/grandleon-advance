"""Compare compiled ARM boss AI decisions with executed original ROM routines.

Fixtures vary source HP thresholds, stat phases, countdowns, party size and
formation presence. They test normal/reaction section selection and its first action;
they do not certify full encounter timing, target reduction or victory events.
"""

from __future__ import annotations

import argparse
from functools import cache
import hashlib
import json
from pathlib import Path
import struct

import toolpath  # noqa: F401
from arm_program import build_program
from boss_solver import BOSSES
from combat_inventory import inventory_enemy
from emulator_test import ROOT
from gba_oracle import GbaOracle
from snes_leaf import Leaf, ROM

BLOCK = 0x5E2D
BLOCK_BYTES = 0x80
FIXTURE_BYTES = 929


@cache
def enemy_inventory(enemy):
    return inventory_enemy(ROM, enemy)


def variants():
    result = [dict()]
    for key, values in (
        ("hp", (0, 1, 499, 500, 501, 592, 593, 999, 10000, 10001, 20000)),
        ("vigor", (0, 1, 2, 3, 4, 10, 14, 20, 49, 50, 61, 66, 99, 255)),
        ("defence", (0, 63, 64, 127, 192, 193, 255)),
        ("turn", (0, 1, 2, 3, 4, 5, 10, 255)),
        ("companion", (0x0F, 0xB4, 0xCB, 0xCF, 0xD2, 0xD3)),
        ("party_ailments", (2,)),
        ("weapon", (0x3D, 0x42)),
        ("distance", (16, 32, 48)),
        ("pcs", (1, 2)),
        ("seed", (1, 9, 37, 74, 127, 255)),
    ):
        result.extend({key: value} for value in values)
    return result


def phase_variants(enemy):
    """Exercise operands present in this ROM program, including its companions."""
    result = []
    for section in enemy_inventory(enemy)["sections"]:
        for condition in section["conditions"]:
            op = condition["op"]
            a, b, c = condition["args"]
            if op == 4 and b != enemy:
                result.extend(dict(companion=b, hp=hp) for hp in (1, 1000, 20000))
            elif op == 5:
                result.extend(
                    dict(formation=(enemy,) * count, hp=hp)
                    for count in (2, 3)
                    for hp in (1, 1000, 20000)
                )
            elif op in (9, 10, 11) and a == 3:
                result.extend(
                    dict(stat_bytes=((b, value),), hp=20000)
                    for value in sorted({max(0, c - 1), c, min(255, c + 1)})
                )
            elif op in (9, 11) and a == 0x17 and b == 0x3E:
                result.extend(
                    dict(companion=companion, ally_defence=value)
                    for companion in (0xBC, 0xE7)
                    for value in sorted({max(0, c - 1), c, min(255, c + 1)})
                )
            elif op == 0x18 and b == 3:
                result.extend(
                    dict(stat_bytes=((c, value),), hp=20000)
                    for value in sorted({max(0, a - 1), a, min(255, a + 1)})
                )
            elif op == 0x10:
                result.extend(
                    dict(position=position)
                    for position in ((64, 64), (176, 64), (64, 128), (176, 128))
                )
            elif op == 0x12:
                result.append(dict(counter=1, **{"class": 0x50 if a else 0x40}, action=b))
    return result


def source_fixture(enemy, variant):
    cpu = Leaf()
    ids = [0, 1, 2, enemy] + [255] * 7
    pcs = variant.get("pcs", 3)
    for seat in range(pcs, 3):
        ids[seat] = 255
    if "companion" in variant:
        ids[4] = variant["companion"]
    if "formation" in variant:
        companions = list(variant["formation"])
        companions.remove(enemy)
        ids[4 : 4 + min(len(companions), 7)] = companions[:7]
    cpu.mem[0xAEFF:0xAF0A] = bytes(ids)
    # C1:809B-C2 builds this list from AF0D's enemy-local indices, not
    # the battle seats offset by three. C1:9850 reduces ally requests with it.
    scheduled = [slot for slot, identity in enumerate(ids[3:]) if identity != 255]
    cpu.mem[0xB23A:0xB242] = bytes(scheduled + [255] * (8 - len(scheduled)))
    cpu.write(0xAEC6, 8, 8)
    cpu.write(0xAEC7, pcs + 8, 8)
    cpu.write(0xAEC8, 0, 8)
    cpu.write(0xB252, 0, 8)
    cpu.write(0xB18B, 3, 8)
    cpu.write(0x9873, 3, 8)
    cpu.write(0xB26B, 255, 8)
    cpu.write(0xB320, variant.get("turn", 0), 8)
    cpu.write(0xB19E, variant.get("class", 0x40), 8)
    cpu.write(0xB19F, variant.get("action", 0), 8)
    cpu.write(0xB1A0, variant.get("element", 0), 8)
    cpu.write(0x26, variant.get("seed", 0), 8)
    positions = [(176, 111), (176, 135), (160, 167), (64, 103)]
    if "position" in variant:
        positions[3] = variant["position"]
    if "distance" in variant:
        positions[0] = (64 + variant["distance"], 103)
    positions += [(88 + (seat - 4) * 16, 135) for seat in range(4, 11)]
    for seat, identity in enumerate(ids):
        base = BLOCK + seat * BLOCK_BYTES
        cpu.write(base, identity, 8)
        hp = (1000 if seat >= 3 else 500) if identity != 255 else 0
        if seat >= 4 and identity != 255:
            hp = variant.get("ally_hp", hp)
        cpu.write(base + 3, hp)
        cpu.write(base + 5, hp)
        cpu.write(base + 0x37, 20, 8)
        cpu.write(base + 0x3E, variant.get("ally_defence", 128) if seat >= 4 else 128, 8)
        if seat < 3:
            cpu.write(base + 0x1E, variant.get("party_ailments", 0), 8)
        cpu.write(0x1D0C + seat, positions[seat][0], 8)
        cpu.write(0x1D23 + seat, positions[seat][1], 8)
        # C1:2A43 reads the live mask and the refreshed position shadows.
        cpu.write(0x96F5 + seat, int(identity != 255), 8)
        cpu.write(0xA039 + seat, positions[seat][0], 8)
        cpu.write(0xA050 + seat, positions[seat][1], 8)
    base = BLOCK + 3 * BLOCK_BYTES
    if "max_hp" in variant:
        cpu.write(base + 5, variant["max_hp"])
    if "weapon" in variant:
        cpu.write(BLOCK + 0x29, variant["weapon"], 8)
    for key, offset, width in (("hp", 3, 16), ("vigor", 0x37, 8), ("defence", 0x3E, 8)):
        if key in variant:
            cpu.write(base + offset, variant[key], width)
    for offset, value in variant.get("stat_bytes", ()):
        cpu.write(base + offset, value, 8)
    blocks = b"".join(
        cpu.mem[BLOCK + seat * BLOCK_BYTES : BLOCK + seat * BLOCK_BYTES + 80] for seat in range(11)
    )
    seed = cpu.read(0x26, 8)
    cpu.a = enemy
    counter = variant.get("counter", 0)
    dying = variant.get("dying", 0)
    saved_actions = saved_cursor = 0
    committed = []

    def observe(state):
        if state.pc == 0x8CE0:
            pointer = state.read(0xB273) if state.a & 255 < 128 else 0xFFFF
            committed.append((pointer, state.read(0x26, 8)))
        elif state.pc == 0x9944:
            committed.append((state.read(0xB1D2), state.read(0x26, 8)))

    if counter:
        cpu.run(0xB488)
        pointer = cpu.read(0xB1D2)
        cpu.write(0xB1D0, pointer)
        cpu.write(0xB2C0, 1, 8)
        cpu.write(0xAEB3, dying, 8)
        if ROM[0xC0000 + pointer] != 255 and (not dying or ROM[0xC0000 + pointer] == 0x20):
            cpu.run(0x871D, (0x8771, 0x87FE), observe=observe)
    else:
        cpu.run(0xAFD2, 0x8CE0)
        if variant.get("resume"):
            saved_actions = cpu.read(0xB273)
            section = next(
                section
                for section in enemy_inventory(enemy)["sections"]
                if section["mode"] == "normal"
                and section["actions"][0]["rom_offset"] & 65535 == saved_actions
            )
            actions = section["actions"]
            last = actions[-1]
            length = 1 if last["op"] == 4 else ROM[0x3DBA4A + last["op"]]
            cursors = [action["rom_offset"] & 65535 for action in actions]
            cursors.append((last["rom_offset"] + length) & 65535)
            saved_cursor = cursors[variant["resume"]]
            cpu.write(0xB1D4, saved_cursor)
            # Restore C1:B08F's cleanup, beyond the first-action stop point.
            cpu.write(0xB263, 0, 8)
            cpu.write(0x26, seed, 8)
            cpu.a = enemy
            cpu.run(0xAFD2, 0x8CE0)
    selected = cpu.read(0xB1D2) if cpu.pc == 0x8CE0 else 0xFFFF
    if selected != 0xFFFF and ROM[0xC0000 + selected] == 4:
        cpu.run(0x98C5, 0x9944)
        selected = cpu.read(0xB1D2)
    expected_rng = cpu.read(0x26, 8)
    if committed:
        if cpu.pc == 0x8771:
            selected, expected_rng = committed[-1]
        else:
            selected = 0xFFFF
    record = (
        blocks
        + bytes(ids)
        + bytes(v for pair in positions for v in pair)
        + bytes([enemy, seed, variant.get("turn", 0), pcs, expected_rng, variant.get("element", 0)])
        + selected.to_bytes(2, "little")
        + bytes([counter, dying, variant.get("class", 0x40), variant.get("action", 0)])
        + saved_actions.to_bytes(2, "little")
        + saved_cursor.to_bytes(2, "little")
    )
    if len(record) != FIXTURE_BYTES:
        raise AssertionError(len(record))
    return record, dict(enemy=enemy, variant=variant, selected=f"{selected:04X}", rng=expected_rng)


HARNESS = r"""
#include <stdint.h>
#include "battle_ai.h"
#include "battle_data.h"

enum { FIXTURE_BYTES = 929, FIXTURE_COUNT = @COUNT@ };
extern const uint8_t fixtures[];
static CtBattleStats stats[11];
static unsigned party_count;
static unsigned nearest_ally;
static unsigned farthest_ally;

static const CtBattleStats *host_stats(void *context, unsigned seat)
{
    (void)context;
    return seat < 11 ? stats + seat : 0;
}

static int host_target(void *context, unsigned selector)
{
    CtBattleRng *rng = context;
    if (selector >= 0x27 && selector <= 0x2E) {
        return (int)(selector - 0x24);
    }
    if (selector >= 0x30 && selector <= 0x36) {
        return (int)(selector - 0x30);
    }
    if (selector == 0x17) {
        return (int)nearest_ally;
    }
    if (selector == 0x18) {
        return (int)farthest_ally;
    }
    if (selector == 5) {
        unsigned attempt;
        for (attempt = 0; attempt < 256; ++attempt) {
            unsigned roll = battle_math_random(rng, 99, 0);
            unsigned seat = roll < 33 ? 0 : roll < 66 ? 1 : 2;
            if (seat < party_count) {
                return (int)seat;
            }
        }
        return 255;
    }
    return selector == 4 ? 0 : 255;
}

static unsigned word(const uint8_t *data)
{
    return data[0] | (unsigned)data[1] << 8;
}

static void project_stats(const uint8_t *data, CtBattleStats *state)
{
    unsigned offset;
    uint8_t *bytes = (uint8_t *)state;
    for (offset = 0; offset < sizeof(*state); ++offset) {
        bytes[offset] = 0;
    }
    for (offset = 0; offset < 80; ++offset) {
        uint8_t *destination = battle_stat_byte(state, offset);
        if (destination) {
            *destination = data[offset];
        }
    }
    state->hp = word(data + 3);
    state->max_hp = word(data + 5);
    state->mp = word(data + 7);
    state->max_mp = word(data + 9);
}

void test(void);
void test(void)
{
    volatile uint32_t *out = (void *)0x02000000;
    unsigned index;
    out[0] = 0;
    out[1] = 0;
    for (index = 0; index < FIXTURE_COUNT; ++index) {
        out[3] = index;
        const uint8_t *data = fixtures + index * FIXTURE_BYTES;
        const uint8_t *ids = data + 880;
        const uint8_t *meta = data + 913;
        CtBattleAi state;
        uint16_t enemy_ids[8];
        CtBattleRng rng = {ct_battle_rng, meta[1], 0};
        CtBattleAiHost host = {&rng, host_stats, host_target, 0};
        unsigned seat, enemies = 0, expected = word(meta + 6), actual;
        unsigned near_pc = UINT32_MAX, near_enemy = UINT32_MAX, far_enemy = 0;
        unsigned near_enemy_id = 255, far_enemy_id = 255;
        int result;
        party_count = meta[3];
        nearest_ally = 255;
        farthest_ally = 255;
        for (seat = 0; seat < 11; ++seat) {
            project_stats(data + seat * 80, stats + seat);
            if (ids[seat] != 255) {
                host.living |= 1u << seat;
                if (seat >= 3) {
                    ++enemies;
                }
            }
        }
        ct_battle_ai_init(&state, meta[0]);
        state.actions = word(meta + 12);
        state.pc = word(meta + 14);
        ct_battle_ai_context(&state, &rng, meta[3], 0, 0, 0, enemies, 0);
        for (seat = 0; seat < 8; ++seat) {
            enemy_ids[seat] = ids[seat + 3];
        }
        ct_battle_ai_roster(&state, enemy_ids);
        ct_battle_ai_self(&state, stats + 3, 0);
        state.turn_count = meta[2];
        ct_battle_ai_reaction(&state, meta[10], meta[11]);
        ct_battle_ai_element(&state, meta[5]);
        for (seat = 0; seat < 11; ++seat) {
            if (ids[seat] != 255 && seat != 3) {
                const uint8_t *feet = data + 891;
                int dx = feet[seat * 2] - feet[6];
                int dy = feet[seat * 2 + 1] - feet[7];
                unsigned distance = (unsigned)(dx * dx + dy * dy);
                if (seat < 3 && distance < near_pc) {
                    near_pc = distance;
                }
                if (seat >= 3 && distance <= near_enemy) {
                    near_enemy = distance;
                    near_enemy_id = ids[seat];
                    nearest_ally = seat;
                }
                if (seat >= 3 && distance >= far_enemy) {
                    far_enemy = distance;
                    far_enemy_id = ids[seat];
                    farthest_ally = seat;
                }
            }
        }
        ct_battle_ai_set_distance(&state, near_pc);
        ct_battle_ai_spatial(&state, data[897], data[898], (uint8_t)near_enemy_id,
                            (uint8_t)far_enemy_id, near_enemy);
        {
            const uint8_t *feet = data + 891;
            int dx = feet[0] - feet[6];
            int dy = feet[1] - feet[7];
            state.reaction_distance_sq = (unsigned)(dx * dx + dy * dy);
        }
        state.dying = meta[9];
        result = ct_battle_ai_next_host(&state, meta[8], &host);
        actual = result > 0 ? (meta[8] ? state.counter_pc : state.pc)
                             - ct_battle_ai_action_lengths[state.op] : 0xFFFF;
        if (result < 0 || actual != expected || rng.index != meta[4]) {
            unsigned failure = out[1]++;
            if (failure < 128) {
                out[4 + failure * 5] = index;
                out[5 + failure * 5] = expected;
                out[6 + failure * 5] = actual;
                out[7 + failure * 5] = state.op;
                out[8 + failure * 5] = rng.index | (uint32_t)meta[4] << 8;
            }
        }
    }
    out[2] = FIXTURE_COUNT;
    out[0] = 0x600D600D;
    for (;;) {
    }
}
"""


def build(out, records):
    payload = b"".join(records)
    (out / "fixtures.bin").write_bytes(payload)
    (out / "data.s").write_text(
        '.section .rodata\n.global fixtures\nfixtures:\n.incbin "'
        + (out / "fixtures.bin").as_posix()
        + '"\n'
    )
    (out / "test.c").write_text(HARNESS.replace("@COUNT@", str(len(records))))
    arrays = [
        ("ct_battle_bank_cc", ROM[0xC0000:0xD0000]),
        ("ct_battle_rng", ROM[0x3DBA61:0x3DBB61]),
        ("ct_battle_ai_action_lengths", ROM[0x3DBA4A:0x3DBA61]),
    ]
    (out / "rom.c").write_text(
        "#include <stdint.h>\n"
        + "\n".join(
            f"const uint8_t {name}[{len(data)}]={{" + ",".join(map(str, data)) + "};"
            for name, data in arrays
        )
    )
    rom = build_program(
        out,
        [
            out / "data.s",
            out / "test.c",
            out / "rom.c",
            "src/battle/battle_ai.c",
            "src/battle/battle_math.c",
        ],
        warnings=(
            "-Wall",
            "-Wextra",
            "-Werror",
            "-Wshadow",
            "-Wmissing-prototypes",
        ),
    )
    return rom


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "build/boss-ai-phase-test")
    parser.add_argument("--enemies", help="Comma-separated original enemy ids")
    parser.add_argument("--normal-only", action="store_true")
    parser.add_argument("--counter-only", action="store_true")
    parser.add_argument("--formation-boundaries", action="store_true")
    parser.add_argument(
        "--formation-only",
        action="store_true",
        help="Restrict fixtures to recorded encounter formations",
    )
    parser.add_argument(
        "--resume-boundaries",
        action="store_true",
        help="Also compare saved normal-action cursors and list restart",
    )
    args = parser.parse_args()
    if args.formation_only and not args.formation_boundaries:
        parser.error("--formation-only requires --formation-boundaries")
    if args.normal_only and args.counter_only:
        parser.error("Choose one section mode")
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    records, cases = [], []
    solutions = json.loads((ROOT / "data/boss_solutions.json").read_text())
    enemies = sorted(
        {enemy for name, ids in BOSSES.items() if "Magus" not in name for enemy in ids}
    )
    if args.enemies:
        enemies = [int(value, 0) for value in args.enemies.split(",")]
    for enemy in enemies:
        phase_operands = phase_variants(enemy)
        normal = variants() + [variant for variant in phase_operands if not variant.get("counter")]
        formations = set()
        if args.formation_boundaries:
            formations = {
                tuple(row["enemies"])
                for row in solutions.values()
                if enemy in row.get("enemies", [])
            }
            if enemy == 0x95:
                formations.add((0x95, 0x95))
            if enemy == 0xCF:
                formations.add((0xD4, 0xCF, 0xCF))
            if enemy == 0xF8:
                formations.update((0xF8,) * count for count in range(1, 7))
            if enemy == 0xF7:
                formations = {(0xF6,) + (0xF7,) * 5}
            for formation in sorted(formations):
                normal += [
                    dict(variant, formation=formation)
                    for variant in variants() + [v for v in phase_operands if not v.get("counter")]
                ]
                normal += [
                    dict(formation=formation, vigor=vigor, hp=hp, pcs=pcs)
                    for vigor in (0, 1, 2, 3, 4, 10, 99)
                    for hp in (1, 1000)
                    for pcs in (1, 2, 3)
                ]
                normal.append(dict(formation=formation, party_ailments=2))
        counters = [dict(variant, counter=1) for variant in normal]
        counters += [variant for variant in phase_operands if variant.get("counter")]
        counters += [
            dict(counter=1, element=element, **{"class": cls}, action=action)
            for element in (0, 4, 0x10, 0x20, 0x40, 0x80, 0xFF)
            for cls in (0, 0x40, 0x50, 0x80, 0x90)
            for action in (0, 1, 2, 6, 0x3D, 0x42)
        ]
        counters += [
            dict(counter=1, **{"class": cls}, action=action, vigor=vigor)
            for cls in (0x40, 0x50)
            for action in (0, 0xAD)
            for vigor in (1, 99)
        ]
        counters += [dict(counter=1, **{"class": 0x50}, weapon=weapon) for weapon in (0x3D, 0x42)]
        counters.append(dict(counter=1, **{"class": 0x50}, vigor=1, element=0x80))
        counters.append(dict(counter=1, **{"class": 0x50}, hp=20000, max_hp=30000))
        if enemy == 0xD4:
            # The scene's two identical Bits are collapsed by the solver's ID set.
            counters.append(dict(counter=1, formation=(0xD4, 0xCF, 0xCF)))
        if args.formation_boundaries:
            for formation in sorted(formations):
                counters += [
                    dict(
                        counter=1,
                        formation=formation,
                        **{"class": cls},
                        action=action,
                        element=element,
                    )
                    for cls in (0, 0x40, 0x50, 0x80, 0x90)
                    for action in (0, 2, 0x19)
                    for element in (0, 0x80)
                ]
                counters += [
                    dict(
                        counter=1, formation=formation, **{"class": cls}, action=action, vigor=vigor
                    )
                    for cls in (0x40, 0x50)
                    for action in (2, 0x19)
                    for vigor in (0, 1, 10, 20, 99)
                ]
        probe = Leaf()
        probe.a = enemy
        probe.run(0xB488)
        if ROM[0xC0000 + probe.read(0xB1D2)] == 0x20:
            counters.append(dict(counter=1, dying=1))
            counters.append(dict(counter=1, dying=1, companion=0xB4))
        counters += [
            dict(counter=1, dying=dying, companion=0xB4, pcs=pcs, seed=seed)
            for dying in (0, 1)
            for pcs in (1, 2, 3)
            for seed in (1, 9, 74)
            if enemy in (0xB3, 0xDE)
        ]
        selected_variants = ([] if args.counter_only else normal) + (
            [] if args.normal_only else counters
        )
        if args.formation_only:
            normal = [
                variant for variant in normal if tuple(variant.get("formation", ())) in formations
            ]
            selected_variants = [
                variant
                for variant in selected_variants
                if tuple(variant.get("formation", ())) in formations
            ]
        if args.resume_boundaries and not args.counter_only:
            resumed = []
            for variant in normal:
                _, first = source_fixture(enemy, variant)
                selected = int(first["selected"], 16)
                if selected == 0xFFFF:
                    continue
                section = next(
                    section
                    for section in enemy_inventory(enemy)["sections"]
                    if section["mode"] == "normal"
                    and any(
                        action["rom_offset"] & 65535 == selected for action in section["actions"]
                    )
                )
                resumed += [
                    dict(variant, resume=index) for index in range(1, len(section["actions"]) + 1)
                ]
            selected_variants += resumed
        for variant in selected_variants:
            record, case = source_fixture(enemy, variant)
            records.append(record)
            cases.append(case)
    if not records:
        parser.error("No fixtures match the selected enemy and formation scope")
    (out / "cases.json").write_text(json.dumps(cases, indent=2) + "\n")
    failures = []
    cartridges = []
    failure_count = fixture_count = 0
    # Keep each standalone test image within the physical cartridge limit.
    for start in range(0, len(records), 30000):
        chunk = out if len(records) <= 30000 else out / f"chunk-{start // 30000:02d}"
        chunk.mkdir(parents=True, exist_ok=True)
        rom = build(chunk, records[start : start + 30000])
        with GbaOracle(rom) as oracle:
            for _ in range(30000):
                oracle._run_one()
                if int.from_bytes(oracle.read(0x02000000, 4), "little") == 0x600D600D:
                    break
            else:
                raise TimeoutError(
                    "ARM phase comparison did not complete: " + oracle.read(0x02000000, 16).hex()
                )
            words = struct.unpack("<644I", oracle.read(0x02000000, 644 * 4))
        failure_count += words[1]
        fixture_count += words[2]
        cartridges.append(
            dict(
                fixtures=words[2],
                sha256=hashlib.sha256(rom.read_bytes()).hexdigest(),
                fixture_sha256=hashlib.sha256((chunk / "fixtures.bin").read_bytes()).hexdigest(),
                harness_sha256=hashlib.sha256((chunk / "test.c").read_bytes()).hexdigest(),
            )
        )
        for index in range(min(words[1], 128 - len(failures))):
            row, expected, actual, op, rng = words[4 + index * 5 : 9 + index * 5]
            failures.append(
                dict(
                    case=cases[start + row],
                    expected=expected,
                    actual=actual,
                    op=op,
                    rng=rng & 255,
                    expected_rng=rng >> 8,
                )
            )
    report = dict(
        fixtures=fixture_count,
        failures=failure_count,
        first_failures=failures,
        cartridges=cartridges,
        source_rom_sha256=hashlib.sha256(ROM).hexdigest(),
        native_source_sha256={
            name: hashlib.sha256((ROOT / name).read_bytes()).hexdigest()
            for name in ("src/battle/battle_ai.c", "src/battle/battle_math.c")
        },
        scope="Normal/reaction section selection, first action and RNG; synthetic phase operands",
    )
    selected = {(case["enemy"], int(case["selected"], 16)) for case in cases}
    sections = [
        (enemy, section)
        for enemy in enemies
        for section in enemy_inventory(enemy)["sections"]
        if (not args.normal_only or section["mode"] == "normal")
        and (not args.counter_only or section["mode"] == "counter")
    ]
    report["section_coverage"] = dict(
        total=len(sections),
        selected=sum(
            any((enemy, action["rom_offset"] & 65535) in selected for action in section["actions"])
            for enemy, section in sections
        ),
    )
    (out / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(
            dict(fixtures=fixture_count, failures=failure_count, first_failures=failures[:5])
        )
    )
    return int(bool(failure_count))


if __name__ == "__main__":
    raise SystemExit(main())
