"""Read .ctm controller movies and play them on the SNES oracle.

A .ctm movie (oracle library, chrono-trigger-reimplemented docs/ORACLE.md) is
text: ``<start_frame> <frame_count> <buttons>`` per line, ``+`` joining button
names, ``#`` comments. ``# sram crc32 XXXXXXXX`` names the battery image the
movie starts from at power-on. Buttons held on a frame are the OR of every
event covering it.
"""

from __future__ import annotations

import ctypes as C
from pathlib import Path
import re
import zlib

from snes_oracle import BUTTON, SnesOracle
from roms import snes_rom

ROOT = Path(__file__).resolve().parents[1]
SAVES = ROOT / "build/reference-saves/oracle/saves"
BUTTONS = ("R", "L", "X", "A", "RIGHT", "LEFT", "DOWN", "UP", "START", "SELECT", "Y", "B")
BUTTON_BITS = {name: 1 << (index + 4) for index, name in enumerate(BUTTONS)}


class Movie:
    def __init__(self, path):
        self.path = Path(path)
        self.sram_crc = None
        self.header = []
        events = []
        for line in self.path.read_text().splitlines():
            match = re.match(r"\s*#\s*sram crc32\s+([0-9A-Fa-f]+)", line)
            if match:
                self.sram_crc = int(match.group(1), 16)
            if line.lstrip().startswith("#"):
                self.header.append(line.lstrip("# ").rstrip())
            body = line.split("#", 1)[0].split()
            if not body:
                continue
            start, count, names = int(body[0]), int(body[1]), body[2]
            mask = 0
            for name in names.split("+"):
                if name.startswith("P2:"):
                    continue
                mask |= BUTTON_BITS[name.upper()]
            events.append((start, count, mask))
        self.length = max((s + c for s, c, _ in events), default=0)
        self.pads = [0] * self.length
        for start, count, mask in events:
            for frame in range(start, start + count):
                self.pads[frame] |= mask

    def buttons(self, frame):
        return self.pads[frame] if frame < self.length else 0

    def save_name(self):
        """The battery image named in the header comments, if any."""
        for line in self.header:
            match = re.search(r"oracle/saves/([\w/.-]+\.srm)", line)
            if match:
                return match.group(1)
        return None


class Overlay:
    """A movie whose buttons are replaced over one span of frames.

    inputs: dict(start=, end=, pressed=[[frame, mask], ...]); frames in
    [start, end) hold only the listed buttons, others the movie's own."""

    def __init__(self, movie, inputs):
        self.movie, self.start, self.end = movie, inputs["start"], inputs["end"]
        self.pressed = {frame: mask for frame, mask in inputs["pressed"]}
        self.path, self.sram_crc, self.header = movie.path, movie.sram_crc, movie.header
        self.length = movie.length

    def buttons(self, frame):
        if self.start <= frame < self.end:
            return self.pressed.get(frame, 0)
        return self.movie.buttons(frame)

    def save_name(self):
        return self.movie.save_name()


def names(mask):
    return [name for name in BUTTONS if mask & BUTTON_BITS[name]]


def find_sram(movie):
    """The library battery image whose CRC-32 the movie names."""
    named = movie.save_name()
    candidates = [SAVES / named] if named and (SAVES / named).exists() else []
    candidates += sorted(SAVES.rglob("*.srm"))
    for path in candidates:
        if movie.sram_crc is None or zlib.crc32(path.read_bytes()) == movie.sram_crc:
            return path
    raise FileNotFoundError(f"No library save matches the CRC of {movie.path.name}")


# Sound-request log: C7:0004 (the driver's command entry, which reads
# $1E00-$1E03) is redirected through a stub in unused ROM (CD:FB00, $FF fill)
# that appends those four bytes to a ring, then jumps on to the original
# C7:0140. A SoundLog names where the ring and the callers' return addresses
# live. The WRAM log ($7F:1880 and $7F:1A00) is never written by the Guardian
# battle movie; check that again before trusting it elsewhere. The SRAM log
# uses the battery image's tail, which a power-on run without a save never
# writes.
SOUND_STUB = 0x0DFB00
SOUND_HOOK = 0x070004


class SoundLog:
    """A sound-request ring: its CPU addresses and where the oracle exposes them."""

    def __init__(self, memory, memory_base, log, callers, entries):
        self.memory = memory  # libretro memory id holding the ring
        self.memory_base = memory_base  # CPU address of that memory's first byte
        self.log = log  # CPU address: byte count, then 4-byte entries
        self.callers = callers  # CPU address: 4 bytes per entry
        self.entries = entries  # a power of two

    def offset(self, address):
        return address - self.memory_base

    def stub(self):
        def op(code, address):
            """A 65816 instruction with a 24-bit (long) operand."""
            return bytes((code, address & 0xFF, address >> 8 & 0xFF, address >> 16))

        mask = (self.entries * 4 - 1) & 0xFFFC
        return b"".join(
            [
                bytes((0x08, 0xC2, 0x30, 0x48, 0xDA)),  # php ; rep #$30 ; pha ; phx
                op(0xAF, self.log),
                bytes((0x29, mask & 0xFF, mask >> 8, 0xAA)),  # lda log ; and #mask ; tax
                op(0xAF, 0x7E1E00),
                op(0x9F, self.log + 4),  # lda $7E1E00 ; sta log+4,x
                op(0xAF, 0x7E1E02),
                op(0x9F, self.log + 6),  # lda $7E1E02 ; sta log+6,x
                bytes((0xA3, 0x06)),
                op(0x9F, self.callers),  # lda 6,s ; sta callers,x (return pc)
                bytes((0xA3, 0x08)),
                op(0x9F, self.callers + 2),  # lda 8,s ; sta callers+2,x (its bank)
                op(0xAF, self.log),
                bytes((0x18, 0x69, 0x04, 0x00)),  # lda log ; clc ; adc #4
                op(0x8F, self.log),  # sta log
                bytes((0xFA, 0x68, 0x28, 0x5C, 0x40, 0x01, 0xC7)),  # plx ; pla ; plp ; jml $C70140
            ]
        )


WRAM_SOUND_LOG = SoundLog(2, 0x7E0000, 0x7F1880, 0x7F1A00, 64)


def sound_trace_patches(rom=snes_rom(), where=WRAM_SOUND_LOG):
    """In-memory ROM patches that install the sound-request log."""
    data = Path(rom).read_bytes()
    code = where.stub()
    if data[SOUND_HOOK : SOUND_HOOK + 4] != bytes((0x4C, 0x40, 0x01, 0xEA)):
        raise ValueError("C7:0004 is not the expected JMP $0140")
    if any(b != 0xFF for b in data[SOUND_STUB : SOUND_STUB + len(code)]):
        raise ValueError("CD:FB00 is not unused ROM")
    return [(SOUND_STUB, code), (SOUND_HOOK, bytes((0x5C, 0x00, 0xFB, 0xCD)))]  # jml $CDFB00


def sound_requests(oracle, since, where=WRAM_SOUND_LOG):
    """Sound commands logged after byte count `since`: ([(b0, b1, b2, b3, caller)], new count).

    caller is the 24-bit return address of the JSL to C7:0004, minus one."""
    base = oracle.lib.retro_get_memory_data(where.memory)
    mask = where.entries * 4 - 1
    count = C.c_uint16.from_address(base + where.offset(where.log)).value
    if count < since or count - since > 0x400:
        return [], count  # power-on fill, then the boot clear: start counting here
    entries = []
    for at in range(since, count, 4):
        raw = C.string_at(base + where.offset(where.log) + 4 + (at & mask), 4)
        call = C.string_at(base + where.offset(where.callers) + (at & mask), 3)
        entries.append(tuple(raw) + (call[0] | call[1] << 8 | call[2] << 16,))
    return entries[-where.entries :], count


def start_oracle(movie, rom=snes_rom(), sound_trace=False):
    """Power on with the movie's battery image mounted."""
    oracle = SnesOracle(rom, patches=sound_trace_patches(rom) if sound_trace else ())
    if movie.sram_crc is not None:
        data = find_sram(movie).read_bytes()
        C.memmove(oracle.lib.retro_get_memory_data(0), data, len(data))
    return oracle


def step(oracle, mask):
    """One SNES frame with these JOY1 buttons, without the status snapshot."""
    oracle.keys = sum(1 << BUTTON[name] for name in names(mask))
    oracle.lib.retro_run()
    oracle.frame += 1
    oracle.keys = 0


def play(oracle, movie, frames=None):
    """Play the movie's next frames (from the oracle's current frame)."""
    end = movie.length if frames is None else min(movie.length, oracle.frame + frames)
    while oracle.frame < end:
        step(oracle, movie.buttons(oracle.frame))
