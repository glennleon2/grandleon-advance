"""Account original Epoch NMI work in isolated test-only ROM execution.

No instructions, per-frame budgets or traces from this tool enter the GBA ROM.
The resulting evidence separates NMI CPU work and DMA from scaler work.
"""

import gzip
import json
import struct
import toolpath  # noqa: F401
from epoch_scale_oracle import EpochScaleLeaf
from epoch_work_cycles import cost
from extract_assets import ROOT


class NmiLeaf(EpochScaleLeaf):
    def __init__(self, wram, entropy, marker):
        super().__init__(wram[:65536])
        self.bank7f[:] = wram[65536:]
        self.entropy = entropy
        self.entropy_at = 0
        self.marker = marker
        self.dma_cycles = 0

    def next(self, width=8):
        posted = width == 8 and self.bank == 0xC7 and self.pc == 4
        value = super().next(width)
        if posted:
            self.mem[0x1E00] = 0
        return value

    def read(self, address, width=16):
        if self.db == 0 and address in (0x4218, 0x4219):
            return 0
        # The script uses a long bank-00 access while DBR is $7E.
        if address == 0x2142:
            return self.marker
        return super().read(address, width)

    def write(self, address, value, width=16, hardware=False):
        if address == 0x420B and (self.db == 0 or hardware):
            self.dma_cycles += 8
            for channel in range(8):
                if value & (1 << channel):
                    at = 0x4300 + channel * 16
                    size = self.mem[at + 5] | self.mem[at + 6] << 8
                    self.dma_cycles += 8 + 8 * (size or 65536)
        return super().write(address, value, width, hardware)

    def checkpoint_entropy(self):
        if self.bank == 0xC3 and self.pc == 0x306 and self.db == 0:
            if self.entropy_at + 3 > len(self.entropy):
                raise AssertionError("Unspecified beam draw")
            self.a = int.from_bytes(self.entropy[self.entropy_at : self.entropy_at + 2], "little")
            carry = self.entropy[self.entropy_at + 2]
            self.entropy_at += 3
            self.p = (self.p & ~1) | carry
            self.nz(self.a, 16)
            self.mem[0x386:0x388] = struct.pack("<H", self.a)


def original_interrupt(wram, registers, entropy, marker, measure=False):
    snapshot = EpochScaleLeaf.snapshot(wram, registers)
    c = NmiLeaf(wram, entropy, marker)
    for name in ("a", "x", "y", "p", "s", "pc", "bank", "db", "dp"):
        setattr(c, name, getattr(snapshot, name))
    c.push(c.bank, 8)
    c.push(c.pc, 16)
    c.push(c.p, 8)
    c.bank = 0
    c.pc = 0xFF10
    c.p |= 4
    steps = c.steps()
    cycles = 0
    for instructions in range(200000):
        next(steps)
        if getattr(c, "did_rti", False):
            return c, cycles, instructions
        c.checkpoint_entropy()
        if measure:
            cycles += cost(c)
    raise AssertionError("Original NMI did not return")


def original_audio_events(frames, first, last, entropy, ports):
    trace = json.loads((ROOT / "build/re/native-epoch-source/trace.json").read_text())["frames"]
    result = bytearray()
    entropy_at = 0
    events = 0
    for frame in range(first, last):
        old = frames[frame]
        tasks = struct.unpack_from("<16H", old, 0x920)
        draws = entropy[entropy_at : entropy_at + 6] if 0x7F7D in tasks else b""
        entropy_at += len(draws)
        c, _, _ = original_interrupt(old, trace[frame]["cpu"], draws, ports[frame - first])
        result.append(len(c.audio))
        for command in c.audio:
            assert len(command) == 4, (frame, command)
            result.extend(command)
            events += 1
    return result, events


def run():
    from test_epoch_crash_logic import SPANS

    source = ROOT / "build/re/native-epoch-source"
    raw = gzip.decompress((source / "wram.bin.gz").read_bytes())
    trace = json.loads((source / "trace.json").read_text())["frames"]
    path = source / "entropy.bin"
    from epoch_entropy import recover

    entropy, _ = recover(source)
    path.write_bytes(entropy)
    entropy_at = 0
    marker = 3
    chosen = {
        r["frame"]
        for r in json.loads((ROOT / "build/epoch-scale-test/timing.json").read_text())["intervals"]
    }
    result = []
    for frame in range(31, 1743):
        a = raw[frame * 131072 : (frame + 1) * 131072]
        b = raw[(frame + 1) * 131072 : (frame + 2) * 131072]
        tasks = struct.unpack_from("<16H", a, 0x920)
        draws = entropy[entropy_at : entropy_at + 6] if 0x7F7D in tasks else b""
        entropy_at += len(draws)
        ip = int.from_bytes(a[0xB20:0xB22], "little")
        if a[ip] == 0xF5 and a[0xB20:0xB22] != b[0xB20:0xB22]:
            marker = a[ip + 1]
        if frame not in chosen:
            continue
        c, cycles, instructions = original_interrupt(a, trace[frame]["cpu"], draws, marker, True)
        mismatches = [
            (hex(at), c.mem[at], b[at])
            for start, n in SPANS
            for at in range(start, start + n)
            if c.mem[at] != b[at]
        ]
        result.append(
            dict(
                frame=frame,
                cpu_cycles=cycles,
                dma_cycles=c.dma_cycles,
                instructions=instructions,
                mismatches=mismatches[:8],
            )
        )
        if len(result) % 40 == 0:
            print("Original NMI intervals", len(result), flush=True)
    out = ROOT / "build/epoch-scale-test/nmi-timing.json"
    out.write_text(json.dumps(result, indent=2) + "\n")
    print(
        "Original NMI intervals",
        len(result),
        "with mismatches",
        sum(bool(v["mismatches"]) for v in result),
        flush=True,
    )


if __name__ == "__main__":
    run()
