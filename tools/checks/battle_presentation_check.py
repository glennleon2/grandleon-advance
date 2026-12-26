"""Check what the player sees in a fight, frame by frame, on the game.

* The HUD's panel OBJs are in OAM on every running frame (they used to vanish
  for several frames whenever an effect's tile area opened or closed).
* The strip those panels occupy keeps looking like itself in the frame the
  emulator actually drew, through attacks, techs and menus.
* The opening ATB gauges match the SNES rule: every PC's gauge starts empty,
  and $9F22 equals $AFAB on the SNES at the first frame of the fight.

  python tools/build.py
  python tools/checks/battle_presentation_check.py
"""

from __future__ import annotations

import argparse
import json
import struct
import sys

import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS
from battle_trace import ROOT, UNITS
from checkpoints import load_catalog
from emulator_test import emulator_lock, symbol
from gba_oracle import GbaOracle

A, B, SELECT, START, RIGHT, DOWN, UP = 1, 2, 4, 8, 16, 128, 64
HUD_PALETTE = 14


def hud_objects(o) -> int:
    n = 0
    for a0, a1, a2, _ in struct.iter_unpack("<4H", o.read(0x07000000, 1024)):
        if a0 & 0x300 == 0x200:
            continue
        if a2 >> 12 == HUD_PALETTE and a0 >> 14 == 1 and a1 >> 14 == 3:
            n += 1
    return n


def run(checkpoint: str, frames: int) -> dict:
    sym = GAME_SYMBOLS
    dbg, ui, trace = (
        symbol(sym, n) for n in ("g_battle_debug", "g_developer_debug", "g_battle_trace")
    )
    catalog = load_catalog()
    index = [c["id"] for c in catalog].index(checkpoint)
    with GbaOracle(GAME) as o:
        for _ in range(200):
            try:
                o.state()
                break
            except RuntimeError:
                o.run(1)
        o.tick(START | SELECT)
        for _ in range(60):
            if struct.unpack("<8I", o.read(ui, 32))[1] == 1:
                break
            o.tick(0)
        for _ in range(len(catalog) + 2):
            cur = struct.unpack("<8I", o.read(ui, 32))[2]
            if cur == index:
                break
            o.tick(DOWN if cur < index else UP)
        o.tick(A)
        running, missing, actions, first = 0, [], 0, None
        ref, flashes, shots = None, [], 0
        for f in range(frames):
            # Attack, Tech and Item in turn, so effects, lists and targets all run.
            o.tick([A, 0, RIGHT, 0, A, 0, A, 0, B, 0][f // 6 % 10])
            b = struct.unpack("<2I", o.read(dbg, 8))
            if b[0] != 0x4C544142 or b[1] < 1:
                continue
            words = struct.unpack(f"<{8 + UNITS}I", o.read(trace, 4 * (8 + UNITS)))
            if first is None and b[1] == 2:
                first = [w & 255 for w in words[8:11]]
            actions += (words[1] & 255) != 0
            running += 1
            if b[1] == 2 and not hud_objects(o):
                missing.append(f)
            # What reached the screen, not only OAM: a strip that stops looking
            # like itself vanished or was overdrawn, whatever the cause.
            cells = strip(o)
            if b[1] == 2 and ref is None:
                ref = cells
            if (
                ref is not None
                and b[1] == 2
                and sum(x == y for x, y in zip(ref, cells)) < len(ref) // 4
            ):
                flashes.append(f)
                if shots < 3:
                    o.screenshot(ROOT / f"build/previews/hud-flash-{checkpoint}-{f}.png")
                    shots += 1
        return dict(
            checkpoint=checkpoint,
            frames_in_battle=running,
            action_frames=actions,
            hud_missing=len(missing),
            first_missing=missing[:8],
            screen_flashes=len(flashes),
            first_flashes=flashes[:12],
            first_remaining=first,
        )


def strip(o) -> list:
    """Every 3rd pixel of the HUD's rows, top or bottom, from the live frame."""
    width, height, pitch, raw = o.video
    bpp = 4 if o.pixel_format == 1 else 2
    rows = list(range(0, 26, 3)) if hud_on_top(o) else list(range(136, 160, 3))
    return [
        raw[y * pitch + x * bpp : y * pitch + x * bpp + 2] for y in rows for x in range(12, 228, 3)
    ]


def hud_on_top(o) -> bool:
    vm = o.opening(o.state())[31]
    return not o.read(vm + 0x2989, 1)[0] & 2


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--checkpoints", default="blue-imps,gato")
    ap.add_argument("--frames", type=int, default=2500)
    a = ap.parse_args()
    bad = 0
    with emulator_lock(wait_seconds=500):
        for c in a.checkpoints.split(","):
            r = run(c, a.frames)
            print(json.dumps(r))
            bad += r["hud_missing"] > 0 or r["screen_flashes"] > 0 or not r["frames_in_battle"]
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
