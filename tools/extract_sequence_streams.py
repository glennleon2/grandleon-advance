"""Play a scripted C3 sequence on the SNES oracle, and record FF24's display.

The unmodified USA ROM runs on the pinned oracle from a field state; the running script is
patched to issue the selector's FF call (data/sequence-streams.json). Capture steps through that
playthrough for the probes and checks. FF24's recording, converted by
tools/snes_frame_converter.py, gives tools/extract_lavos_fall_assets.py the lines the original
leaves black.
"""

from __future__ import annotations
import argparse
import ctypes as C
import json
from pathlib import Path

from extract_assets import ROOT, read_rom
from snes_frame_converter import (
    AUDIO_COMMANDS,
    Converter,
    Frame,
    Run,
    analyse_frame,
    audio_commands,
    black_lines,
    choose_sources,
)
from stream_storage import coalesce_uploads
from roms import snes_rom

CONFIG = ROOT / "data/sequence-streams.json"
START_STATE = ROOT / "build/oracle/bedroom-free.state"
OBJECT_PC, OBJECT_KIND = 0x1180, 0x1100
SCRIPT_BODY = 0x12001  # C0/5AA3 fetches opcodes from 7F:2001,X
LOCAL_MARKER = 0x10200 + 0x1C  # script local 0E, which the wait loop reads $2142 into
FRAME_LIMIT = 24000


def captured_file(out, selector):
    return out / f"seq_stream_{selector.lower()}.absolute.bin"


class Capture:
    """One deterministic oracle pass: the same pokes give the same frames.

    `spec` names the FF selector, and the song it waits on: its number, the marker the song
    reaches and the frames after that."""

    def __init__(self, rom_path, spec):
        self.spec = spec
        self.selector = int(spec["selector"], 16)
        self.run = Run(rom_path)
        self.run.oracle.run(1)
        self.run.oracle.load(START_STATE)
        self.run.oracle.run(2)
        self.ram = self.run.oracle.lib.retro_get_memory_data(2)
        self.read_script(self.run.oracle.wram())
        self.issued = False
        self.marker_at = None

    def read_script(self, wram):
        self.first_pc = wram[OBJECT_PC] | wram[OBJECT_PC + 1] << 8
        self.original = wram[SCRIPT_BODY + self.first_pc : SCRIPT_BODY + self.first_pc + 3]
        self.pcs = [
            wram[OBJECT_PC + k * 2] | wram[OBJECT_PC + k * 2 + 1] << 8
            for k in range(32)
            if wram[OBJECT_KIND + k * 2] < 0x80
        ]

    def poke(self, address, data):
        C.memmove(self.ram + address, bytes(data), len(data))

    def issue(self):
        for pc in self.pcs:
            self.poke(SCRIPT_BODY + pc, (0xFF, self.selector, 0xB2))
        self.issued = True

    def begin(self):
        if "song" not in self.spec:
            self.issue()
            return
        song = int(self.spec["song"], 16)
        # EA song; loop: 48 local=$2142; AD 01 wait; 11 back to the 48.
        for pc in self.pcs[:1]:
            self.poke(
                SCRIPT_BODY + pc, (0xEA, song, 0x48, 0x42, 0x21, 0x00, 0x0E, 0xAD, 0x01, 0x11, 0x08)
            )
        for pc in self.pcs[1:]:
            self.poke(SCRIPT_BODY + pc, (0xB2,))

    def step(self):
        state = self.run.step()
        if not self.issued:
            frame = self.run.oracle.frame
            if self.marker_at is None and (state.wram[LOCAL_MARKER] & 15) >= self.spec["marker"]:
                self.marker_at = frame
            if (
                self.marker_at is not None
                and frame >= self.marker_at + self.spec["after_marker_frames"]
            ):
                self.issue()
        return state

    def started(self, wram):
        return self.issued and wram[0x384] == self.selector

    def finished(self, wram, frame, start):
        if frame <= start + 20:
            return False
        at = SCRIPT_BODY + self.first_pc
        return bytes(wram[at : at + 3]) == bytes(self.original) or wram[0x384] == 2

    def close(self):
        self.run.close()


def locate(rom_path, rom, spec):
    """A first pass: the sequence's oracle frames and the SNES line each picture row shows."""
    capture = Capture(rom_path, spec)
    capture.begin()
    frames, start = [], None
    for _ in range(FRAME_LIMIT):
        state = capture.step()
        if start is None:
            if not capture.started(state.wram):
                continue
            start = capture.run.oracle.frame
        frames.append(analyse_frame(state, rom, capture.run.oracle.video))
        if capture.finished(state.wram, capture.run.oracle.frame, start):
            break
    else:
        capture.close()
        raise ValueError(f"FF{spec['selector']} did not end within its frame limit")
    end = capture.run.oracle.frame
    capture.close()
    sources, bottoms = choose_sources(frames)
    return start, end, sources, bottoms


def record(rom_path, spec, out):
    """Store the sequence's display, a frame's registers, sprites and uploads at a time."""
    rom = read_rom(rom_path)
    start, end, sources, bottoms = locate(rom_path, rom, spec)
    capture = Capture(rom_path, spec)
    capture.begin()
    converter = Converter()
    stream, previous, last_audio, frames = bytearray(), None, [None], 0
    while capture.run.oracle.frame < end:
        state = capture.step()
        if capture.run.oracle.frame >= start:
            stream += converter.convert(
                Frame(state, rom, previous),
                sources[frames],
                bottoms[frames],
                audio_commands(state, previous, last_audio, AUDIO_COMMANDS),
                len(stream),
                black_lines(capture.run.oracle.video),
            )
            frames += 1
        previous = state
    capture.close()
    packed, _, _ = coalesce_uploads(
        bytes(stream), b"".join(converter.pool.data), upload_cap=1 << 20, shared_runs={}
    )
    out.mkdir(parents=True, exist_ok=True)
    captured_file(out, spec["selector"]).write_bytes(packed)
    print(f"FF{spec['selector']}: {frames} frames, {len(packed)} bytes")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--selector", default="24")
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    specs = json.loads(CONFIG.read_text())["streams"]
    record(args.rom, next(s for s in specs if s["selector"] == args.selector), args.out)


if __name__ == "__main__":
    main()
