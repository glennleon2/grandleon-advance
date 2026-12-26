"""Capture scripted C3 sequences as GBA display streams, one per FF selector.

data/sequence-streams.json lists what to capture. The unmodified USA ROM runs on
the pinned SNES oracle from a field state; the running script is patched to issue
the selector's FF call, and tools/snes_frame_converter.py converts each displayed frame.
Only non-interactive sequences belong here: a stream cannot answer a controller.
"""

from __future__ import annotations
import argparse
import ctypes as C
import hashlib
import json
import struct
from pathlib import Path

from extract_assets import ROOT, read_rom
from snes_frame_converter import (
    AUDIO_COMMANDS,
    Converter,
    Frame,
    OP_AUDIO,
    OP_END,
    Pool,
    Run,
    analyse_frame,
    audio_commands,
    black_lines,
    choose_sources,
)
from stream_storage import coalesce_uploads, encode_stream
from sequence_field import FieldOverlay
from sequence_raster import compact_stream
from sequence_storage import prune_pool
from stream_relative_raster import playback_limits, relative_rasters
from lavos_stream_reference import packet_end
from ending_text import EndingText
from event_services import FF_TABLE
from roms import snes_rom

CONFIG = ROOT / "data/sequence-streams.json"
CAPTURED_POOL = "seq_captured_pool.bin"
CAPTURE_MANIFEST = "sequence-captures.json"
START_STATE = ROOT / "build/oracle/bedroom-free.state"
OBJECT_PC, OBJECT_KIND = 0x1180, 0x1100
SCRIPT_BODY = 0x12001  # C0/5AA3 fetches opcodes from 7F:2001,X
LOCAL_MARKER = 0x10200 + 0x1C  # script local 0E, which the wait loop reads $2142 into


def admitted(specs):
    selectors = {
        f"{i:02X}"
        for i, row in enumerate(FF_TABLE)
        if row["consumer"] == "captured sequence stream"
    }
    result = [spec for spec in specs if spec["selector"] in selectors]
    if {s["selector"] for s in result} != selectors or len(result) != len(selectors):
        raise ValueError("The capture catalog must define each admitted sequence once")
    return result


def select(specs, only=None):
    """The admitted captures, or the ones a trial names."""
    if only is None:
        return admitted(specs)
    return [spec for spec in specs if spec["selector"] in only]


def captured_file(out, selector):
    return out / f"seq_stream_{selector.lower()}.absolute.bin"


def card_file(out, selector):
    return out / f"seq_card_{selector.lower()}.bin"


def source_config(specs, selected):
    required = {s["selector"] for s in selected} | {s["after"] for s in selected if "after" in s}
    return [s for s in specs if s["selector"] in required]


def terminal_pixels(oracle, top):
    """Extract the still ending card at original 15-bit color depth."""
    width, height, pitch, raw = oracle.video
    if width not in (256, 512) or height not in (224, 448):
        raise ValueError(f"Unexpected original card size {width}x{height}")
    sx, sy = width // 256, height // 224
    pixels = []
    for y in range(top, top + 160):
        for x in range(8, 248):
            p = y * sy * pitch + x * sx * (4 if oracle.pixel_format == 1 else 2)
            if oracle.pixel_format == 1:
                b, g, r = (v >> 3 for v in raw[p : p + 3])
            else:
                color = raw[p] | raw[p + 1] << 8
                is_565 = oracle.pixel_format == 2
                r = (color >> (11 if is_565 else 10)) & 31
                g = (color >> (6 if is_565 else 5)) & 31
                b = color & 31
            pixels.append(r | g << 5 | b << 10)
    return struct.pack(f"<{len(pixels)}H", *pixels)


class Capture:
    """One deterministic oracle pass: the same pokes give the same frames."""

    def __init__(self, rom_path, spec, carried):
        self.spec = spec
        self.selector = int(spec["selector"], 16)
        self.run = Run(rom_path)
        self.run.oracle.run(1)
        self.run.oracle.load(START_STATE)
        self.run.oracle.run(2)
        self.ram = self.run.oracle.lib.retro_get_memory_data(2)
        self.read_script(self.run.oracle.wram())
        self.carried = carried
        self.issued = False
        self.ended_at = None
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
        prefix = bytes.fromhex(self.spec.get("staged_arrival", ""))
        for pc in self.pcs:
            self.poke(SCRIPT_BODY + pc, prefix + bytes((0xFF, self.selector, 0xB2)))
        self.issued = True

    def begin(self):
        song, marker = self.spec.get("song"), self.spec.get("marker")
        enter = self.spec.get("enter")
        if enter:
            # Use the real room's VRAM. Let its script issue the call, or
            # inject at that room's active script PCs after the fade-in.
            self.poke(0x10000, (int(enter["story"], 16),))
            scene = int(enter["scene"], 16)
            x, y = enter.get("tile", (8, 8))
            for pc in self.pcs:
                self.poke(SCRIPT_BODY + pc, (0xE0, scene & 255, scene >> 8, x, y))
            self.issued = not enter.get("inject")
            return
        for address, value in self.carried.items():
            self.poke(int(address, 16), (value,))
        if song is None:
            self.issue()
            return
        song = int(song, 16)
        if marker is None:
            for pc in self.pcs:
                self.poke(SCRIPT_BODY + pc, (0xEA, song, 0xFF, self.selector, 0xB2))
            self.issued = True
            return
        # EA song; loop: 48 local=$2142; AD 01 wait; 11 back to the 48.
        for pc in self.pcs[:1]:
            self.poke(
                SCRIPT_BODY + pc, (0xEA, song, 0x48, 0x42, 0x21, 0x00, 0x0E, 0xAD, 0x01, 0x11, 0x08)
            )
        for pc in self.pcs[1:]:
            self.poke(SCRIPT_BODY + pc, (0xB2,))

    def step(self):
        state = self.run.step()
        wram = state.wram
        enter = self.spec.get("enter")
        if not self.issued and enter and enter.get("inject"):
            if (
                struct.unpack_from("<H", wram, 0x100)[0] == int(enter["scene"], 16)
                and wram[0x118:0x11A] == b"\x00\x0f"
            ):
                self.read_script(wram)
                self.issue()
        marker = self.spec.get("marker")
        if not self.issued and marker is not None:
            if self.marker_at is None and (wram[LOCAL_MARKER] & 15) >= marker:
                self.marker_at = self.run.oracle.frame
            if (
                self.marker_at is not None
                and self.run.oracle.frame
                >= self.marker_at + self.spec.get("after_marker_frames", 0)
            ):
                self.issue()
        return state

    def started(self, wram):
        # FF9B runs C0/260E, which enters C3 with $85 rather than its own operand.
        return self.issued and wram[0x384] == int(self.spec.get("c3", self.spec["selector"]), 16)

    def finished(self, wram, frame, start):
        if frame <= start + 20:
            return False
        if "frames" in self.spec:
            return frame >= start + self.spec["frames"] - 1
        if "staged_arrival" in self.spec:
            # A different destination replaces the caller's script packet.
            request = bytes.fromhex(self.spec["staged_arrival"]) + bytes((0xFF, self.selector))
            at = SCRIPT_BODY + self.first_pc
            return wram[at : at + len(request)] != request
        if bytes(wram[SCRIPT_BODY + self.first_pc : SCRIPT_BODY + self.first_pc + 3]) == bytes(
            self.original
        ):
            return True
        if wram[0x384] == 2:
            return True
        hold = self.spec.get("hold_after_zero")
        if hold is not None and wram[0x384] == 0:
            self.ended_at = self.ended_at or frame
            return frame >= self.ended_at + hold
        return False

    def close(self):
        self.run.close()


def locate(rom_path, rom, spec, carried, *, display=True):
    capture = Capture(rom_path, spec, carried)
    capture.begin()
    frames, start, terminal, keep = [], None, None, {}
    stride = spec.get("stride", 1)
    for _ in range(spec.get("limit", 24000)):
        state = capture.step()
        wram = state.wram
        if start is None:
            if not capture.started(wram):
                continue
            start = capture.run.oracle.frame
        if display:
            index = capture.run.oracle.frame - start
            if terminal is None and "terminal_crop_top" in spec and wram[0x384] == 0:
                terminal = index
            if index % stride == 0:
                frames.append(analyse_frame(state, rom, capture.run.oracle.video))
        if capture.finished(wram, capture.run.oracle.frame, start):
            for address in spec.get("carry", ()):
                keep[address] = wram[int(address, 16)]
            break
    else:
        capture.close()
        raise ValueError(f"FF{spec['selector']} did not end within its frame limit")
    end = capture.run.oracle.frame
    card = None
    if display and spec.get("terminal_bitmap"):
        if terminal is None:
            raise ValueError(f"FF{spec['selector']} did not reach its terminal screen")
        card = terminal_pixels(capture.run.oracle, spec["terminal_crop_top"])
        if not spec.get("terminal_audio"):
            end = start + terminal - 1
    capture.close()
    sources, bottoms = choose_sources(frames) if display else (None, None)
    if terminal is not None:
        top = spec["terminal_crop_top"]
        first = (terminal + stride - 1) // stride
        sources[first:] = [list(range(top, top + 160))] * (len(sources) - first)
    return start, end, sources, bottoms, keep, terminal, card


def convert(rom_path, rom, spec, carried, pool):
    live_field = spec.get("live_field", False)
    start, end, sources, bottoms, keep, terminal, card = locate(
        rom_path, rom, spec, carried, display=not live_field
    )
    if live_field:
        sources = [range(32, 192)] * (end - start + 1)
        bottoms = [224] * len(sources)
    capture = Capture(rom_path, spec, carried)
    capture.begin()
    converter = FieldOverlay() if live_field else Converter(ending_text=EndingText(rom))
    converter.pool = pool
    stream, previous, last_audio, frames = bytearray(), None, [None], 0
    stride, pending = spec.get("stride", 1), []
    allowed_audio = AUDIO_COMMANDS | {0x18, 0x19} if spec.get("include_sfx") else AUDIO_COMMANDS
    while capture.run.oracle.frame < end:
        state = capture.step()
        frame = capture.run.oracle.frame
        if frame >= start:
            index = frame - start
            pending += audio_commands(state, previous, last_audio, allowed_audio)
            # A skipped frame's sound requests go out with the next shown frame.
            if index % stride == 0:
                if card is not None and index >= terminal:
                    stream += bytes(value for command in pending for value in (OP_AUDIO, *command))
                    stream.append(OP_END)
                else:
                    stream += converter.convert(
                        Frame(state, rom, previous),
                        sources[frames],
                        bottoms[frames],
                        pending,
                        len(stream),
                        black_lines(capture.run.oracle.video)
                        if spec.get("oracle_blank", True)
                        else (),
                    )
                frames += 1
                pending = []
        previous = state
    capture.close()
    if pending:
        # Apply commands from the final skipped frames before releasing the
        # stream. They cannot be deferred to a frame after the handoff.
        stream[-1:] = bytes(value for command in pending for value in (OP_AUDIO, *command)) + bytes(
            [OP_END]
        )
    reset_at = (
        0
        if spec.get("reset_while_playing")
        else (terminal + stride - 1) // stride
        if terminal is not None
        else frames
    )
    return bytes(stream), frames, keep, converter, reset_at, card


def shared_prefix(first, second):
    """Stop at the last identical frame packet, with identical decode history."""
    offset = 0
    while offset + 4 <= min(len(first), len(second)):
        (header,) = struct.unpack_from("<I", first, offset)
        end = packet_end(header, offset)
        if first[offset:end] != second[offset:end]:
            break
        offset = end
    return offset


def capture_streams(rom_path, out, only=None):
    """Play each sequence on the oracle; store its frames with op 4 rasters only."""
    rom = read_rom(rom_path)
    config = json.loads(CONFIG.read_text())
    pool, carried, rows, runs, streams = Pool(), {}, [], {}, []
    specs = {spec["selector"]: spec for spec in config["streams"]}
    selected = select(specs.values(), only)
    out.mkdir(parents=True, exist_ok=True)
    for spec in selected:
        selector = spec["selector"]
        dependency = spec.get("after")
        if dependency and dependency not in carried:
            _, _, _, _, carried[dependency], _, _ = locate(
                rom_path, rom, specs[dependency], {}, display=False
            )
        stream, frames, keep, converter, reset_at, card = convert(
            rom_path, rom, spec, carried.get(dependency, {}), pool
        )
        if card is not None:
            card_file(out, selector).write_bytes(card)
        carried[selector] = keep
        print(f"FF{selector}: {frames} frames, {len(stream)} stream bytes", flush=True)
        streams.append((spec, stream))
        rows.append(
            dict(
                selector=selector,
                frames=frames,
                stream_bytes=len(stream),
                hold=spec.get("hold", spec.get("hold_after_zero") is not None),
                stride=spec.get("stride", 1),
                reset_at=reset_at,
                card=card is not None,
                stats=converter.stats,
                issues=converter.issues,
            )
        )
    pool_bytes = b"".join(pool.data)
    for spec, stream in streams:
        packed, pool_bytes, _ = coalesce_uploads(
            stream, pool_bytes, upload_cap=1 << 20, shared_runs=runs
        )
        if spec.get("compact_raster"):
            packed = compact_stream(packed)
        captured_file(out, spec["selector"]).write_bytes(packed)
    (out / CAPTURED_POOL).write_bytes(pool_bytes)
    record = dict(rom_sha256=hashlib.sha256(rom).hexdigest(), streams=rows)
    (out / CAPTURE_MANIFEST).write_text(json.dumps(record, indent=2) + "\n")


def encode_streams(out, only=None):
    """Compress the captured streams, with relative rasters except where playback
    catches up (tools/checks/stream_catch_up.py)."""
    record = json.loads((out / CAPTURE_MANIFEST).read_text())
    specs = json.loads(CONFIG.read_text())["streams"]
    encoded, cards = {}, {}
    for row in record["streams"]:
        selector = row["selector"]
        catch_up, cycles = playback_limits(selector)
        packed, row["relative_rasters"] = relative_rasters(
            captured_file(out, selector).read_bytes(), keep_absolute=catch_up, frame_cycles=cycles
        )
        encoded[selector] = encode_stream(packed, set(), max_frame=8188)
        if row.pop("card"):
            cards[selector] = card_file(out, selector).read_bytes()
    pool, pool_report = prune_pool(encoded, (out / CAPTURED_POOL).read_bytes())
    emit_catalog(
        out,
        specs,
        select(specs, only),
        record["streams"],
        encoded,
        pool,
        record["rom_sha256"],
        cards=cards,
        pool_report=pool_report,
    )


def emit_catalog(
    out,
    specs,
    selected,
    rows,
    encoded,
    pool_bytes,
    rom_sha,
    asset_dir=None,
    cards=None,
    pool_report=None,
):
    """Link identical sequence prefixes once, while each branch keeps its own tail."""
    out.mkdir(parents=True, exist_ok=True)
    asset_dir = asset_dir or out
    cards = cards or {}
    assembly = [
        "@ Generated by tools/extract_sequence_streams.py; local use only.",
        '.section .rodata.sequence_streams,"a",%progbits',
    ]
    body, first_spans = [], {}
    by_selector = {s["selector"]: s for s in selected}
    parents = {s.get("share_prefix") for s in selected}
    for row in rows:
        selector = row["selector"]
        parent = by_selector[selector].get("share_prefix")
        stored = encoded[selector]
        prefix = (
            shared_prefix(stored, encoded[parent])
            if parent in encoded and selector not in parents
            else 0
        )
        row["shared_prefix_bytes"] = prefix
        row["stored_bytes"] = len(stored) - prefix
        name = f"seq_stream_{selector.lower()}.bin"
        (out / name).write_bytes(stored[prefix:])
        symbol = f"ctSeqStream{selector}"
        if prefix:
            first_spans[selector] = (
                f"ctSeqStream{parent},ctSeqStream{parent}+{prefix},{symbol},{symbol}End"
            )
        else:
            first_spans[selector] = f"{symbol},{symbol}End,0,0"
        body += [
            ".balign 4",
            f".global {symbol}",
            f"{symbol}:",
            f'.incbin "{(asset_dir / name).as_posix()}"',
            f".global {symbol}End",
            f"{symbol}End:",
        ]
    (out / "seq_stream_pool.bin").write_bytes(pool_bytes)
    assembly += [
        ".balign 32",
        ".global ctSeqStreamPool",
        "ctSeqStreamPool:",
        f'.incbin "{(asset_dir / "seq_stream_pool.bin").as_posix()}"',
    ] + body
    table = [
        "/* Generated by tools/extract_sequence_streams.py. */",
        '#include "sequence_stream.h"',
    ]
    for row in rows:
        symbol = f"ctSeqStream{row['selector']}"
        table.append(f"extern const uint8_t {symbol}[],{symbol}End[];")
        if row["selector"] in cards:
            table.append(f"extern const uint32_t ctSeqCard{row['selector']}[];")
    table.append("extern const uint8_t ctSeqStreamPool[];")
    table.append("const CtSequenceStream ct_sequence_streams[] = {")
    for row in rows:
        span = first_spans[row["selector"]]
        picture = "ctSeqCard" + row["selector"] if row["selector"] in cards else "0"
        field = int(by_selector[row["selector"]].get("live_field", False))
        table.append(
            f"    {{{span},{picture},{row['frames']},{row['reset_at']},0x{row['selector']},{int(row['hold'])},{row['stride']},{field}}},"
        )
    table += [
        "};",
        "const unsigned ct_sequence_stream_count=sizeof(ct_sequence_streams)/sizeof(ct_sequence_streams[0]);",
        "const uint8_t *const ct_sequence_stream_pool=ctSeqStreamPool;",
    ]
    (out / "sequence_streams.c").write_text("\n".join(table) + "\n", encoding="ascii")
    files = [
        "sequence_streams.c",
        "sequence_streams.s",
        "seq_stream_pool.bin",
        *(f"seq_stream_{r['selector'].lower()}.bin" for r in rows),
    ]
    card_symbols = {}
    for selector, pixels in cards.items():
        name, symbol = f"seq_card_{selector.lower()}.bin", f"ctSeqCard{selector}"
        (out / name).write_bytes(pixels)
        files.append(name)
        assembly.append(f".global {symbol}")
        if pixels in card_symbols:
            assembly.append(f".set {symbol},{card_symbols[pixels]}")
        else:
            assembly += [".balign 4", f"{symbol}:", f'.incbin "{(asset_dir / name).as_posix()}"']
            card_symbols[pixels] = symbol
    (out / "sequence_streams.s").write_text("\n".join(assembly) + "\n", encoding="ascii")
    manifest = dict(
        rom_sha256=rom_sha,
        pool_bytes=len(pool_bytes),
        pool_pruning=pool_report,
        streams=rows,
        source_config=source_config(specs, selected),
        files={name: hashlib.sha256((out / name).read_bytes()).hexdigest() for name in files},
    )
    (out / "sequence-streams-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(
        json.dumps({k: v for k, v in manifest.items() if k != "streams"}),
        [(r["selector"], r["frames"], r["stored_bytes"]) for r in rows],
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("parts", nargs="+", choices=("capture", "encode"))
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated")
    parser.add_argument("--only", help="Comma-separated selectors, for a trial capture")
    args = parser.parse_args()
    only = set(args.only.split(",")) if args.only else None
    if "capture" in args.parts:
        capture_streams(args.rom, args.out, only)
    if "encode" in args.parts:
        encode_streams(args.out, only)


if __name__ == "__main__":
    main()
