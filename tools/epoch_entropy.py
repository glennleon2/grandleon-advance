"""Recover source beam-RNG samples; WRAM-only lightning RNG remains native.

Only the first draw's masked shake bits are observable. The second draw's
16-bit seed is recovered by inverting the deterministic WRAM-only draws and
checking all four lightning selections plus the resulting source RNG state.
"""

import gzip
import struct
from pathlib import Path
import numpy as np
from extract_assets import ROOT
from snes_leaf import OverlayLeaf


def word(w, a):
    return w[a] | w[a + 1] << 8


class ScriptLeaves(OverlayLeaf):
    def next(self, width=8):
        if width == 8 and self.bank == 0x7E and self.pc == 0x37F3:
            # Script CALL has already stored its target at global $00F0.
            # Entry6's four leaves do not change the script instruction pointer.
            self.pc += 1
            return 0x6B
        return super().next(width)


def script_f0(old, tasks):
    c = ScriptLeaves(bytes(old[:65536]))
    stop = tasks.index(0x8079)
    for task in tasks[:stop]:
        if task in (0x3749, 0x3754):
            c.bank = 0xC3
            c.db = 0
            c.dp = 0xA00 if task == 0x3749 else 0xB00
            c.run(0xB03)
    return word(c.mem, 0xF0)


def rng16(a, c, x, seed, f0, f2, f4, tick, p37, p3c, p3d):
    a = np.asarray(a, dtype=np.uint32)
    c = np.asarray(c, dtype=np.uint32)
    nc = a >> 15
    a = ((a << 1) | c) & 65535
    c = nc
    t = a + seed + c
    a = t & 65535
    c = t >> 16
    seed = a
    t = x + seed + c
    a = t & 65535
    c = t >> 16
    t = a + tick + c
    a = t & 65535
    c = t >> 16
    c = (a >= p37).astype(np.uint32)
    t = a + p3c + c
    a = t & 65535
    c = t >> 16
    t = a + 65536 - p3d - (1 - c)
    a = t & 65535
    c = t >> 16
    t = a + seed + c
    a = t & 65535
    c = t >> 16
    t = a + f0 + c
    a = t & 65535
    c = t >> 16
    a ^= f2
    t = a + f4 + c
    a = t & 65535
    c = t >> 16
    t = a + 65536 - p3d - (1 - c)
    return t & 65535, t >> 16


def rng8(a, c, x, seed, f0, f2, f4, tick, p37, p3c, p3d):
    a = np.asarray(a, dtype=np.uint32)
    c = np.asarray(c, dtype=np.uint32)
    nc = a >> 7
    a = ((a << 1) | c) & 255
    c = nc
    t = a + (seed & 255) + c
    a = t & 255
    c = t >> 8
    seed = a
    t = (x & 255) + seed + c
    a = t & 255
    c = t >> 8
    t = a + (tick & 255) + c
    a = t & 255
    c = t >> 8
    c = (a >= (p37 & 255)).astype(np.uint32)
    t = a + (p3c & 255) + c
    a = t & 255
    c = t >> 8
    t = a + 256 - (p3d & 255) - (1 - c)
    a = t & 255
    c = t >> 8
    t = a + seed + c
    a = t & 255
    c = t >> 8
    t = a + (f0 & 255) + c
    a = t & 255
    c = t >> 8
    a ^= f2 & 255
    t = a + (f4 & 255) + c
    a = t & 255
    c = t >> 8
    t = a + 256 - (p3d & 255) - (1 - c)
    return t & 255, t >> 8


def recover(directory=None):
    directory = Path(directory or ROOT / "build/re/native-epoch-source")
    data = gzip.decompress((directory / "wram.bin.gz").read_bytes())
    size = 131072
    frames = [memoryview(data)[i : i + size] for i in range(0, len(data), size)]
    overlay = (ROOT / "build/generated/sequence_overlay.bin").read_bytes()
    base = bytearray(65536)
    base[0x3000 : 0x3000 + len(overlay)] = overlay
    picks = np.array([word(base, 0x80E1 + i) for i in (0, 2, 4, 6)], dtype=np.uint32)
    glow = (base[0x8109] - 1) * 4
    glow_y = base[0x819B + 4]
    glow_y = glow_y - 256 if glow_y & 128 else glow_y
    tape = bytearray()
    events = 0
    ambiguities = 0
    for i in range(31, 1743):
        old, new = frames[i : i + 2]
        tasks = struct.unpack_from("<16H", new, 0x950)
        if 0x7F7D not in tasks:
            continue
        shake = (word(new, 0x46) - 168) & 65535
        assert shake & ~word(old, 0x4A) == 0, (i, shake, word(old, 0x4A))
        delta = new[0x701 + glow] - glow_y - word(new, 0x46) - 18
        assert delta in (0, 1, 2), (i, delta, glow, glow_y)
        final = word(new, 0x386)
        if 0x8079 not in tasks:
            candidates = np.array([final], dtype=np.uint32)
        else:
            slot = tasks.index(0x8079) * 2
            f0 = script_f0(old, tasks)
            f2 = word(new, 0xF2)
            f4 = word(new, 0xF4)
            tick = word(new, 8)
            p37 = word(new, 0x2137)
            p3c = word(new, 0x213C)
            p3d = word(new, 0x213D)
            seeds = np.arange(65536, dtype=np.uint32)
            r1, c1 = rng16(0x8079, 0, slot, seeds, f0, f2, f4, tick, p37, p3c, p3d)
            sel1 = r1 & 6
            v1 = picks[sel1 >> 1]
            keep = v1 == word(new, 0x810A)
            seeds, r1, c1, sel1, v1 = (a[keep] for a in (seeds, r1, c1, sel1, v1))
            r2, c2 = rng16(v1, c1, sel1, r1, v1, f2, f4, tick, p37, p3c, p3d)
            sel2 = r2 & 6
            v2 = picks[sel2 >> 1]
            keep = (v2 == word(new, 0x810E)) & ((r2 >> 8) == (final >> 8))
            seeds, r2, c2, sel2, v2 = (a[keep] for a in (seeds, r2, c2, sel2, v2))
            r3, c3 = rng8(0x38, c2, sel2, r2, (v2 & 0xFF00) | 0x38, f2, f4, tick, p37, p3c, p3d)
            sel3 = r3 & 0x18
            wanted3 = [
                n
                for n in (0, 8, 16, 24)
                if bytes(new[0x8112:0x8114]) == bytes(base[0x80E9 + n : 0x80EB + n])
                and ((base[0x80EB + n] + 0x38) & 255) == new[0x8114]
            ]
            keep = np.isin(sel3, wanted3)
            seeds, r2, r3, sel3, v2 = (a[keep] for a in (seeds, r2, r3, sel3, v2))
            c3 = np.array(
                [int(base[0x80EB + int(n) + 4] + 0x38 > 255) for n in sel3], dtype=np.uint32
            )
            r4, c4 = rng8(0xC0, c3, sel3 + 8, r3, (v2 & 0xFF00) | 0xC0, f2, f4, tick, p37, p3c, p3d)
            sel4 = r4 & 0x18
            wanted4 = [
                n
                for n in (0, 8, 16, 24)
                if bytes(new[0x811A:0x811C]) == bytes(base[0x80E9 + n : 0x80EB + n])
                and ((base[0x80EB + n] + 0xC0) & 255) == new[0x811C]
            ]
            keep = np.isin(sel4, wanted4) & (r4 == (final & 255))
            candidates = seeds[keep]
        candidates = [int(v) for v in candidates if delta - (int(v) & 1) in (0, 1)]
        assert candidates, ("No source entropy solution", i, hex(final), delta)
        ambiguities += len(candidates) > 1
        value = candidates[0]
        carry = delta - (value & 1)
        tape.extend(struct.pack("<HBHB", shake, 0, value, carry))
        events += 2
    return bytes(tape), dict(draws=events, ambiguous_frames=ambiguities)


if __name__ == "__main__":
    data, report = recover()
    p = ROOT / "build/re/native-epoch-source/entropy.bin"
    p.write_bytes(data)
    print(len(data), report, flush=True)
