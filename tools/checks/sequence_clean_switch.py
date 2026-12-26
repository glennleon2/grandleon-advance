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
from sequence_staging import (
    BOOT_SEQUENCE,
    HOST_PHASES,
    open_checkpoint,
    special_active_offset,
    stage,
    staging_of,
    write,
)

SOFT_RESET = 0x30C
AFTER_FRAMES = 400
SAMPLES, SAMPLE_EVERY = 400, 5  # at most this many pictures of the sequence, this often
VIDEO_MEMORY = ((0x06000000, 0x18000), (0x05000000, 0x400), (0x07000000, 0x400))
# What a sequence over the live room may not count on: all but the room's tiles and colours.
OVERLAY_MEMORY = {0x9B: ((0x06008000, 0x10000), (0x05000200, 0x200), (0x07000000, 0x400))}
OVERLAY_FIRST_PICTURE = 25  # the field's last picture stays until then


def fill_with_junk(o, seed, memory=VIDEO_MEMORY):
    source = random.Random(seed)
    for address, size in memory:
        write(o, address, source.randbytes(size))


def picture(o, path):
    o.screenshot(path)
    return path.read_bytes()


class Run:
    """One playthrough: its pictures by refresh, and the refresh of the sequence's last update
    when it ends by itself."""

    def __init__(self, rom, selector, checkpoint, destination, folder):
        self.rom, self.selector = rom, selector
        self.checkpoint, self.destination = checkpoint, destination
        self.folder = folder
        self.shown, self.last_update = {}, None
        self.every = SAMPLE_EVERY

    def start(self, o):
        sym = self.rom.with_suffix(".sym")
        ui_at, self.boot_at, world, self.debug_at = (
            symbol(sym, n)
            for n in ("g_developer_debug", "g_boot_debug", "g_world", "g_sequence_debug")
        )
        o.load_battery_save(b"\xff" * 32768)
        for _ in range(128):
            try:
                o.state()
                break
            except RuntimeError:
                o.run(1)
        index = next(i for i, c in enumerate(load_catalog()) if c["id"] == self.checkpoint)
        open_checkpoint(o, lambda: struct.unpack("<8I", o.read(ui_at, 32)), index)
        stage(o, sym, staging_of(self.selector))
        special, staged, scene = special_active_offset()
        room = (
            o.read(world + scene, 2)
            if self.destination is None
            else struct.pack("<H", self.destination)
        )
        write(o, world + staged, room)
        write(o, world + special, bytes((9, self.selector)))

    def phase(self, o):
        return struct.unpack("<2I", o.read(self.boot_at, 8))[1]

    def sample(self, o, part, frame):
        if frame % (self.every if part == "during" else SAMPLE_EVERY) == 0:
            self.shown[part, frame] = picture(o, self.folder / "frame.png")

    def play(self, frames, junk, junk_at=None):
        """Junk fills video memory while the sequence takes the screen, then before the update
        that gives it back: refresh `junk_at`, or the soft reset."""
        self.every = max(SAMPLE_EVERY, frames // SAMPLES)
        with GbaOracle(rom=self.rom, directory=self.folder) as o:
            self.start(o)
            while self.phase(o) not in HOST_PHASES:
                if junk:
                    fill_with_junk(o, 1, OVERLAY_MEMORY.get(self.selector, VIDEO_MEMORY))
                o.run(1)
            if self.phase(o) != BOOT_SEQUENCE:
                raise SystemExit("this sequence plays from a recording")
            frame = updates = 0
            while self.phase(o) in HOST_PHASES and frame < frames:
                if junk and frame == junk_at:
                    fill_with_junk(o, 2)
                o.run(1)
                frame += 1
                done = struct.unpack("<4I", o.read(self.debug_at, 16))[3]
                if done != updates:
                    updates, self.last_update = done, frame - 1
                if junk_at is None or frame <= junk_at:
                    self.sample(o, "during", frame)
            if self.phase(o) in HOST_PHASES:
                self.last_update = None
                if junk:
                    fill_with_junk(o, 2)
                o.run(3, SOFT_RESET)
                if self.phase(o) in HOST_PHASES:
                    raise SystemExit("the soft-reset buttons did nothing")
            for after in range(AFTER_FRAMES):
                o.run(1)
                self.sample(o, "after", after)
        return self


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("selector", type=lambda s: int(s, 0))
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--frames", type=int, default=700)
    parser.add_argument("--checkpoint", default="bedroom")
    parser.add_argument("--destination", type=lambda s: int(s, 0))
    args = parser.parse_args()
    place = (args.rom, args.selector, args.checkpoint, args.destination)
    with emulator_lock(), tempfile.TemporaryDirectory() as folder:
        clean = Run(*place, Path(folder) / "clean").play(args.frames, False)
        dirty = Run(*place, Path(folder) / "junk").play(args.frames, True, clean.last_update)
    # From the junk to the hand-back the sequence's own last pictures are not compared.
    compared = dirty.shown
    if args.selector in OVERLAY_MEMORY:
        compared = {
            (part, frame): shown
            for (part, frame), shown in compared.items()
            if part != "during" or frame >= OVERLAY_FIRST_PICTURE
        }
    different = [key for key in compared if clean.shown.get(key) != compared[key]]
    if different:
        raise SystemExit(f"{len(different)} pictures show leftovers, first {different[0]}")
    print(f"{args.selector:#x}: {len(compared)} pictures identical over junk video memory")


if __name__ == "__main__":
    main()
