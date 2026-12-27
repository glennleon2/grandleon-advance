"""Frame pacing of a fight, measured on the cartridge in the in-process mGBA core.

Selects a developer checkpoint, waits for its battle, then plays a fixed
input pattern and reads the presentation counters every video frame:

* ``g_present_debug``  commit serial and the VBlanks the last commit took;
* ``g_frame_costs``    net work, logic, render and VBlank-interrupt cycles.

A frame is late when its commit took more than one VBlank. The report also
gives the deepest the application stack reached (startup.s paints it, so the
lowest word that lost the paint is its low-water mark) and whether the loaded
IWRAM code bank still equals its cartridge image: the bank sits directly
below the stack, and an overflow corrupts the code the next frame runs.
``--force`` makes an enemy cast one tech on every turn (``g_force_tech``: enemy id, message,
tech), so one move can be measured alone. The same inputs give the same
fight, so two cartridges can be compared line for line.
See docs/battle-stage.md.
"""

from __future__ import annotations

import argparse
import ctypes as C
import json
import statistics
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import toolpath  # noqa: F401
from cartridge import GAME
from checkpoints import load_catalog  # noqa: E402
from emulator_test import symbol  # noqa: E402
from gba_oracle import GbaOracle  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
A, B, SELECT, START, RIGHT, LEFT, UP, DOWN, R, L = (1 << i for i in range(10))
FRAME_CYCLES = 280896
BATTLE_MAGIC = 0x4C544142
BATTLE_RUNNING = 2
COST_NAMES = ("net", "logic", "render", "irq")
# In the order of PlatformFrameBank in src/core/platform.h.
FRAME_BANKS = ("field", "sequence", "lavos", "stage", "epoch", "ending", "portal")
STACK_FLOOR = 0x03007800
STACK_TOP = 0x03007E00
STACK_PAINT = 0xA55A5AA5
ROM_BASE = 0x08000000


def stack_low_water(oracle):
    """Lowest application-stack word that no longer holds startup.s's paint."""
    data = oracle.read(STACK_FLOOR, STACK_TOP - STACK_FLOOR)
    for index, (word,) in enumerate(struct.iter_unpack("<I", data)):
        if word != STACK_PAINT:
            return STACK_FLOOR + index * 4
    return STACK_TOP


def bank_damage(oracle, rom_bytes, bank_at, active_at, images):
    """Number of bytes of the loaded bank that differ from its cartridge image."""
    active = oracle.read(active_at, 1)[0]
    if active >= len(images):
        return 0  # a bank is being copied in
    source_at, size = images[active]
    loaded = oracle.read(bank_at, size)
    image = rom_bytes[source_at - ROM_BASE : source_at - ROM_BASE + size]
    return sum(a != b for a, b in zip(loaded, image))


def poke(oracle, address, data):
    mapping, offset = oracle._resolve(address)
    C.memmove(mapping.pointer + offset, bytes(data), len(data))


def enter_checkpoint(oracle, ui_at, ident):
    catalog = load_catalog()
    index = [row["id"] for row in catalog].index(ident)
    for _ in range(200):
        try:
            oracle.state()
            break
        except RuntimeError:
            oracle.run(1)
    oracle.tick(START | SELECT)
    for _ in range(60):
        if struct.unpack("<8I", oracle.read(ui_at, 32))[1] == 1:
            break
        oracle.tick(0)
    for _ in range(len(catalog) + 2):
        cursor = struct.unpack("<8I", oracle.read(ui_at, 32))[2]
        if cursor == index:
            break
        oracle.tick(DOWN if cursor < index else UP)
    oracle.tick(A)


def wait_for_battle(oracle, battle_at, limit):
    for frame in range(limit):
        battle = struct.unpack("<2I", oracle.read(battle_at, 8))
        if battle == (BATTLE_MAGIC, BATTLE_RUNNING):
            return frame
        oracle.run(1)
    raise TimeoutError("the checkpoint did not reach its battle")


def pattern_keys(frame, period):
    """A for two frames at the start of every period: confirms the open menu."""
    return A if frame % period < 2 else 0


def summarize(values):
    if not values:
        return {"median": 0, "p90": 0, "max": 0}
    ordered = sorted(values)
    return {
        "median": int(statistics.median(ordered)),
        "p90": ordered[(len(ordered) * 9) // 10 - (len(ordered) >= 10)],
        "max": ordered[-1],
    }


def measure(args):
    sym = args.rom.with_suffix(".sym")
    battle_at = symbol(sym, "g_battle_debug")
    present_at = symbol(sym, "g_present_debug")
    costs_at = symbol(sym, "g_frame_costs")
    ui_at = symbol(sym, "g_developer_debug")
    force_at = symbol(sym, "g_force_tech") if args.force else 0
    bank_at = symbol(sym, "_fast_code")
    active_at = symbol(sym, "active_frame_bank")
    bank_images = [
        (symbol(sym, f"_{name}_code_src"), symbol(sym, f"_{name}_code_size"))
        for name in FRAME_BANKS
    ]
    rom_bytes = args.rom.read_bytes()
    commits = []
    health = {"stack_low": STACK_TOP, "bank_damaged_frame": None, "bank_damaged_bytes": 0}
    with GbaOracle(args.rom) as oracle:
        enter_checkpoint(oracle, ui_at, args.checkpoint)
        waited = wait_for_battle(oracle, battle_at, 8000)
        if args.force:
            poke(oracle, force_at, struct.pack("<I", args.force))
        last_serial = struct.unpack("<4I", oracle.read(present_at, 16))[0]
        for frame in range(args.frames):
            oracle.run(1, pattern_keys(frame, args.period))
            serial, _vblank, gap, _worst = struct.unpack("<4I", oracle.read(present_at, 16))
            health["stack_low"] = min(health["stack_low"], stack_low_water(oracle))
            if health["bank_damaged_frame"] is None:
                damage = bank_damage(oracle, rom_bytes, bank_at, active_at, bank_images)
                if damage:
                    health["bank_damaged_frame"] = frame
                    health["bank_damaged_bytes"] = damage
            if serial == last_serial:
                continue
            last_serial = serial
            battle = struct.unpack("<32I", oracle.read(battle_at, 128))
            cost = struct.unpack("<5I", oracle.read(costs_at + (serial & 31) * 20, 20))
            commits.append(
                {
                    "frame": frame,
                    "gap": gap,
                    "action": int(bool(battle[8])),
                    "state": battle[1],
                    **dict(zip(COST_NAMES, cost[:4])),
                }
            )
            if battle[0] != BATTLE_MAGIC:
                break
    return waited, commits, health


def report(waited, commits, health, args):
    late = [c for c in commits if c["gap"] > 1]
    over = [c for c in commits if c["net"] + c["irq"] > FRAME_CYCLES]
    acting = [c for c in commits if c["action"]]
    result = {
        "rom": str(args.rom),
        "checkpoint": args.checkpoint,
        "force": f"{args.force:06X}",
        "battle_after_frames": waited,
        "video_frames": commits[-1]["frame"] + 1 if commits else 0,
        "updates": len(commits),
        "late": len(late),
        "over_budget": len(over),
        "action_updates": len(acting),
        "action_late": sum(c["gap"] > 1 for c in acting),
        "lost_vblanks": sum(c["gap"] - 1 for c in late),
        "stack_low": f"{health['stack_low']:08X}",
        "stack_margin": health["stack_low"] - STACK_FLOOR,
        "bank_damaged_frame": health["bank_damaged_frame"],
        "bank_damaged_bytes": health["bank_damaged_bytes"],
        "all": {name: summarize([c[name] for c in commits]) for name in COST_NAMES},
        "action": {name: summarize([c[name] for c in acting]) for name in COST_NAMES},
    }
    print(json.dumps(result, indent=2))
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps({"summary": result, "commits": commits}) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--checkpoint", default="boss-magus")
    parser.add_argument(
        "--frames", type=int, default=4000, help="video frames to play in the battle"
    )
    parser.add_argument("--period", type=int, default=24, help="video frames between A presses")
    parser.add_argument(
        "--force",
        type=lambda text: int(text, 16),
        default=0,
        help="hex enemy id<<16 | message<<8 | tech for g_force_tech",
    )
    parser.add_argument("--out", type=Path, help="write every commit as JSON")
    args = parser.parse_args()
    waited, commits, health = measure(args)
    report(waited, commits, health, args)
    return 1 if health["bank_damaged_frame"] is not None else 0


if __name__ == "__main__":
    raise SystemExit(main())
