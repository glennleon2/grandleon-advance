"""Record every enemy tech on the SNES, for tools/checks/enemy_tech_diff.py.

The SNES oracle has no save at most enemies, so each tech is captured in the
Blue Imp ambush (docs/color-tint.md, "Ozzie, Flea and Slash against the
SNES"): in the canyon state the imps cast enemy tech 7, and an in-memory
patch of its CD:5526 record (script and effect program) and its CC:6FCA
record (effect) and its CC:86C9 target group and area with another tech's
makes that cast run the other tech whole. Per action
it keeps the record bytes, the 16 script track cursors, the feet and the
sound requests, in the format of tools/checks/snes_tech_sweep.py.

    python tools/checks/snes_enemy_tech_lab.py [--techs 0-255] [--out build/re/snes-enemy-tech-lab.json]
"""

from __future__ import annotations

import argparse
import ctypes as C
import json
from pathlib import Path

import toolpath  # noqa: F401
from roms import snes_rom
import snes_movie
from snes_tech_sweep import track_cursors
from snes_oracle import SnesOracle

ROOT = Path(__file__).resolve().parents[2]
STATE = ROOT / "build/oracle/canyon-entry-31394.state"  # before the Blue Imp ambush
ROM = snes_rom()
ENEMY_TECH_RECORDS, RECORD_BYTES = 0x0D5526, 7  # CD:5526, HiROM file offset
ENEMY_TECH_ACTIONS, ACTION_BYTES = 0x0C6FCA, 11  # CC:6FCA: targets and effect
ENEMY_TECH_TARGETS, TARGET_BYTES = 0x0C86C9, 2  # CC:86C9: target group and area
IMP_TECH = 7
WALK_FRAMES, SEARCH_FRAMES, ACTION_FRAME_LIMIT = 300, 4000, 3000
FIRST_ENEMY_SEAT = 3
# The battle lab's capture frames after an action opens (tools/checks/battle_lab_test.py).
CAPTURE_FRAMES = (24, 64, 128, 192, 256, 384)
ENEMY_GAUGES, HELD_GAUGE = 0xAFAE, 200


def run_fixture_frames(oracle: SnesOracle, frames: int, keys=(), caster_seat: int | None = None):
    """Select a physical enemy seat through its gauge before dispatch."""
    if caster_seat is None:
        return oracle.run(frames, keys)
    result = None
    for _ in range(frames):
        ram = oracle.wram()
        if ram[0x117] & 1 and not ram[0xA013]:
            gauges = [HELD_GAUGE] * 3
            gauges[caster_seat - FIRST_ENEMY_SEAT] = 0
            memory = oracle.lib.retro_get_memory_data(2)
            C.memmove(memory + ENEMY_GAUGES, bytes(gauges), len(gauges))
        result = oracle.run(1, keys)
    return result


def record_tech(
    rom: bytes,
    tech: int,
    shots: Path | None = None,
    lab_positions: bool = False,
    state_trace: bool = False,
    co_actors: list[int] | None = None,
    caster_seat: int | None = None,
) -> dict | None:
    patches = [
        (base + IMP_TECH * size, rom[base + tech * size :][:size])
        for base, size in (
            (ENEMY_TECH_RECORDS, RECORD_BYTES),
            (ENEMY_TECH_ACTIONS, ACTION_BYTES),
            (ENEMY_TECH_TARGETS, TARGET_BYTES),
        )
    ]
    patches += snes_movie.sound_trace_patches(ROM)
    oracle = SnesOracle(ROM, patches=patches)
    try:
        oracle.load(STATE)
        # The state was saved without the log: its count word holds whatever was there.
        log = snes_movie.WRAM_SOUND_LOG
        C.memmove(oracle.lib.retro_get_memory_data(log.memory) + log.offset(log.log), bytes(2), 2)
        _, since = snes_movie.sound_requests(oracle, 0x10000)
        run_fixture_frames(oracle, WALK_FRAMES, ("LEFT",), caster_seat)
        current = None
        previous = oracle.wram()
        for _ in range(SEARCH_FRAMES + ACTION_FRAME_LIMIT):
            run_fixture_frames(oracle, 1, caster_seat=caster_seat)
            ram = oracle.wram()
            sounds, since = snes_movie.sound_requests(oracle, since)
            if current is None:
                if (
                    ram[0xA013]
                    and ram[0xAE91] >= FIRST_ENEMY_SEAT
                    and ram[0xAE92] == 2
                    and ram[0xAE93] == IMP_TECH
                ):
                    current = dict(
                        tech=tech,
                        open=oracle.frame,
                        actor=ram[0xAE91],
                        record=ram[0xAE80:0xAED0].hex(),
                        trace=[],
                    )
                    if caster_seat is not None:
                        if current["actor"] != caster_seat:
                            raise AssertionError("Gauge fixture selected a different caster seat")
                        current["matched_caster_seat"] = caster_seat
                    if lab_positions:
                        current["stats"] = [
                            ram[0x5E2D + seat * 0x80 : 0x5E7D + seat * 0x80].hex()
                            for seat in range(11)
                        ]
                        current["rng_before"] = previous[0x26]
                        current["critical_rng_before"] = previous[0xB3E6]
                        current["rng_after"] = ram[0x26]
                        current["critical_rng_after"] = ram[0xB3E6]
                        targets = list(ram[0xAECC : 0xAECC + ram[0xAECB]])
                        if targets != [0]:
                            raise AssertionError(f"Matched fixture requires Crono alone: {targets}")
                        actor = ram[0xAE91]
                        others = [seat for seat in (3, 4, 5) if seat != actor]
                        positions = {
                            0: (176, 111),
                            actor: (64, 103),
                            others[0]: (88, 135),
                            others[1]: (112, 167),
                        }
                        memory = oracle.lib.retro_get_memory_data(2)
                        for seat, (x, y) in positions.items():
                            C.memmove(memory + 0x1D0C + seat, bytes([x]), 1)
                            C.memmove(memory + 0x1D23 + seat, bytes([y]), 1)
                            C.memmove(memory + 0x96DB + seat, bytes([2 if seat == 0 else 1]), 1)
                            C.memmove(memory + 0xA5AA + seat, bytes([0]), 1)
                            C.memmove(memory + 0xA34A + seat, bytes([0]), 1)
                        # CC:F156 saves the actor's return point separately
                        # from its current feet. Both describe this fixture.
                        C.memmove(memory + 0x99AF, bytes([64]), 1)
                        C.memmove(memory + 0x99B2, bytes([103]), 1)
                        if co_actors is not None:
                            if set(co_actors) != set(others):
                                raise AssertionError(
                                    f"Co-actors must be the other two imps: {others}"
                                )
                            C.memmove(memory + 0xA015, bytes(co_actors), 2)
                            current["matched_co_actors"] = co_actors
                        current["matched_positions"] = positions
                        current["matched_actor_home"] = [64, 103]
                        current["matched_facing"] = {
                            seat: 2 if seat == 0 else 1 for seat in positions
                        }
                        current["matched_heads"] = 0
                        current["matched_targets"] = targets
                        ram = oracle.wram()
                        current["roles"] = list(ram[0xA014:0xA018])
                else:
                    previous = ram
                    continue
            if shots and oracle.frame - current["open"] in CAPTURE_FRAMES:
                oracle.screenshot(shots / f"t{tech:03d}-{oracle.frame - current['open']:04d}.png")
            if state_trace:
                current.setdefault("script_state", []).append(
                    dict(
                        live=list(ram[0x5DAC:0x5DBC]),
                        roles=list(ram[0xA014:0xA020]),
                        store=list(ram[0x5D80:0x5DC0]),
                        show=ram[0xA3D1],
                        wram_007c=ram[0x7C],
                        cursor_x=list(ram[0x9708:0x9713]),
                        cursor_y=list(ram[0x9713:0x971E]),
                    )
                )
                current.setdefault("unit_offsets", []).append(
                    dict(x=list(ram[0xA4A4:0xA4AF]), y=list(ram[0xA4AF:0xA4BA]))
                )
                current.setdefault("program_slots", []).append(
                    [ram[0xCA32 + slot * 16 : 0xCA42 + slot * 16].hex() for slot in range(2)]
                )
                current.setdefault("unit_poses", []).append(
                    dict(
                        animation=list(ram[0xA10E:0xA124]),
                        mode=list(ram[0xA124:0xA12F]),
                        dwell=list(ram[0xA12F:0xA13A]),
                        cursor=list(ram[0xA13A:0xA145]),
                        hold=list(ram[0xA150:0xA15B]),
                        upload_gate=ram[0xA028],
                        publish_gate=ram[0xA012],
                        publish_cursor=ram[0xA21F],
                    )
                )
                current.setdefault("objects", []).append(
                    dict(
                        facing=list(ram[0xA230:0xA238]),
                        group=list(ram[0xA238:0xA240]),
                        x=list(ram[0xA240:0xA250]),
                        y=list(ram[0xA250:0xA260]),
                        base=list(ram[0xA220:0xA230]),
                        mode=list(ram[0xA1A8:0xA1B0]),
                        cursor=list(ram[0xA1B8:0xA1C0]),
                        dwell=list(ram[0xA1B0:0xA1B8]),
                    )
                )
            current["trace"].append(
                (
                    oracle.frame - current["open"],
                    track_cursors(ram),
                    [(ram[0x1D0C + i], ram[0x1D23 + i]) for i in range(11)],
                    [list(s) for s in sounds],
                )
            )
            if not ram[0xA013]:
                current["close"] = oracle.frame - current["open"]
                return current
            if oracle.frame - current["open"] >= ACTION_FRAME_LIMIT:
                current["stalled"] = True
                return current
        return None
    finally:
        oracle.close()


def parse_range(text: str) -> list[int]:
    out = []
    for part in text.split(","):
        first, _, last = part.partition("-")
        out += list(range(int(first, 0), int(last or first, 0) + 1))
    return out


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--techs", type=parse_range, default=list(range(256)))
    parser.add_argument("--out", type=Path, default=ROOT / "build/re/snes-enemy-tech-lab.json")
    parser.add_argument(
        "--shots", type=Path, help="save the screen at CAPTURE_FRAMES of each action here"
    )
    parser.add_argument(
        "--lab-positions",
        action="store_true",
        help="Match the lab caster and single-target feet before the script runs",
    )
    parser.add_argument(
        "--state-trace",
        action="store_true",
        help="Record per-frame object and combatant pose state",
    )
    parser.add_argument(
        "--co-actors",
        nargs=2,
        type=int,
        metavar=("FIRST", "SECOND"),
        help="Assign both other imps to the script co-actor roles in a matched fixture",
    )
    parser.add_argument(
        "--caster-seat",
        type=int,
        choices=(3, 4, 5),
        help="Select the physical caster slot through the enemy gauges before dispatch",
    )
    args = parser.parse_args()
    if args.co_actors is not None and not args.lab_positions:
        parser.error("--co-actors requires --lab-positions")
    if args.shots:
        args.shots.mkdir(parents=True, exist_ok=True)
    rom = ROM.read_bytes()
    actions, missing = [], []
    for tech in args.techs:
        action = record_tech(
            rom,
            tech,
            args.shots,
            args.lab_positions,
            args.state_trace,
            args.co_actors,
            args.caster_seat,
        )
        if action is None:
            missing.append(tech)
            print(f"tech {tech:3d}: no imp cast", flush=True)
            continue
        actions.append(action)
        print(
            f"tech {tech:3d}: actor {action['actor']} close {action.get('close')}"
            f"{' stalled' if action.get('stalled') else ''}",
            flush=True,
        )
        args.out.write_text(json.dumps(dict(state=str(STATE), actions=actions, missing=missing)))
    args.out.write_text(json.dumps(dict(state=str(STATE), actions=actions, missing=missing)))


if __name__ == "__main__":
    main()
