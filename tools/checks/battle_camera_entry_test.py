"""Check that stationary combatants do not trigger a second entry-camera pan."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import struct

import toolpath  # noqa: F401
from cartridge import GAME
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from stage_pacing import BATTLE_RUNNING, enter_checkpoint

STARTUP_UPDATES = 12
ENTRY_TIMEOUT = 8000
VIEW_WORDS = 24


def snapshot(oracle, address):
    view = struct.unpack(f"<{VIEW_WORDS}I", oracle.read(address, VIEW_WORDS * 4))
    camera = struct.unpack("<hh", struct.pack("<I", view[0]))
    bounds = []
    for offset in range(2, VIEW_WORDS, 2):
        horizontal, vertical = view[offset : offset + 2]
        if not (horizontal or vertical):
            bounds.append(None)
            continue
        left, right = struct.unpack("<hh", struct.pack("<I", horizontal))
        top, bottom = struct.unpack("<hh", struct.pack("<I", vertical))
        bounds.append((left + camera[0], top + camera[1], right + camera[0], bottom + camera[1]))
    return camera, bounds


def run(rom, out, checkpoint):
    symbols = rom.with_suffix(".sym")
    battle_address = symbol(symbols, "g_battle_debug")
    view_address = symbol(symbols, "g_battle_view")
    idle = None
    action_updates = 0
    stationary_checks = 0
    rows = []
    with GbaOracle(rom, directory=out / checkpoint) as oracle:
        enter_checkpoint(oracle, symbol(symbols, "g_developer_debug"), checkpoint)
        for update in range(ENTRY_TIMEOUT):
            oracle.tick(0)
            battle = struct.unpack("<32I", oracle.read(battle_address, 128))
            if battle[1] != BATTLE_RUNNING:
                continue
            camera, bounds = snapshot(oracle, view_address)
            if not battle[8] and not action_updates:
                idle = (camera, bounds)
                continue
            if idle is None:
                continue
            action_updates += 1
            rows.append(dict(update=update, camera=camera, bounds=bounds))
            if bounds == idle[1]:
                stationary_checks += 1
                if camera != idle[0]:
                    oracle.screenshot(out / f"{checkpoint}-unexpected-pan.png")
                    raise AssertionError(
                        f"{checkpoint}: stationary attack startup moved camera "
                        f"from {idle[0]} to {camera} at update {update}"
                    )
            if action_updates == STARTUP_UPDATES:
                break
        else:
            raise AssertionError(f"{checkpoint}: first attack was not observed")
    if not stationary_checks:
        raise AssertionError(f"{checkpoint}: no stationary startup frames were checked")
    return dict(
        checkpoint=checkpoint,
        entry_camera=idle[0],
        stationary_checks=stationary_checks,
        startup=rows,
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--out", type=Path, default=ROOT / "build/battle-camera-entry")
    parser.add_argument("--checkpoint", action="append")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    with emulator_lock(wait_seconds=240):
        reports = [
            run(args.rom, args.out, checkpoint)
            for checkpoint in args.checkpoint or ["boss-nizbel-ii"]
        ]
    (args.out / "report.json").write_text(json.dumps(reports, indent=2) + "\n")
    print(json.dumps(reports, indent=2))


if __name__ == "__main__":
    main()
