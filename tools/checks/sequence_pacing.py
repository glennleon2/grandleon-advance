"""Refresh pacing of a C3 sequence on the cartridge, and the gate for native ports.

The sequence is requested from the bedroom checkpoint the way EventVm's FF
handler requests it (as tools/checks/sequence_route_test.py does). Every presented
picture while the sequence host or the recorded stream owns the screen is
counted with the number of refreshes it stayed up (g_present_debug's gap).
The first picture is left out: its gap covers the field-to-host change.
`holds` lists each late picture as (picture number, refreshes shown).

    python tools/checks/sequence_pacing.py 0x26              # measure and print
    python tools/checks/sequence_pacing.py 0x26 --record     # store as the recording's numbers
    python tools/checks/sequence_pacing.py 0x26 --check      # fail if worse than the recording

data/sequence-pacing.json holds, per selector, how to stage it (the song
the field plays when the event requests it), the recorded stream's numbers
and any allowance with its reason. A native sequence passes when it has no
more late pictures and no more repeated refreshes than the recording, plus
the allowance.
"""

import argparse
import ctypes
import json
import struct
import sys
from pathlib import Path

import toolpath  # noqa: F401
from cartridge import GAME
from checkpoints import load_catalog
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from sequence_route_test import special_active_offset

DATA = ROOT / "data/sequence-pacing.json"
BOOT_PLAY, BOOT_SEQUENCE, BOOT_STREAM = 5, 11, 12
HOST_PHASES = (BOOT_SEQUENCE, BOOT_STREAM)
SONG_REQUEST = 0xEF << 24 | 0x10 << 16 | 0xFF << 8  # | song: g_audio_debug[22]
SETTLE_FRAMES = 240


def load_data():
    return json.loads(DATA.read_text(encoding="utf-8"))


def open_checkpoint(o, ui, index):
    o.tick(8 | 4)
    o.tick(0)
    for _ in range(256):
        if ui()[2] == index:
            break
        o.tick(128)
        o.tick(0)
    o.tick(1)
    o.tick(0)
    if ui()[4] == 1:
        o.tick(2)
        o.tick(0)
    for _ in range(SETTLE_FRAMES):
        o.tick(0)


def write(o, address, data):
    mapping, offset = o._resolve(address)
    ctypes.memmove(mapping.pointer + offset, data, len(data))


def stage_song(o, sym, staging):
    """Play the field song the event has running, up to its marker, then settle."""
    if "song" not in staging:
        return
    write(
        o, symbol(sym, "g_audio_debug") + 22 * 4, struct.pack("<I", SONG_REQUEST | staging["song"])
    )
    port = symbol(sym, "sound_port2")
    for _ in range(3000):
        o.tick(0)
        if (o.read(port, 1)[0] & 15) >= staging.get("marker", 0):
            break
    else:
        raise AssertionError(
            f"song {staging['song']:#x} never reached marker {staging.get('marker', 0)}"
        )
    for _ in range(staging.get("settle", 0)):
        o.tick(0)


def measure(selector, rom, frames, staging):
    sym = rom.with_suffix(".sym")
    catalog = load_catalog()
    index = next(i for i, c in enumerate(catalog) if c["id"] == "bedroom")
    gaps, works, phases, holds = [], [], set(), []
    with (
        emulator_lock(wait_seconds=900),
        GbaOracle(rom=rom, directory=ROOT / "build/sequence-pacing") as o,
    ):
        o.load_battery_save(b"\xff" * 32768)
        ui_at, boot_at, world = (
            symbol(sym, n) for n in ("g_developer_debug", "g_boot_debug", "g_world")
        )
        costs, present = symbol(sym, "g_frame_costs"), symbol(sym, "g_present_debug")
        for _ in range(128):
            try:
                o.state()
                break
            except RuntimeError:
                o.run(1)
        open_checkpoint(o, lambda: struct.unpack("<8I", o.read(ui_at, 32)), index)
        stage_song(o, sym, staging)
        special, staged, scene = special_active_offset()
        write(o, world + staged, o.read(world + scene, 2))
        write(o, world + special, bytes((9, selector)))
        last_serial = struct.unpack("<I", o.read(present, 4))[0]
        started = first = False
        for _ in range(frames):
            o.run(1, 0)
            phase = struct.unpack("<2I", o.read(boot_at, 8))[1]
            serial, _, gap, _ = struct.unpack("<4I", o.read(present, 16))
            if phase in HOST_PHASES:
                started = True
                phases.add(phase)
            elif started:
                break
            if serial == last_serial:
                continue
            last_serial = serial
            if phase not in HOST_PHASES:
                continue
            if not first:
                first = True
                continue
            work, _, _, irq, _ = struct.unpack("<5I", o.read(costs + (serial & 31) * 20, 20))
            if gap > 1:
                holds.append((len(gaps) + 1, gap))
            gaps.append(gap)
            works.append(work + irq)
    if not gaps:
        raise AssertionError(f"sequence {selector:#04x} presented nothing")
    works.sort()
    return dict(
        phases=sorted(phases),
        pictures=len(gaps),
        late=sum(1 for g in gaps if g > 1),
        repeated=sum(g - 1 for g in gaps if g > 1),
        longest_hold=max(gaps),
        work_median=works[len(works) // 2],
        work_p90=works[int(len(works) * 0.9)],
        work_max=works[-1],
        holds=holds,
    )


def check(result, entry):
    recording = entry["recording"]
    allowance = entry.get("allowance", {})
    failures = []
    for key in ("late", "repeated"):
        limit = recording[key] + allowance.get(key, 0)
        if result[key] > limit:
            failures.append(f"{key} {result[key]} > {limit} (recording {recording[key]})")
    return failures


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("selector", type=lambda s: int(s, 0))
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument(
        "--frames", type=int, help="refresh limit (default from the data file, else 4000)"
    )
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument(
        "--record", action="store_true", help="store the result as the recording's numbers"
    )
    mode.add_argument("--check", action="store_true", help="fail if worse than the recording")
    args = parser.parse_args()
    data = load_data()
    key = f"{args.selector:#04x}"
    entry = data["sequences"].get(key, {})
    result = measure(
        args.selector, args.rom, args.frames or entry.get("frames", 4000), entry.get("staging", {})
    )
    print(json.dumps(dict(selector=key, **result)))
    if args.record:
        if result["phases"] != [BOOT_STREAM]:
            sys.exit(f"{key} did not play as a recorded stream: phases {result['phases']}")
        entry["recording"] = {
            k: result[k] for k in ("pictures", "late", "repeated", "longest_hold")
        }
        data["sequences"][key] = entry
        DATA.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
    elif args.check:
        if "recording" not in entry:
            sys.exit(
                f"{key} has no recording in {DATA.name}; measure the stream build with --record"
            )
        failures = check(result, entry)
        if failures:
            sys.exit(f"{key} pacing gate failed: " + "; ".join(failures))
        print(f"{key} pacing gate passed")


if __name__ == "__main__":
    main()
