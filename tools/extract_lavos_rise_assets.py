"""Native C3 entry 3 (FF23, FF63: Lavos rises in 1999) static display data.

Entry 3 draws over location 107's own field load: its BG tiles are the
location's tileset chips at VRAM $4000, its two maps are the location's map
layers and its colours are the palette the field left in $7E:2200, so none
are stored here. FF63 then blanks the top
ten rows of layer 0 for BG1, one word late ($7E:671F-6795, $783C), and points BG2 at layer 0
above line 70 and at layer 1 below it (HDMA $6881). Everything here is read
from the ROM:

  tiles    tileset 23, chipsets 0-4 (the maps use chips 0-639 only)
  maps     map packet 44, layers 0 and 1, metatile assembly 23; then BG1's
           copy of layer 0 (three 32x32 GBA maps: layer 0, layer 1, BG1)
"""

import argparse
import hashlib
import json
import sys
from pathlib import Path

from extract_assets import ROOT, c_array, read_rom
from gba_video import pack4
from pack_scene_maps import packet

sys.path.insert(0, str(ROOT / "third_party/belthasar/assets"))
import maps  # noqa: E402
import sprites  # noqa: E402
from gfx import decode_tiles  # noqa: E402
from roms import snes_rom

LOCATION = 107
CHIPSETS = 5  # chipset slots 0-4: chips 0-639
CHIP_BASE = 256  # chip 0 is SNES tile 256 at character base $2000
LAYER_CELLS = 32 * 32  # each 16x16-metatile layer is a 32x32 tile map
BLANK_ROWS = 10  # $7E:1400-167F: ten rows of $0100 over BG1's map
BLANK_ENTRY = 0x0100
# $7E:674A reads VRAM $C280-$C7FF (layer 0 from row 10) through $2139 into
# $7E:1680. The read lands one word late: in the oracle its first word is
# $0100 and BG1's entry n is layer 0's entry n - 1 from there on.
OUTPUT = "lavos_rise_assets.c"
MANIFEST = "lavos-rise-assets-manifest.json"
USA_ROM_SHA256 = "06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9"


def location_header(rom):
    at = maps.SCENE_HDR + LOCATION * 14
    header = rom[at : at + 14]
    return header[1], header[3], int.from_bytes(header[4:6], "little")


def chip_tiles(rom, tileset):
    """The raw SNES 4bpp chips the field loads at VRAM $4000."""
    pointers = sprites.get_entries_3byte(rom, maps.TS_PTRS, 204)
    slots = rom[maps.SCENE_TS + tileset * 8 : maps.SCENE_TS + tileset * 8 + CHIPSETS]
    planar = b""
    for chipset in slots:
        data = bytes(maps.lz_decompress(rom, pointers[chipset]))
        if len(data) != 4096:
            raise ValueError(f"Chipset {chipset} is not 128 tiles")
        planar += data
    return planar


def layer_maps(rom, tileset, map_index):
    """SNES tile-map words of the location's layers 0 and 1, 32x32 each."""
    pointers = sprites.get_entries_3byte
    assembly = maps.lz_decompress(rom, pointers(rom, maps.ASM_PTRS, 64)[tileset])
    packet_data = maps.lz_decompress(rom, pointers(rom, maps.MAP_PTRS, 202)[map_index])
    size, bits = packet_data[:2]
    widths = [(size & 3) * 16 + 16, (size >> 4 & 3) * 16 + 16]
    heights = [(size >> 2 & 3) * 16 + 16, (size >> 6 & 3) * 16 + 16]
    if widths != [16, 16] or heights != [16, 16] or not bits & 0x80:
        raise ValueError("Location 107 layers are no longer 16x16 metatiles with a layer 3 grid")
    layers = [list(packet_data[6 : 6 + 256]), list(packet_data[6 + 256 : 6 + 512])]
    additions = maps.parse_props(packet_data, 6 + 768, 256)
    for k in range(2):
        for i in range(256):
            if additions[k][i]:
                layers[k][i] |= 256
    result = []
    for layer in layers:
        words = [0] * LAYER_CELLS
        for y in range(16):
            for x in range(16):
                metatile = layer[y * 16 + x]
                for corner in range(4):
                    at = (metatile * 4 + corner) * 2
                    words[(2 * y + (corner >> 1)) * 32 + 2 * x + (corner & 1)] = (
                        assembly[at] | assembly[at + 1] << 8
                    )
        result.append(words)
    return result


def gba_entry(word):
    """SNES BG entry (tile, palette, priority, flips) as a GBA text entry."""
    tile = (word & 0x3FF) - CHIP_BASE
    if not 0 <= tile < CHIPSETS * 128:
        raise ValueError(f"Map tile {word & 0x3FF} is outside the loaded chips")
    return tile | (word >> 14 & 1) << 10 | (word >> 15 & 1) << 11 | (word >> 10 & 7) << 12


def decode(rom):
    tileset, _, map_index = location_header(rom)
    planar = chip_tiles(rom, tileset)
    tiles = b"".join(pack4(tile) for tile in decode_tiles(planar, 4))
    layer0, layer1 = layer_maps(rom, tileset, map_index)
    bg1 = [BLANK_ENTRY] * (BLANK_ROWS * 32 + 1) + layer0[BLANK_ROWS * 32 : LAYER_CELLS - 1]
    if any(
        (word >> 10 & 7) == 0 and planar[((word & 0x3FF) - CHIP_BASE) * 32 :][:32].strip(b"\0")
        for word in layer0 + layer1 + bg1
    ):
        raise ValueError("A drawn cell uses palette 0, which entry 3 never loads")
    return dict(tiles=tiles, maps=[gba_entry(w) for w in layer0 + layer1 + bg1])


def inputs():
    return {
        name: hashlib.sha256((ROOT / "tools" / name).read_bytes()).hexdigest()
        for name in ("extract_lavos_rise_assets.py", "pack_scene_maps.py")
    }


def current(out, rom_path):
    try:
        manifest = json.loads((out / MANIFEST).read_text())
        return (
            manifest["source_rom_sha256"] == hashlib.sha256(read_rom(rom_path)).hexdigest()
            and manifest["tools"] == inputs()
            and manifest["output_sha256"] == hashlib.sha256((out / OUTPUT).read_bytes()).hexdigest()
        )
    except (OSError, KeyError, ValueError):
        return False


def extract(out, rom_path):
    rom = read_rom(rom_path)
    if hashlib.sha256(rom).hexdigest() != USA_ROM_SHA256:
        raise ValueError("Entry 3 display data is checked against the original USA ROM")
    data = decode(rom)
    tiles_packet = packet(data["tiles"])
    text = (
        "/* Generated by tools/extract_lavos_rise_assets.py from the original ROM. */\n"
        "#include <stdint.h>\n"
        + c_array("ct_lavos_rise_tiles", "uint8_t", f"[{len(tiles_packet)}]", tiles_packet)
        + c_array("ct_lavos_rise_maps", "uint16_t", f"[{len(data['maps'])}]", data["maps"])
    )
    out.mkdir(parents=True, exist_ok=True)
    (out / OUTPUT).write_text(text)
    manifest = dict(
        source_rom_sha256=hashlib.sha256(rom).hexdigest(),
        tools=inputs(),
        output_sha256=hashlib.sha256(text.encode()).hexdigest(),
        tiles_bytes=len(data["tiles"]),
        tiles_stored_bytes=len(tiles_packet),
        maps_bytes=len(data["maps"]) * 2,
    )
    (out / MANIFEST).write_text(json.dumps(manifest, indent=2) + "\n")
    return manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated")
    parser.add_argument(
        "--check", action="store_true", help="exit 1 unless the generated file is current"
    )
    args = parser.parse_args()
    if args.check:
        sys.exit(0 if current(args.out, args.rom) else 1)
    manifest = extract(args.out, args.rom)
    print(
        f"tiles {manifest['tiles_bytes']} -> {manifest['tiles_stored_bytes']} bytes, maps {manifest['maps_bytes']} bytes"
    )


if __name__ == "__main__":
    main()
