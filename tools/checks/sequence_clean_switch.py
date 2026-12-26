"""A native cutscene shows nothing the last screen left behind, and leaves nothing itself.

The sequence runs twice from the same checkpoint. In the second run VRAM, the
palettes and OAM are full of junk when the sequence takes the screen, and again when it ends or
the soft-reset buttons are pressed. Every sampled picture must equal the first run's.

    python tools/checks/sequence_clean_switch.py 0x2d --frames 700
"""

import argparse
import random
import struct
import tempfile
from pathlib import Path

import toolpath  # noqa: F401
from cartridge import GAME
from checkpoints import load_catalog
from emulator_test import emulator_lock, symbol
from gba_oracle import GbaOracle
from sequence_pacing import BOOT_SEQUENCE, HOST_PHASES, open_checkpoint, write
from sequence_route_test import special_active_offset

SOFT_RESET = 0x30C
AFTER_FRAMES = 400
SAMPLE_EVERY = 5
VIDEO_MEMORY = ((0x06000000, 0x18000), (0x05000000, 0x400), (0x07000000, 0x400))


def fill_with_junk(o, seed):
    source = random.Random(seed)
    for address, size in VIDEO_MEMORY:
        write(o, address, source.randbytes(size))


def picture(o, path):
    o.screenshot(path)
    return path.read_bytes()


def play(rom, selector, frames, checkpoint, destination, junk, folder):
    """Pictures by refresh: during the sequence, then after its end or a soft reset."""
    sym = rom.with_suffix(".sym")
    index = next(i for i, c in enumerate(load_catalog()) if c["id"] == checkpoint)
    shown = {}
    with GbaOracle(rom=rom, directory=folder) as o:
        o.load_battery_save(b"\xff" * 32768)
        ui_at, boot_at, world = (
            symbol(sym, n) for n in ("g_developer_debug", "g_boot_debug", "g_world")
        )
        for _ in range(128):
            try:
                o.state()
                break
            except RuntimeError:
                o.run(1)
        open_checkpoint(o, lambda: struct.unpack("<8I", o.read(ui_at, 32)), index)

        def phase():
            return struct.unpack("<2I", o.read(boot_at, 8))[1]

        special, staged, scene = special_active_offset()
        room = o.read(world + scene, 2) if destination is None else struct.pack("<H", destination)
        write(o, world + staged, room)
        write(o, world + special, bytes((9, selector)))
        while phase() not in HOST_PHASES:
            if junk:  # Up to the refresh on which the sequence takes the screen.
                fill_with_junk(o, 1)
            o.run(1)
        if phase() != BOOT_SEQUENCE:
            raise SystemExit("this sequence plays from a recording")
        frame = 0
        while phase() in HOST_PHASES and frame < frames:
            o.run(1)
            frame += 1
            if frame % SAMPLE_EVERY == 0:
                shown["during", frame] = picture(o, folder / "frame.png")
        if phase() in HOST_PHASES:
            if junk:
                fill_with_junk(o, 2)
            o.run(3, SOFT_RESET)
            if phase() in HOST_PHASES:
                raise SystemExit("the soft-reset buttons did nothing")
        elif junk:
            fill_with_junk(o, 2)
        for after in range(AFTER_FRAMES):
            o.run(1)
            if after % SAMPLE_EVERY == 0:
                shown["after", after] = picture(o, folder / "frame.png")
    return shown


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("selector", type=lambda s: int(s, 0))
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--frames", type=int, default=700)
    parser.add_argument("--checkpoint", default="bedroom")
    parser.add_argument("--destination", type=lambda s: int(s, 0))
    args = parser.parse_args()
    with emulator_lock(), tempfile.TemporaryDirectory() as folder:
        clean, dirty = (
            play(
                args.rom,
                args.selector,
                args.frames,
                args.checkpoint,
                args.destination,
                junk,
                Path(folder),
            )
            for junk in (False, True)
        )
    different = [key for key in clean if clean[key] != dirty.get(key)]
    if different:
        raise SystemExit(f"{len(different)} pictures show leftovers, first {different[0]}")
    print(f"{args.selector:#x}: {len(clean)} pictures identical over junk video memory")


if __name__ == "__main__":
    main()
