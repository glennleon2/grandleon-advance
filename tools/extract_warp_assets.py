"""Extract original gate-warp tables and build its static procedural graphics.

FD/F1ED's map, DC1E-DCA0's65ray picture and FD/ED89's divider table are
computed once on the host. No recorded video, CPU, SNES RAM image or emulator
is included in the GBA cartridge. Assets stay in ignored local build outputs.
"""

from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
from extract_assets import ROOT, read_rom, c_array
from roms import snes_rom

REFERENCE = "9dcdf6261fa1b85ad282bfa82222350008633032"


def fnv(data):
    value = 2166136261
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
    return value


def words(data):
    return [int.from_bytes(data[i : i + 2], "little") for i in range(0, len(data), 2)]


def procedural(rom):
    sine = rom[0xF800:0xF900]
    tilemap = bytes(
        (((sine[(row * 4) & 255] + 0x80) & 255) // 2 + col) & 127
        for row in range(128)
        for col in range(128)
    )
    picture = bytearray(128 * 128)
    for angle in range(65):
        dx, dy = sine[angle], sine[angle + 64]
        step = 0x100 + (((sine[((angle + 64) << 4) & 255] + 0x80) & 255) >> 3)
        x = y = 0
        phase = 0x100
        for _ in range(1024):
            picture[(y >> 8) * 128 + (x >> 8)] = (-(phase >> 8)) & 15
            phase = (phase + step) & 65535
            step = (step - 1) & 65535
            if not (phase >> 8) & 15:
                phase = (phase + 0x100) & 65535
            x = (x + dx) & 65535
            if x & 0x8000:
                break
            y = (y + dy) & 65535
            if y & 0x8000:
                break
        else:
            raise ValueError("Original gate ray did not terminate")
    # Original sprites address128px-wide4bpp character rows. Repack its four
    # 64px quadrants separately for GBA1D OBJ tile strides, without resizing.
    packed = bytearray()
    for by, bx in [(0, 0), (0, 64), (64, 0), (64, 64)]:
        for ty in range(0, 64, 8):
            for tx in range(0, 64, 8):
                for y in range(8):
                    for x in range(0, 8, 2):
                        offset = (by + ty + y) * 128 + bx + tx + x
                        packed.append(picture[offset] | picture[offset + 1] << 4)
    scale = []
    for line in range(256):
        absolute = line if line < 128 else line ^ 255
        denominator = 0xF0 - ((absolute * 2 * 0xE0) >> 8)
        scale.append((0xFF * (0xFFFF // denominator) >> 6) & 65535)
    palette = [0] * 256
    first = words(rom[0x3DF001:0x3DF081])
    second = words(rom[0x3DF081:0x3DF101])
    for i, (lo, hi) in enumerate(zip(first, second)):
        palette[i] = ((((hi >> 8) | (hi << 8)) << 2) | lo) & 65535
    blue = words(rom[0x3DF101:0x3DF121])
    for i in range(128):
        v = blue[i & 15]
        palette[128 + i] = (((v >> 8) | (v << 8)) << 2) & 65535
    objects = []
    for i in range(16):
        x, y, tile, attr = rom[0x3DDDB5 + i * 4 : 0x3DDDB9 + i * 4]
        if tile not in (0, 8, 128, 136):
            raise ValueError("Unexpected original warp OBJ tile")
        bank = ((tile >> 7) & 1) * 2 + ((tile >> 3) & 1)
        # Attr3 is unused padding in native GBA OAM.
        objects.extend(
            (
                (y - 32) & 255,
                ((x - 8) & 511) | 0xC000 | ((attr & 0xC0) << 6),
                bank * 64 | 0x0800 | ((attr & 0x0E) << 11),
                0,
            )
        )
    return dict(
        sine=sine,
        map=tilemap,
        picture=picture,
        packed=packed,
        scale=scale,
        palette=palette,
        objects=objects,
    )


def original_planar(picture):
    out = bytearray(8192)
    for y in range(128):
        for x in range(128):
            value = picture[y * 128 + x]
            base = ((y // 8) * 16 + x // 8) * 32 + (y & 7) * 2
            for plane in range(4):
                if value >> plane & 1:
                    out[base + (plane & 1) + (16 if plane & 2 else 0)] |= 1 << (7 - (x & 7))
    return bytes(out)


def validate_original(data):
    # These pre-existing snapshots came from ordinary unmodified SNES play.
    # Verify their identity before using one as an independent static baseline.
    fixtures = [
        ("canyon-entry-30242", "145d8892910a949513333a3de78d432ac1105cbc0bca34a8cd54ef096a530dee"),
        ("canyon-entry-30626", "c201e3894bf3bc83d74d1781b6b861d1b8b0f9ceaed48b79b43f5ab74c025285"),
    ]
    checks = []
    for name, identity in fixtures:
        path = ROOT / "build/oracle" / (name + ".wram")
        if not path.exists():
            continue
        ram = path.read_bytes()
        if hashlib.sha256(ram).hexdigest() != identity:
            raise ValueError("Original warp fixture identity differs: " + name)
        if data["map"] != ram[0x10000:0x14000]:
            raise ValueError("Native warp map differs from original " + name)
        if original_planar(data["picture"]) != ram[0x14000:0x16000]:
            raise ValueError("Native warp ray picture differs from original " + name)
        original = words(ram[0x1601C:0x1641C])[::2]
        if data["scale"] != original:
            raise ValueError("Native warp divider scale differs from original " + name)
        checks.append(
            dict(
                name=name,
                counter=int.from_bytes(ram[0x51B:0x51D], "little"),
                radius=ram[0x523],
                working_palette_fnv=fnv(ram[0x2000:0x2200]),
                wram_sha256=identity,
            )
        )
    return checks


def extract(path, out):
    rom = read_rom(path)
    data = procedural(rom)
    checks = validate_original(data)
    arrays = {
        "ctGateMap": ("uint8_t", data["map"]),
        "ctGateObjTiles": (
            "uint32_t",
            [int.from_bytes(data["packed"][i : i + 4], "little") for i in range(0, 8192, 4)],
        ),
        "ctGateObjects": ("uint16_t", data["objects"]),
        "ctGateBgPalette": ("uint16_t", data["palette"]),
        "ctGateRadius": ("uint8_t", rom[0x3DDD96:0x3DDDB6]),
        # FD/DB37 uses the32-byte table except on entry83's first pass:
        # setup EF23 leaves B=3F, so TAX reads FE/1CF5 instead (value17).
        "ctGatePulse": ("uint8_t", rom[0x3DDDF5:0x3DDE15] + rom[0x3E1CF5:0x3E1CF6]),
        "ctGateSine": ("uint8_t", data["sine"]),
        "ctGateAmplitude": ("uint8_t", rom[0x3DF181:0x3DF1C1:2]),
        "ctGateScale": ("uint16_t", data["scale"]),
    }
    if any(radius == 1 or radius > 127 for radius in arrays["ctGateRadius"][1]):
        raise ValueError("Unexpected original gate radius table")
    header = [
        "/* Generated local gate data. See tools/extract_warp_assets.py. */\n#ifndef CT_WARP_ASSETS_H\n#define CT_WARP_ASSETS_H\n#include <stdint.h>\n"
    ]
    source = [
        '/* Generated from the verified local USA ROM; local use only. */\n#include "warp_assets.h"\n'
    ]
    for name, (kind, values) in arrays.items():
        size = "[16][4]" if name == "ctGateObjects" else f"[{len(values)}]"
        header.append(f"extern const {kind} {name}{size};\n")
        if name == "ctGateObjects":
            source.append(
                f"const uint16_t {name}[16][4] __attribute__((aligned(4))) = {{\n"
                + ",\n".join(
                    "    {" + ",".join(str(v) for v in values[i : i + 4]) + "}"
                    for i in range(0, 64, 4)
                )
                + "\n};\n"
            )
        else:
            source.append(c_array(name, kind, size, list(values)))
    header.append("#endif\n")
    out.mkdir(parents=True, exist_ok=True)
    (out / "warp_assets.h").write_text("".join(header), encoding="ascii")
    (out / "warp_assets.c").write_text("".join(source), encoding="ascii")
    manifest = dict(
        rom_sha256=hashlib.sha256(rom).hexdigest(),
        reference_commit=REFERENCE,
        crop=[8, 32, 240, 160],
        generated_bytes=sum(
            len(v) * {"uint8_t": 1, "uint16_t": 2, "uint32_t": 4}[k] for k, v in arrays.values()
        ),
        original_checks=checks,
        assets={n: dict(type=k, count=len(v)) for n, (k, v) in arrays.items()},
    )
    (out / "warp-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="ascii")
    print(
        f"Extracted original native gate graphics/tables: {manifest['generated_bytes']} ROM bytes; {len(checks)} original snapshots checked"
    )
    return manifest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated")
    args = parser.parse_args()
    extract(args.rom, args.out)
