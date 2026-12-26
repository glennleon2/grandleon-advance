"""Recover only beam-dependent random inputs, never star positions per frame.

The 65816 beam latch has no equivalent on GBA. Native stars still execute the
source motion/projection; this small input tape reproduces the old deterministic
source capture's entropy. Every inferred carry is checked against source OAM.
"""

import gzip
from pathlib import Path
from snes_leaf import OverlayLeaf, get, seed_memory


def axis(v, depth, centre, carry):
    n = v << 8
    if n & 0x8000:
        n = (-n) & 65535
    q = ((n // depth if depth else 65535) & 255) >> 1
    if v & 128:
        q = (-q) & 255
    t = q + centre + carry
    return t & 255, int(t > 255)


def recover(directory):
    data = gzip.decompress((Path(directory) / "low-trace.bin.gz").read_bytes())
    frames = [data[i : i + 0x3000] for i in range(0, len(data), 0x3000)]
    first = frames[22]
    tape = bytearray()
    for y in range(0, 512, 4):
        for value in (first[0xC00 + y], first[0xC01 + y], first[0xE00 + y]):
            tape.extend((value, 0))
    tape[-2] = first[0x386]  # The final draw's unmasked value also survives as RNG state.
    events = 0
    patch = 0x30
    for i in range(22, 1733):
        old, new = frames[i : i + 2]
        w = seed_memory()
        w[:0x3000] = old
        w[0x582E] = patch
        c = OverlayLeaf(w)
        c.bank = 0xC3
        c.dp = 0xA00
        c.run(0xB03)
        c.bank = 0xC3
        c.dp = 0xB00
        c.run(0xB03)
        w = c.mem
        patch = w[0x582E]
        velocity, dx, dy = w[0xB00], w[0xB02], w[0xB04]
        planet = any(get(old, 0x920 + k) == 0x56EB for k in range(0, 32, 2))
        start = 0  # 380B resets the cursor before the task list.
        for y in range(start, 512, 4):
            a = (velocity + old[0xE00 + y]) & 255
            if not velocity & 128:
                carry = int(a >= 127)
                respawn = not ((a - 127) & 128)
            else:
                carry = int(velocity + old[0xE00 + y] > 255)
                respawn = bool(a & 128)
            options = []
            for entropy_carry in (0, 1) if respawn else (carry,):
                depth_sum = (a & 127) + 128 + entropy_carry
                depth = depth_sum & 255
                carry_depth = int(depth_sum > 255)
                rx = (new[0xC00 + y] - dx - carry_depth) & 255 if respawn else old[0xC00 + y]
                xx = rx + dx + carry_depth
                xxcarry = int(xx > 255)
                xx &= 255
                ry = (new[0xC01 + y] - dy - xxcarry) & 255 if respawn else old[0xC01 + y]
                yy = ry + dy + xxcarry
                cc = int(yy > 255)
                yy &= 255
                tile = 0x60 + ((depth >> 3) & 15)
                ox, cc = axis(xx, depth, 128, cc)
                oy, cc = axis(yy, depth, 112, cc)
                attr = 0x32 if w[0x582E] == 0x30 and (tile - 0x68) & 128 else 2
                motion = (xx, yy, a & 127) == (new[0xC00 + y], new[0xC01 + y], new[0xE00 + y])
                oam = (planet and y < 108) or (ox, oy, tile, attr) == tuple(
                    new[0x700 + y : 0x704 + y]
                )
                if motion and oam:
                    options.append((rx, ry, entropy_carry))
            if not options:
                raise AssertionError(("star mismatch", i, y, velocity, a))
            if respawn:
                rx, ry, carry = options[0]
                tape.extend((rx, 0, ry, carry))
                events += 1
    return bytes(tape), events


if __name__ == "__main__":
    data, n = recover(Path(__file__).resolve().parents[1] / "build/re/native-lavos-source")
    print("beam-dependent entropy:", len(data), "bytes, respawns:", n)
