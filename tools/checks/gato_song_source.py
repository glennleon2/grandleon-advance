"""Audit the original cartridge's Gato song animation program and pose data.

The original script, dispatch table and raw sprite windows are read directly
from the verified USA ROM. No reconstruction C source or captured screen is
an input. The report is a bounded source inventory, not a general CD/CE VM.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path

import toolpath  # noqa: F401
from extract_assets import ROOT, ROM_SHA256, read_rom


# Only the fixed-width opcodes present in this particular source program.
LENGTH = {
    0x00: 1,
    0x01: 1,
    0x02: 2,
    0x06: 2,
    0x09: 1,
    0x1A: 1,
    0x20: 2,
    0x24: 2,
    0x2E: 1,
    0x30: 3,
    0x32: 2,
    0x33: 2,
    0x36: 1,
    0x3A: 3,
    0x3D: 2,
    0x50: 1,
    0x60: 2,
    0x70: 1,
    0x71: 1,
    0x72: 2,
    0x73: 2,
    0x78: 2,
    0x85: 2,
    0xA8: 2,
}


def word(rom: bytes, offset: int) -> int:
    return int.from_bytes(rom[offset : offset + 2], "little")


def walk(rom: bytes, address: int) -> list[dict]:
    out = []
    for _ in range(128):
        opcode = rom[address]
        size = LENGTH.get(opcode)
        if size is None:
            raise ValueError(f"Unresolved Gato opcode {opcode:02X} at {address:X}")
        out.append(
            dict(
                address=0xC00000 + address,
                opcode=opcode,
                operands=list(rom[address + 1 : address + size]),
                handler=0xC10000 | word(rom, 0x17A6B + opcode * 2),
            )
        )
        address += size
        if opcode in (0, 1):
            return out
    raise ValueError("Gato track exceeded its bounded source walk")


def pose_window(rom: bytes, sprite: int, animation: int, facing: int) -> dict:
    index = sprite if sprite < 7 else rom[0x24F600 + (sprite - 256) * 10 + 3]
    pa, pb = word(rom, 0x242600 + index * 2), word(rom, 0x242800 + index * 2)
    stride = ((word(rom, 0x242600 + (index + 1) * 2) - pa) & 65535) // 4
    out = []
    for cursor in range(32):
        dw = rom[0x240000 + pb + animation * 4 + cursor]
        pose = rom[0x240000 + pa + facing * stride + animation * 4 + cursor]
        if not dw:
            break
        out.append(dict(pose=pose, dwell=dw))
    else:
        raise ValueError("Source pose window lacks a bounded zero-dwell terminator")
    return dict(
        sprite=sprite,
        animation=animation,
        window=animation * 4,
        facing=facing,
        poses=out,
        logical_frames=sum(v["dwell"] for v in out),
    )


def decode(rom: bytes) -> dict:
    header = 0xD0000 | word(rom, 0xD61F0 + 0x10 * 2)
    masks = [int.from_bytes(rom[header + i : header + i + 2], "big") for i in (0, 2)]
    pointer = header + 4
    variants = []
    for mask in masks:
        tracks = []
        for slot in range(16):
            if mask & (0x8000 >> slot):
                address = 0xD0000 | word(rom, pointer)
                pointer += 2
                tracks.append(
                    dict(slot=slot, address=0xC00000 + address, instructions=walk(rom, address))
                )
        variants.append(dict(mask=mask, tracks=tracks))
    notes = []
    for track in variants[0]["tracks"]:
        if track["slot"] < 8:
            continue
        instructions = track["instructions"]
        heading = next(v["operands"][0] for v in instructions if v["opcode"] == 0x85)
        passes = next(v["operands"][0] for v in instructions if v["opcode"] == 0xA8)
        pause = sum(v["operands"][0] for v in instructions if v["opcode"] == 0x20)
        notes.append(
            dict(
                slot=track["slot"] - 8,
                heading=heading,
                passes=passes,
                pause=pause,
                phase_step=rom[0xCF4BC + 1],
                period=rom[0xCF5BC + 1],
                increments_rendezvous_after_hide=any(
                    v["opcode"] == 0x36
                    for v in instructions[
                        next(i for i, v in enumerate(instructions) if v["opcode"] == 0x71) :
                    ]
                ),
            )
        )
    return dict(
        rom_sha256=ROM_SHA256,
        selector=0x10,
        header=0xC00000 + header,
        enemy_action_config=rom[0xD5596:0xD559D].hex(),
        variants=variants,
        notes=notes,
        emitter_offset=[9, -41],
        song_windows=[pose_window(rom, 402, 6, facing) for facing in range(4)],
        victim_windows=[
            pose_window(rom, sprite, 9, facing) for sprite in (0, 1) for facing in range(4)
        ],
        limits=[
            "No SNES global upload arbitration or PPU lag inferred from static data",
            "The alternate word2 mask is a separate action, not a ninth live track",
        ],
    )


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=ROOT / "build/re/gato-song-program.json")
    args = parser.parse_args()
    report = decode(read_rom())
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(
            dict(
                report=str(args.output),
                active_tracks=len(report["variants"][0]["tracks"]),
                notes=len(report["notes"]),
                source=ROM_SHA256,
            )
        )
    )


if __name__ == "__main__":
    main()
