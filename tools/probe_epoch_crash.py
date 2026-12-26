"""Retain original FF26 state and PPU inputs for the fully native replacement."""

import gzip
import hashlib
import json
import struct
from extract_assets import ROOT, read_rom
from extract_sequence_streams import Capture, CONFIG
from snes_ppu import Frame
from snes_state import blocks
from snes_frame_converter import analyse_frame, choose_sources, black_lines
from roms import snes_rom


def run():
    out = ROOT / "build/re/native-epoch-source"
    out.mkdir(parents=True, exist_ok=True)
    rom_path = snes_rom()
    rom = read_rom(rom_path)
    spec = next(s for s in json.loads(CONFIG.read_text())["streams"] if s["selector"] == "26")
    capture = Capture(rom_path, spec, {})
    capture.begin()
    start = None
    records = []
    views = []
    try:
        with (
            gzip.open(out / "wram.bin.gz", "wb") as wr,
            gzip.open(out / "vram.bin.gz", "wb") as vr,
            gzip.open(out / "ppu.bin.gz", "wb") as pp,
        ):
            for _ in range(6500):
                s = capture.step()
                w = s.wram
                if start is None:
                    if not capture.started(w):
                        continue
                    start = capture.run.oracle.frame
                    (out / "entry.wram").write_bytes(w)
                i = capture.run.oracle.frame - start
                wr.write(w)
                vr.write(s.vram)
                pp.write(s.oam + struct.pack("<256H", *s.cgram))
                p = Frame(s, rom, None)
                snapshot = blocks(capture.run.buf.raw)
                registers = struct.unpack(">BB7H", snapshot["REG"])
                views.append(analyse_frame(s, rom, capture.run.oracle.video))
                row = dict(
                    frame=i,
                    tick=int.from_bytes(w[8:10], "little"),
                    brightness=w[0x38D],
                    tasks=list(struct.unpack_from("<16H", w, 0x920)),
                    hooks=list(struct.unpack_from("<8H", w, 0x940)),
                    a=list(struct.unpack_from("<32H", w, 0xA00)),
                    b=list(struct.unpack_from("<32H", w, 0xB00)),
                    marker=w[0x38A],
                    command=list(w[0x1E00:0x1E04]),
                    regs=list(p.lines[100]["regs"]),
                    m7=list(p.lines[100]["m7"]),
                    cpu=dict(zip(("pb", "db", "p", "a", "d", "s", "x", "y", "pc"), registers)),
                    cpu_clock=list(struct.unpack_from(">3i", snapshot["CPU"])),
                    ppu=s.ppu,
                    dma=s.dma,
                    black_lines=sorted(black_lines(capture.run.oracle.video)),
                )
                # Large byte arrays already live in the binary PPU trace.
                row["ppu"] = {k: v for k, v in row["ppu"].items() if isinstance(v, int)}
                records.append(row)
                if i in (
                    0,
                    20,
                    21,
                    22,
                    23,
                    24,
                    25,
                    26,
                    27,
                    28,
                    29,
                    30,
                    45,
                    100,
                    300,
                    500,
                    600,
                    900,
                    1100,
                    1200,
                    1500,
                    1700,
                    1740,
                ):
                    capture.run.oracle.save(out / f"frame-{i:04d}")
                if capture.finished(w, capture.run.oracle.frame, start):
                    break
            else:
                raise AssertionError("Original FF26 did not finish")
    finally:
        capture.close()
    sources, bottoms = choose_sources(views)
    for row, src, bottom in zip(records, sources, bottoms):
        row["crop"] = src
        row["bottom"] = bottom
    result = dict(source_rom_sha256=hashlib.sha256(rom).hexdigest(), frames=records)
    (out / "trace.json").write_text(json.dumps(result, indent=2) + "\n")
    print("Original Epoch frames", len(records), flush=True)
    print(
        [
            (r["frame"], r["tick"], r["brightness"], r["marker"], r["tasks"])
            for r in records
            if r["frame"] < 35 or r["frame"] % 100 == 0
        ],
        flush=True,
    )


if __name__ == "__main__":
    run()
