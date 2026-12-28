"""Read every displayed frame during existing controller replays.

Brightness and camera shadows can describe the next prepared update; the
video callback is the completed displayed frame. Keep both, without treating
that pipeline offset as a flash. Local luminance spikes are review candidates,
not automatic declarations that a scripted flash is wrong.
"""

from __future__ import annotations

import toolpath  # noqa: F401

import argparse
from collections import deque
import hashlib
import json
from pathlib import Path
import struct

import numpy as np

from cartridge import GAME
from emulator_test import symbol
from gba_oracle import GbaOracle


def luminance(video, pixel_format):
    width, height, pitch, raw = video
    if pixel_format == 1:
        pixels = np.frombuffer(raw, dtype=np.uint8).reshape(height, pitch)
        rgb = pixels[:, : width * 4].reshape(height, width, 4)[:, :, :3]
    else:
        pixels = np.frombuffer(raw, dtype="<u2").reshape(height, pitch // 2)[:, :width]
        green_mask = 63 if pixel_format == 2 else 31
        red_shift = 11 if pixel_format == 2 else 10
        rgb = np.stack(
            (
                (pixels >> red_shift) * 255 // 31,
                ((pixels >> 5) & green_mask) * 255 // green_mask,
                (pixels & 31) * 255 // 31,
            ),
            axis=-1,
        )
    return float(rgb.mean()), float(np.all(rgb == 0, axis=-1).mean())


def run(route, rom, base_save, out):
    rom, out = Path(rom).resolve(), Path(out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    symbols = rom.with_suffix(".sym")
    world = symbol(symbols, "g_world")
    boot = symbol(symbols, "g_boot_debug")
    original = GbaOracle._run_one
    rows, candidates, captures = [], [], []
    history = deque(maxlen=3)

    def capture(oracle, video, frame, label):
        path = out / f"{frame:07d}-{label}.png"
        current = oracle.video
        try:
            oracle.video = video
            oracle.screenshot(path)
        finally:
            oracle.video = current
        captures.append(str(path))

    def observed_frame(oracle):
        keys = oracle.keys
        original(oracle)
        if not oracle.mappings or oracle.video is None:
            return
        phase = struct.unpack("<2I", oracle.read(boot, 8))[1]
        if phase != 5:
            history.clear()
            return
        control = oracle.read(world + 0x100, 0x40)
        camera = oracle.read(world + 0x1D00, 0x12)
        state = oracle.state()
        mean, black = luminance(oracle.video, oracle.pixel_format)
        row = dict(
            frame=oracle.frame,
            keys=keys,
            scene=int.from_bytes(control[:2], "little"),
            snapshot=state[11],
            mode=state[5],
            brightness=control[0x19],
            fade_flags=control[0x18],
            fixed_color=control[0x21],
            screen_service=control[0x39],
            camera=list(camera),
            mean_rgb=round(mean, 5),
            black_fraction=round(black, 5),
            video_sha256=hashlib.sha256(oracle.video[3]).hexdigest(),
        )
        previous = rows[-1] if rows else None
        rows.append(row)
        history.append((row, oracle.video))
        if (
            previous is None
            or previous["scene"] != row["scene"]
            or (bool(previous["brightness"]) != bool(row["brightness"]))
        ):
            capture(oracle, oracle.video, oracle.frame, "boundary")
        if len(history) == 3:
            before, peak, after = (entry[0] for entry in history)
            other = max(before["mean_rgb"], after["mean_rgb"])
            if (
                before["scene"] == peak["scene"] == after["scene"]
                and peak["mean_rgb"] > other + 5
                and peak["mean_rgb"] > other * 1.5
            ):
                candidates.append(dict(before=before, peak=peak, after=after))
                for entry, video in history:
                    capture(oracle, video, entry["frame"], "spike-context")

    GbaOracle._run_one = observed_frame
    error = None
    try:
        if route == "checkpoints":
            from checkpoints import CATALOG_PATH
            from debug_menu_route_test import run as replay

            replay(base_save, CATALOG_PATH, rom, out / "checkpoints", False)
        else:
            from field_menu_route_test import run as replay

            if base_save is None:
                raise ValueError("Menu replay requires --base-save")
            replay(base_save, rom, symbols)
    except Exception as exc:
        error = f"{type(exc).__name__}: {exc}"
        raise
    finally:
        GbaOracle._run_one = original
        report = dict(
            route=route,
            rom=str(rom),
            rom_sha256=hashlib.sha256(rom.read_bytes()).hexdigest(),
            scope=__doc__,
            error=error,
            displayed_frames=len(rows),
            spike_candidates=candidates,
            captures=captures,
            frames=rows,
        )
        (out / "frames.json").write_text(json.dumps(report, indent=2) + "\n")
        print(
            json.dumps(
                dict(
                    route=route,
                    displayed_frames=len(rows),
                    spike_candidates=len(candidates),
                    error=error,
                ),
                indent=2,
            )
        )
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--route", choices=("checkpoints", "menus"), required=True)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--base-save", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    run(args.route, args.rom, args.base_save, args.out)
