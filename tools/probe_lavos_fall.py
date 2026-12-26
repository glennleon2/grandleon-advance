"""Retain original-ROM FF24 state for native logic/presentation comparison."""

import gzip
import hashlib
import json
import struct
from extract_assets import ROOT, read_rom
from extract_sequence_streams import Capture
from snes_ppu import Frame
from roms import snes_rom


def run():
    out = ROOT / "build/re/native-lavos-source"
    out.mkdir(parents=True, exist_ok=True)
    c = Capture(snes_rom(), {"selector": "24"}, {})
    c.begin()
    start = None
    records = []
    last_vram = None
    resources = []
    try:
        with gzip.open(out / "low-trace.bin.gz", "wb") as trace:
            for _ in range(2400):
                s = c.step()
                w = s.wram
                if start is None:
                    if not c.started(w):
                        continue
                    start = c.run.oracle.frame
                    (out / "entry.wram").write_bytes(w)
                i = c.run.oracle.frame - start
                trace.write(w[:0x3000])
                p = Frame(s, read_rom(), None)
                line = p.lines[100]
                row = dict(
                    frame=i,
                    tick=int.from_bytes(w[8:10], "little"),
                    brightness=w[0x38D],
                    pages=list(struct.unpack_from("<16H", w, 0xA00))
                    + list(struct.unpack_from("<16H", w, 0xB00)),
                    m7=line["m7"],
                    regs=list(line["regs"]),
                    oam_sha256=hashlib.sha256(s.oam).hexdigest(),
                    palette=list(s.cgram),
                )
                records.append(row)
                if s.vram != last_vram:
                    name = f"vram-{i:04d}.bin"
                    (out / name).write_bytes(s.vram)
                    resources.append(
                        dict(frame=i, file=name, sha256=hashlib.sha256(s.vram).hexdigest())
                    )
                    last_vram = s.vram
                if i in (0, 45, 76, 77, 78, 120, 300, 600, 900, 1200, 1500, 1700):
                    c.run.oracle.save(out / f"frame-{i:04d}")
                if c.finished(w, c.run.oracle.frame, start):
                    break
            else:
                raise AssertionError("FF24 did not finish")
    finally:
        c.close()
    (out / "trace.json").write_text(
        json.dumps(dict(frames=records, resources=resources), indent=2) + "\n"
    )
    print("frames", len(records), "VRAM versions", len(resources))
    print(
        [
            (r["frame"], r["tick"], r["brightness"], r["m7"])
            for r in records
            if r["frame"] % 150 == 0
        ]
    )


if __name__ == "__main__":
    run()
