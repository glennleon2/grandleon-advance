"""The native attract demo's location sequence against the USA ROM's.

Boots the cartridge, lets the title idle out into the native demo and
logs, every refresh, the field location, the boot phase, 7F:0057, 7F:0062 and
any event fault. The original's sequence is logged the same way on the SNES
oracle from power-on (cached in build/attract-native/original.json). The
report lists both sequences of (location, 7F:0057, 7F:0062) changes, aligned
from the frame the demo bit is set, and where they first differ.

    python tools/checks/attract_native_route.py [--frames 12000] [--rom ...]
"""

import argparse
import json
import struct
from pathlib import Path

import toolpath  # noqa: F401
from arm_program import constants
from cartridge import GAME
from roms import snes_rom
from emulator_test import ROOT, emulator_lock, pass_health_warning, symbol
from gba_oracle import GbaOracle

OUT = ROOT / "build/attract-native"
ORIGINAL_FRAMES = 11600
ATTRACT_BIT_BYTE, DEMO_STEP = 0x57, 0x62
SEQUENCE_PHASES = (11, 12)  # BOOT_SEQUENCE, BOOT_STREAM


def world_offsets():
    return constants(
        "offsetof(WorldState,events)+offsetof(EventVm,global)",
        "offsetof(WorldState,events)+offsetof(EventVm,scene)",
        "offsetof(WorldState,events)+offsetof(EventVm,fault)",
    )


def changes(rows):
    """Keep the rows whose (location, 7F:0057, 7F:0062) differ from the last."""
    kept = []
    for row in rows:
        if not kept or kept[-1][1:4] != row[1:4]:
            kept.append(row)
    return kept


def original_sequence():
    cache = OUT / "original.json"
    if cache.exists():
        return json.loads(cache.read_text())
    from snes_oracle import SnesOracle

    oracle = SnesOracle(snes_rom())
    rows = []
    for frame in range(ORIGINAL_FRAMES):
        oracle.lib.retro_run()
        w = oracle.wram()
        rows.append(
            [
                frame,
                w[0x100] | w[0x101] << 8,
                w[0x10000 + ATTRACT_BIT_BYTE],
                w[0x10000 + DEMO_STEP],
                1,
            ]
        )
    rows = changes(rows)
    OUT.mkdir(parents=True, exist_ok=True)
    cache.write_text(json.dumps(rows))
    return rows


def native_sequence(rom, frames):
    sym = rom.with_suffix(".sym")
    global_at, scene_at, fault_at = world_offsets()
    rows = []
    with emulator_lock(wait_seconds=900), GbaOracle(rom=rom, directory=OUT / "oracle") as o:
        o.load_battery_save(b"\xff" * 32768)
        for _ in range(128):
            try:
                o.state()
                break
            except RuntimeError:
                o.run(1)
        pass_health_warning(o, sym)
        world, boot = symbol(sym, "g_world"), symbol(sym, "g_boot_debug")
        for frame in range(frames):
            o.run(1, 0)
            phase = struct.unpack("<2I", o.read(boot, 8))[1]
            flags = o.read(world + global_at, 0x100)
            scene = struct.unpack("<H", o.read(world + scene_at, 2))[0]
            fault = o.read(world + fault_at, 1)[0]
            if fault:
                rows.append([frame, scene, flags[ATTRACT_BIT_BYTE], flags[DEMO_STEP], phase, fault])
                break
            # A C3 sequence (the race) keeps its own state in the field's
            # memory until it returns; the original stays on its location.
            if phase not in SEQUENCE_PHASES and (scene, flags[DEMO_STEP]) != (0, 0):
                rows.append([frame, scene, flags[ATTRACT_BIT_BYTE], flags[DEMO_STEP], phase, fault])
    return [r for r in changes(rows)] + ([rows[-1]] if rows and rows[-1][5] else [])


def aligned(rows):
    start = next((r[0] for r in rows if r[1] == 433 and r[2] & 4), None)
    return [[r[0] - start] + r[1:] for r in rows if start is not None and r[0] >= start]


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--frames", type=int, default=12000)
    args = parser.parse_args()
    original = aligned(original_sequence())
    raw = native_sequence(args.rom, args.frames)
    (OUT / "native-raw.json").write_text(json.dumps(raw))
    native = aligned(raw)
    first = next((i for i, (a, b) in enumerate(zip(original, native)) if a[1:4] != b[1:4]), None)
    OUT.mkdir(parents=True, exist_ok=True)
    report = dict(
        original=original,
        native=native,
        matching_steps=first if first is not None else min(len(original), len(native)),
    )
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "report.json").write_text(json.dumps(report))
    for i in range(max(len(original), len(native))):
        a = original[i] if i < len(original) else None
        b = native[i] if i < len(native) else None
        print(f"{i:3}", "original", a, "native", b, "" if a and b and a[1:4] == b[1:4] else "<--")
    print("matching steps", report["matching_steps"], "of", len(original))


if __name__ == "__main__":
    main()
