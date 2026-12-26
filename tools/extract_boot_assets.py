"""Extract static title graphics and initialization state from the verified USA ROM.

The local SNES oracle performs the original loader once. Only its static VRAM,
initial state and the ROM's animation bytecode become cartridge assets; no video
frames, SNES core or instruction emulator are included in the GBA cartridge.
"""

from __future__ import annotations
import argparse
import ctypes as C
import hashlib
import json
from pathlib import Path
from extract_assets import ROOT, read_rom, c_array
from snes_oracle import SnesOracle
from gfx import decode_tiles
from lz import lz_decompress
from roms import snes_rom

CELLS = (
    8,
    0x11,
    0x13,
    0x15,
    0x17,
    0x44,
    0x5A,
    0x5C,
    0x5E,
    0x60,
    0x62,
    0x64,
    0x66,
    0x68,
    0x6C,
    0x6E,
    0x70,
    0x72,
    0xFE,
)


def extract(path, out):
    rom = read_rom(path)
    oracle = SnesOracle(path)
    seed = None
    for _ in range(300):
        oracle.run(1)
        ram = oracle.wram()
        if ram[0x384] == 2 and ram[8:10] == b"\x01\x00":
            seed = ram
            seed_frame = oracle.frame
            break
    if seed is None:
        raise ValueError("Original title initialization was not reached")
    # A warm retro_reset keeps the APU upload cache and reaches the first NMI
    # several frames earlier. Restore this exact cold seed for the checkpoints.
    seed_size = oracle.lib.retro_serialize_size()
    seed_state = C.create_string_buffer(seed_size)
    if not oracle.lib.retro_serialize(seed_state, seed_size):
        raise ValueError("Could not preserve original title initialization")
    oracle.run(1100 - oracle.frame)
    if oracle.lib.retro_get_memory_size(3) != 65536:
        raise ValueError("Unexpected oracle VRAM size")
    vram = C.string_at(oracle.lib.retro_get_memory_data(3), 65536)
    oracle.run(400)
    other = C.string_at(oracle.lib.retro_get_memory_data(3), 65536)
    if any(a != b for i, (a, b) in enumerate(zip(vram, other)) if not 0xE000 <= i < 0xE080):
        raise ValueError("Title graphics changed outside the live offset table")
    overlay = lz_decompress(rom, 0x31313)
    if len(overlay) != 34175:
        raise ValueError("Unexpected title overlay size")

    def original(a, b):
        result = overlay[a - 0x3000 : b - 0x3000]
        if result != seed[a:b]:
            raise ValueError("Animation data differs from original overlay")
        return result

    def words(buf, start, n):
        return [int.from_bytes(buf[start + i * 2 : start + i * 2 + 2], "little") for i in range(n)]

    data = {}

    def add(name, typ, values):
        data[name] = (typ, list(values))

    defines = {}

    def define(name, value):
        defines[name] = value

    tmap = vram[0:0x8000:2]
    chr8 = vram[1:0x8000:2]
    tiles = max(tmap) + 1
    if not 1 < tiles <= 160:
        raise ValueError("Invalid pendulum tile count")
    rows = [r for r in range(128) if any(tmap[r * 128 : (r + 1) * 128])]
    cols = [c for c in range(128) if any(tmap[c::128])]
    r0, r1, c0, c1 = min(rows), max(rows), min(cols), max(cols)
    for k, v in dict(
        TILES=tiles, MAP_R0=r0, MAP_C0=c0, MAP_W=c1 - c0 + 1, MAP_H=r1 - r0 + 1, X=32, Y=-64
    ).items():
        define("CT_TITLE_M7_" + k, v)
    add("ctTitleM7Chr", "uint8_t", chr8[: tiles * 64])
    add(
        "ctTitleM7Map",
        "uint8_t",
        [tmap[r * 128 + c] for r in range(r0, r1 + 1) for c in range(c0, c1 + 1)],
    )
    add("ctTitleVram", "uint16_t", words(vram, 0x8000, 0x3000))
    define("CT_TITLE_VRAM_BASE", 0x4000)
    define("CT_TITLE_SCRIPT_BASE", 0x5B05)
    define("CT_TITLE_PKG_BASE", 0x603F)
    add("ctTitleScript", "uint8_t", original(0x5B05, 0x5B99))
    add("ctTitlePkg", "uint8_t", original(0x603F, 0x6212))
    add("ctTitleSlidePkg", "uint16_t", words(seed, 0x5D5D, 5))
    add("ctTitleSlideSpd", "uint16_t", words(seed, 0x5D67, 5))
    add("ctTitlePal0", "uint16_t", words(seed, 0x2000, 256))
    for name, start, n in [
        ("Reg", 0xA00, 16),
        ("Ctr", 0xA22, 16),
        ("Task", 0x920, 16),
        ("Vbl", 0x940, 8),
        ("Slide", 0x46, 5),
        ("Tgt", 0x50, 5),
        ("Wave", 0xC00, 64),
        ("PalShadow", 0x2200, 256),
    ]:
        add("ctTitleSeed" + name, "uint16_t", words(seed, start, n))
    add("ctTitleSeedCell", "uint16_t", [words(seed, a, 1)[0] for a in CELLS])
    add("ctTitleSeedOam", "uint8_t", seed[0x700:0x920])
    add("ctTitleSeedScratch", "uint8_t", seed[0xF0:0xFA])
    add("ctTitleSin", "uint8_t", rom[0xF900:0xFD00])
    for name, a in [("IP", 0xA20), ("RET", 0xA30)]:
        define("CT_TITLE_SEED_" + name, words(seed, a, 1)[0])
    for name, a in [
        ("SNDBUSY", 0x388),
        ("SNDCUR", 0x389),
        ("SNDREQ", 0x38A),
        ("BRI", 0x38D),
        ("BRIPER", 0x38E),
        ("BRICNT", 0x38F),
    ]:
        define("CT_TITLE_SEED_" + name, seed[a])
    # Decode the static PPU tiles once on the host. Native ARM code samples these
    # ROM arrays directly instead of emulating bitplane fetches for each pixel.
    bgtiles = list(decode_tiles(vram[0xA000:0xC000], 4))
    for layer, base, width in [(1, 0xC800, 512), (2, 0xC000, 256)]:
        pixels = bytearray(width * 256)
        for y in range(256):
            for x in range(width):
                ti = ((y // 8) * 32 + (x // 8) % 32) + (1024 if x >= 256 else 0)
                tile = words(vram, base + ti * 2, 1)[0]
                tx = (x & 7) ^ (7 if tile & 0x4000 else 0)
                ty = (y & 7) ^ (7 if tile & 0x8000 else 0)
                index = tile & 1023
                color = bgtiles[index][ty * 8 + tx] if index < len(bgtiles) else 0
                pixels[y * width + x] = (
                    (color | ((tile >> 6) & 0x70) | (128 if tile & 0x2000 else 0)) if color else 0
                )
        add("ctTitleBg" + str(layer), "uint8_t", pixels)
    add("ctTitleObj", "uint8_t", [p for tile in decode_tiles(vram[0x8000:0xC000], 4) for p in tile])
    # Original-ROM checkpoints grade the native task/interpreter state, rather
    # than a second implementation of the animation in a unit test.
    if not oracle.lib.retro_unserialize(seed_state, seed_size):
        raise ValueError("Could not restore original title initialization")
    oracle.frame = seed_frame
    checkpoints = (0, 49, 109, 588, 657, 743, 795, 927, 1031, 1095, 1272, 1335, 1374, 1900)
    hashes = []
    for frame in checkpoints:
        oracle.run(seed_frame + frame + 1 - oracle.frame)
        ram = oracle.wram()
        raw = (
            ram[0xA00:0xA20]
            + ram[0xA22:0xA30]
            + ram[0xA20:0xA22]
            + ram[0xA30:0xA32]
            + ram[0x920:0x940]
            + ram[0x940:0x950]
            + b"".join(ram[a : a + 2] for a in CELLS[:-1])
            + ram[0x46:0x50]
            + ram[0x50:0x5A]
            + ram[0xC00:0xC80]
            + ram[0x700:0x920]
            + ram[0xF0:0xFA]
            + ram[0x2200:0x2400]
        )
        value = 2166136261
        for byte in raw:
            value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
        hashes.append(value)
    add("ctTitleTestFrames", "uint16_t", checkpoints)
    add("ctTitleTestHashes", "uint32_t", hashes)
    out.mkdir(parents=True, exist_ok=True)
    header = [
        "/* Generated local title data. See tools/extract_boot_assets.py. */\n#ifndef CT_BOOT_ASSETS_H\n#define CT_BOOT_ASSETS_H\n#include <stdint.h>\n"
    ]
    header.extend(f"#define {k} ({v})\n" for k, v in defines.items())
    source = [
        '/* Generated from the verified local USA ROM; local use only. */\n#include "boot_assets.h"\n'
    ]
    for name, (typ, values) in data.items():
        header.append(f"extern const {typ} {name}[{len(values)}];\n")
        source.append(c_array(name, typ, f"[{len(values)}]", values))
    header.append("#endif\n")
    (out / "boot_assets.h").write_text("".join(header), encoding="ascii")
    (out / "boot_assets.c").write_text("".join(source), encoding="ascii")
    manifest = dict(
        rom_sha256=hashlib.sha256(rom).hexdigest(),
        core_sha256=oracle.system["core_sha256"],
        seed_frame=seed_frame,
        source_overlay_offset=0x31313,
        source_overlay_bytes=len(overlay),
        source_script=[0x5B05, 0x5B99],
        reference_commit="9dcdf6261fa1b85ad282bfa82222350008633032",
        generated_bytes=sum(
            len(v) * {"uint8_t": 1, "uint16_t": 2, "uint32_t": 4}[t] for t, v in data.values()
        ),
        arrays={name: dict(count=len(values), type=typ) for name, (typ, values) in data.items()},
        files={
            name: hashlib.sha256((out / name).read_bytes()).hexdigest()
            for name in ("boot_assets.c", "boot_assets.h")
        },
    )
    (out / "boot-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    oracle.lib.retro_unload_game()
    oracle.lib.retro_deinit()
    print(
        f"Extracted native title animation and {manifest['generated_bytes']} bytes of static title data (seed frame {seed_frame})"
    )
    return manifest


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--rom", type=Path, default=snes_rom())
    p.add_argument("--out", type=Path, default=ROOT / "build/generated")
    a = p.parse_args()
    extract(a.rom, a.out)
