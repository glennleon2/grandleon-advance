"""Extract enemy dissolve pixel ownership from the local SNES ROM.

The opening manifest is the authoritative inventory of sprites shipped by the
port. Output is deterministic and does not embed any ROM data in this script.
"""

import argparse
import json
import toolpath  # noqa: F401
from roms import snes_rom
from storage_codec import encode as lz4_encode
from pathlib import Path

from extract_assets import ROOT, read_rom
from extract_opening_assets import sprites
from extract_battle_animation_assets import dissolve_tables


def frame_layers(rom, sid, frame, order, tables=None):
    _, gfx, _, assemblies = tables or sprites.parse_tables(rom)
    header = sprites.read_header(rom, sid)
    tiles = list(sprites.decode_tiles(sprites.read_sprite_graphics(rom, gfx, header["bitmap"]), 4))
    chips, offsets, units = sprites.assembly_frame(rom, assemblies, header, frame)
    pixels = {}
    for cell in range(units):
        ox, oy = offsets[cell]
        for q in range(4):
            word = chips[cell * 4 + q]
            tid = word & 0x7FF
            if tid >= len(tiles):
                continue
            lx, ly = sprites.CHIP_LOCAL[q]
            tile = tiles[tid]
            for y in range(8):
                for x in range(8):
                    value = tile[
                        (7 - y if word & 0x8000 else y) * 8 + (7 - x if word & 0x4000 else x)
                    ]
                    if value:
                        pixels.setdefault((ox + lx + x, oy + ly + y), []).append(
                            (order[y * 8 + x], value)
                        )
    return pixels


def encode_frame(pixels):
    if not pixels:
        return (0, 0, 0, 0, b"", ())
    x0 = min(x for x, y in pixels)
    y0 = min(y for x, y in pixels)
    width = max(x for x, y in pixels) - x0 + 1
    height = max(y for x, y in pixels) - y0 + 1
    if width * height > 65535:
        raise ValueError("Dissolve frame exceeds 16-bit raster index")
    raw = bytearray((width * height * 5 + 7) // 8)
    underlays = []
    for (x, y), stack in sorted(pixels.items(), key=lambda p: (p[0][1], p[0][0])):
        index = (y - y0) * width + x - x0
        level = stack[0][0]
        bit = index * 5
        value = level << (bit & 7)
        raw[bit >> 3] |= value & 255
        if value > 255:
            raw[(bit >> 3) + 1] |= value >> 8
        for threshold, color in stack[1:]:
            if threshold > level:
                underlays.append(index | (threshold << 16) | (color << 21))
                level = threshold
    if len(underlays) > 65535:
        raise ValueError("Too many dissolve underlays")
    return (x0, y0, width, height, bytes(raw), tuple(underlays))


def extract(rom, output, manifest):
    ids = sorted(s["id"] for s in manifest["sprites"] if 256 <= s["id"] < 512)
    tables = sprites.parse_tables(rom)
    order = dissolve_tables(rom)["order"]
    lines = ["/* Generated from the local SNES ROM. */", '#include "battle_dissolve_assets.h"']
    entries = ["{0,0}"] * 256
    total_bytes = 0
    for sid in ids:
        actions = [sprites.build_anim(rom, sid, a) for a in range(64)]
        frames = {f for anim in actions for fs, _ in anim for f in fs} | {0}
        if sprites.read_header(rom, sid)["assembly"] == 155:
            frames.update((5, 6))
        frames = sorted(frames)
        labels = ["0"] * 256
        dedup = {}
        for frame in frames:
            encoded = encode_frame(frame_layers(rom, sid, frame, order, tables))
            if encoded not in dedup:
                x, y, width, height, packed, underlays = encoded
                name = f"d_{sid}_{frame}"
                dedup[encoded] = name
                if packed:
                    chunks = []
                    offsets = [0]
                    for at in range(0, len(packed), 128):
                        chunk = lz4_encode(packed[at : at + 128])
                        chunks.append(chunk)
                        offsets.append(offsets[-1] + len(chunk))
                    if offsets[-1] > 65535:
                        raise ValueError("Compressed frame too large")
                    lines.append(
                        f"static const uint8_t {name}_p[] = {{"
                        + ",".join(map(str, b"".join(chunks)))
                        + "};"
                    )
                    lines.append(
                        f"static const uint16_t {name}_o[] = {{"
                        + ",".join(map(str, offsets))
                        + "};"
                    )
                if underlays:
                    lines.append(
                        f"static const uint32_t {name}_u[] = {{"
                        + ",".join(map(str, underlays))
                        + "};"
                    )
                lines.append(
                    f"static const CtDissolveFrame {name} = {{{x},{y},{width},{height},{len(underlays)},"
                    + (name + "_p," + name + "_o" if packed else "0,0")
                    + ","
                    + (name + "_u" if underlays else "0")
                    + "};"
                )
                total_bytes += len(packed) + 4 * len(underlays)
            labels[frame] = "&" + dedup[encoded]
        lines.append(
            f"static const CtDissolveFrame *const d_{sid}_frames[256] = {{"
            + ",".join(labels)
            + "};"
        )
        action_labels = []
        for a, anim in enumerate(actions):
            if not anim:
                action_labels.append("0")
                continue
            name = f"d_{sid}_a{a}"
            lines.append(
                f"static const uint8_t {name}[] = {{"
                + ",".join(str(f) for fs, _ in anim for f in fs)
                + "};"
            )
            action_labels.append(name)
        lines.append(
            f"static const uint8_t *const d_{sid}_actions[64] = {{" + ",".join(action_labels) + "};"
        )
        entries[sid - 256] = f"{{d_{sid}_frames,d_{sid}_actions}}"
    lines.append("const CtDissolveSprite ct_dissolve_sprites[256] = {" + ",".join(entries) + "};")
    output.write_text("\n".join(lines) + "\n", encoding="ascii")
    return dict(sprites=len(ids), packed_bytes=total_bytes)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated")
    args = parser.parse_args()
    manifest = json.loads((args.out / "opening-assets-manifest.json").read_text())
    print(json.dumps(extract(read_rom(args.rom), args.out / "battle_dissolve_assets.c", manifest)))
