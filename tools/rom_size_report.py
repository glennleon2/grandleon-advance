"""Report linked cartridge usage, independently of capacity padding and tools."""

from __future__ import annotations

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import struct

from cartridge import BUILD, GAME, GAME_ELF

REPORT = BUILD / "re/rom-size-report.json"


def inspect(elf_path, rom_path):
    data = Path(elf_path).read_bytes()
    header = struct.unpack_from("<16sHHIIIIIHHHHHH", data)
    if header[0][:6] != b"\x7fELF\x01\x01" or header[2] != 40:
        raise ValueError("Expected little-endian ELF32 ARM")
    offset, stride, count, strings_id = header[6], header[11], header[12], header[13]
    sections = [struct.unpack_from("<10I", data, offset + i * stride) for i in range(count)]
    section_strings = sections[strings_id]
    names = data[section_strings[4] : section_strings[4] + section_strings[5]]
    sizes, symbols, categories = {}, {}, Counter()
    counted_objects = set()
    for section in sections:
        name = names[section[0] :].split(b"\0", 1)[0].decode()
        if section[2] & 2:
            sizes[name] = section[5]
        if section[1] != 2:
            continue
        strings = sections[section[6]]
        strings = data[strings[4] : strings[4] + strings[5]]
        for at in range(section[4], section[4] + section[5], section[9]):
            index, address, size, info, _, _ = struct.unpack_from("<IIIBBH", data, at)
            name = strings[index:].split(b"\0", 1)[0].decode()
            symbols[name] = address
            if not size or not 0x08000000 <= address < 0x0A000000:
                continue
            # Exact-sharing aliases name the same stored object. Count its
            # address/extent once, while retaining every symbol for lookups.
            if (address, size) in counted_objects:
                continue
            counted_objects.add((address, size))
            if name in ("ct_bg_tile_pool", "ct_obj_tile_pool"):
                category = "shared_tile_pools"
            elif "_tile_ids_" in name or name.endswith("_tile_indices"):
                category = "tile_indices"
            elif "_obj_masks" in name:
                category = "sprite_opacity_masks"
            elif name.startswith("wave_"):
                category = "audio_samples"
            elif name.startswith("ct_scene_") and name.endswith("_properties"):
                category = "collision_properties"
            elif name.startswith("ct_gba_") and "_screen" in name:
                category = "precomposed_screen_maps"
            else:
                category = "other_symbols"
            categories[category] += size
    rom = Path(rom_path).read_bytes()
    payload = symbols["_rom_end"] - 0x08000000
    if len(rom) < payload:
        raise ValueError("ROM truncates linked data")
    return dict(
        rom=str(Path(rom_path).resolve()),
        rom_sha256=hashlib.sha256(rom).hexdigest(),
        file_bytes=len(rom),
        payload_bytes=payload,
        padding_bytes=len(rom) - payload,
        ewram_bytes=symbols["_ewram_used"],
        iwram_bytes=symbols["_iwram_used"],
        cartridge_limit_bytes=32 * 1024 * 1024,
        sections=sizes,
        symbol_categories=dict(categories),
    )


def write_report(elf, rom, out=REPORT):
    """Check the linked image against its symbols and save the breakdown."""
    report = inspect(elf, rom)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(report, indent=2) + "\n")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--elf", type=Path, default=GAME_ELF)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--out", type=Path, default=REPORT)
    args = parser.parse_args()
    print(json.dumps(write_report(args.elf, args.rom, args.out)))
