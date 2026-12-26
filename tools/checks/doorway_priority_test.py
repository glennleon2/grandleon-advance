"""Replay Nizbel II's attacks and Ayla's Boulder Toss on the actual cartridge."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import struct
from types import SimpleNamespace

import toolpath  # noqa: F401
from cartridge import GAME
from battle_speed_profile import measure
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from stage_pacing import BATTLE_RUNNING, enter_checkpoint

CHECKPOINT = "boss-nizbel-ii"
AYLA_SEAT = 1
ENEMY_SEAT = 3
TECH_COMMAND = 1
BOULDER_TOSS_TECH = 44
ENEMY_UPDATES = 7000
CORNER_LEFT = 228
CORNER_TOP = 158
SCREEN_WIDTH = 240
SCREEN_HEIGHT = 160


def corner_colors(oracle):
    """Read the margin beyond the three HUD panels from real video output."""
    width, height, pitch, pixels = oracle.video
    if (width, height) != (SCREEN_WIDTH, SCREEN_HEIGHT):
        raise AssertionError(f"Unexpected video dimensions: {width}x{height}")
    stride = 4 if oracle.pixel_format == 1 else 2
    color_bytes = 3 if stride == 4 else 2
    return {
        pixels[y * pitch + x * stride : y * pitch + x * stride + color_bytes]
        for y in range(CORNER_TOP, SCREEN_HEIGHT)
        for x in range(CORNER_LEFT, SCREEN_WIDTH)
    }


def run(rom, out):
    symbols = rom.with_suffix(".sym")
    battle_address = symbol(symbols, "g_battle_debug")
    animation_address = symbol(symbols, "g_battle_anim_debug")
    enemy_updates = 0
    with GbaOracle(rom, directory=out / "enemy-frontend") as oracle:
        enter_checkpoint(oracle, symbol(symbols, "g_developer_debug"), CHECKPOINT)
        for update in range(ENEMY_UPDATES):
            oracle.tick(0)
            battle = struct.unpack("<32I", oracle.read(battle_address, 128))
            animation = struct.unpack("<16I", oracle.read(animation_address, 64))
            if len(corner_colors(oracle)) != 1:
                oracle.screenshot(out / "corner-artifact.png")
                raise AssertionError(f"Background debris beyond the HUD at update {update}")
            if battle[1] == BATTLE_RUNNING and battle[8] and animation[4] >= ENEMY_SEAT:
                if enemy_updates % 12 == 0:
                    oracle.screenshot(out / f"enemy-{enemy_updates:04d}.png")
                enemy_updates += 1
    if not enemy_updates:
        raise AssertionError("No Nizbel II attack was observed")
    action = measure(
        SimpleNamespace(
            rom=rom,
            out=out / "boulder-toss.json",
            checkpoint=CHECKPOINT,
            prepare=True,
            command=[AYLA_SEAT, TECH_COMMAND, BOULDER_TOSS_TECH, ENEMY_SEAT],
            updates=2400,
            capture_pixels=True,
        )
    )
    (out / "boulder-toss.json").write_text(json.dumps(action, indent=2) + "\n")
    report = dict(enemy_updates=enemy_updates, corner_artifacts=0, boulder_toss=action["summary"])
    (out / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--out", type=Path, default=ROOT / "build/doorway-priority-test")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    with emulator_lock(wait_seconds=240):
        print(json.dumps(run(args.rom, args.out), indent=2))


if __name__ == "__main__":
    main()
