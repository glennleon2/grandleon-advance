"""Native FF24 static resources from ROM packets, checked against SNES setup."""

import argparse
import hashlib
import json
import struct
from pathlib import Path
from extract_assets import ROOT, c_array, read_rom
from extract_sequence_streams import captured_file
from lz import lz_decompress
from gfx import decode_tiles
from gba_video import pack4
from lavos_entropy import recover
from lavos_stream_reference import frames
from roms import snes_rom
from stream_storage import encode_stream


def inputs():
    return {
        name: hashlib.sha256((ROOT / "tools" / name).read_bytes()).hexdigest()
        for name in (
            "extract_lavos_fall_assets.py",
            "lavos_entropy.py",
            "lavos_stream_reference.py",
        )
    }


def current(out, rom_path):
    try:
        m = json.loads((out / "lavos-fall-assets-manifest.json").read_text())
        return (
            m["source_rom_sha256"] == hashlib.sha256(read_rom(rom_path)).hexdigest()
            and m["tools"] == inputs()
            and m["output_sha256"]
            == hashlib.sha256((out / "lavos_fall_assets.c").read_bytes()).hexdigest()
        )
    except (OSError, KeyError, ValueError):
        return False


def extract(out, rom_path=None):
    rom_path = rom_path or snes_rom()
    rom = read_rom(rom_path)
    proof = ROOT / "build/re/native-lavos-source"
    if (
        hashlib.sha256(rom).hexdigest()
        != "06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9"
    ):
        raise ValueError("Native FF24 evidence is for the original USA ROM")
    recording = captured_file(proof / "presentation", "24")

    def packet(s, n=None):
        at = 0x3E0000 + s
        p = (
            0x3E0000 + int.from_bytes(rom[at : at + 2], "little")
            if n
            else int.from_bytes(rom[at : at + 3], "little") & 0x3FFFFF
        )
        return rom[p : p + n] if n else bytes(lz_decompress(rom, p))

    pixels = bytes(c for b in packet(0x2D) for c in (b & 15, b >> 4))
    source_map = packet(0x30)
    maps = bytearray(16384)
    for y in range((len(source_map) + 63) // 64):
        maps[y * 128 : y * 128 + 64] = source_map[y * 64 : y * 64 + 64]
    tiles = packet(0x42)
    indices = packet(0x3F, 96)
    planar = b"".join(tiles[n * 32 : (n + 1) * 32] for n in indices) + packet(0x33)
    original = (proof / "vram-0021.bin").read_bytes()
    assert original[1 : len(pixels) * 2 : 2] == pixels
    assert original[:0x8000:2] == maps
    assert original[0x8000 : 0x8000 + len(planar)] == planar
    # The SNES and GBA both use 8x8 indexed tiles, with different 4bpp packing.
    obj = bytes(b for tile in decode_tiles(planar, 4) for b in pack4(tile))
    palette = [0] * 512
    palette[:16] = struct.unpack("<16H", packet(0x3C, 32))
    palette[0] = 0
    palette[256:288] = struct.unpack("<32H", packet(0x36, 64))
    entropy, respawns = recover(proof)
    out.mkdir(parents=True, exist_ok=True)
    source = ['/* Original FF24 resources, local ROM only. */\n#include "lavos_fall_display.h"\n']
    for name, kind, values in (
        ("ct_lavos_tiles", "uint8_t", pixels),
        ("ct_lavos_map", "uint8_t", maps),
        ("ct_lavos_obj", "uint8_t", obj),
        ("ct_lavos_palette", "uint16_t", palette),
        ("ct_lavos_entropy", "uint8_t", entropy),
    ):
        source.append(c_array(name, kind, f"[{len(values)}]", values))
    source.append(f"const unsigned ct_lavos_entropy_bytes={len(entropy)};\n")
    # The existing presentation crops the SNES image and forces source-empty
    # scanlines black. Preserve that rule despite GBA affine edge rounding.
    blank = bytearray()
    for frame in frames(encode_stream(recording.read_bytes(), set())):
        mask = bytearray(20)
        for y, row in enumerate(frame["rows"][:160]):
            if row[21] == 16:
                mask[y >> 3] |= 1 << (y & 7)
        blank.extend(mask)
    assert len(blank) == 1765 * 20
    source.append(c_array("ct_lavos_blank", "uint8_t", f"[{len(blank)}]", blank))
    decoded = list(decode_tiles(planar, 4))
    overlay = bytes(lz_decompress(rom, 0x31313))
    lst = overlay[0x26FD:0x2770]
    large = {lst[1 + i * 4] for i in range(lst[0] - 1)}
    definitions = {}
    pool = bytearray()
    blocks = {}
    ownership = bytearray(4800)
    for n in range(lst[0] - 1):
        t, attr, x, y = lst[1 + n * 4 : 5 + n * 4]
        x -= 8
        y += 112 - 46
        for yy in range(16):
            for xx in range(16):
                if not 0 <= x + xx < 240 or not 0 <= y + yy < 160:
                    continue
                pixel = decoded[t + (yy // 8) * 16 + xx // 8][(yy & 7) * 8 + (xx & 7)]
                if pixel:
                    at = (y + yy) * 240 + x + xx
                    ownership[at >> 3] |= 1 << (at & 7)
    source.append(
        c_array("ct_lavos_planet_owner", "uint32_t", "[1200]", struct.unpack("<1200I", ownership))
    )
    for size, ids in ((8, range(0x60, 0x70)), (16, sorted(large))):
        for t in ids:
            parts = [
                decoded[t + dy * 16 + dx] for dy in range(size // 8) for dx in range(size // 8)
            ]
            gpu = bytes(b for part in parts for b in pack4(part))
            if gpu not in blocks:
                blocks[gpu] = len(pool) // 32
                pool += gpu
            points = []
            for y in range(size):
                for x in range(size):
                    if parts[(y // 8) * (size // 8) + x // 8][(y & 7) * 8 + (x & 7)]:
                        points.append(x | (y << 4))
            name = f"lavos_opaque_{size}_{t}"
            source.append(c_array(name, "uint8_t", f"[{max(1, len(points))}]", points or [0]))
            definitions[t + (112 if size == 16 else 0)] = (
                f"{{ct_lavos_gpu+{blocks[gpu] * 8},{name},{blocks[gpu]},{len(points)}}}"
            )
    assert len(pool) // 32 <= 256
    source.append(
        c_array(
            "ct_lavos_gpu",
            "uint32_t",
            f"[{len(pool) // 4}]",
            struct.unpack("<" + "I" * (len(pool) // 4), pool),
        )
    )
    source.append(f"const unsigned ct_lavos_gpu_words={len(pool) // 4};\n")
    source.append(
        "const CtLavosObj ct_lavos_objects[224]={"
        + ",".join(definitions.get(i, "{0,0,0,0}") for i in range(224))
        + "};\n"
    )
    (out / "lavos_fall_assets.c").write_text("".join(source))
    manifest = dict(
        source_rom_sha256=hashlib.sha256(rom).hexdigest(),
        planet_tiles=len(pixels),
        map_bytes=len(maps),
        obj_bytes=len(obj),
        entropy_bytes=len(entropy),
        respawns=respawns,
        static_source_vram_exact=True,
        tools=inputs(),
        output_sha256=hashlib.sha256((out / "lavos_fall_assets.c").read_bytes()).hexdigest(),
    )
    (out / "lavos-fall-assets-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(json.dumps(manifest))


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("--out", type=Path, default=ROOT / "build/generated")
    p.add_argument("--rom", type=Path, default=snes_rom())
    p.add_argument("--check", action="store_true")
    a = p.parse_args()
    if a.check:
        raise SystemExit(0 if current(a.out, a.rom) else 1)
    extract(a.out, a.rom)
