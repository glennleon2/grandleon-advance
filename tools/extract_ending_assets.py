"""Extract the art of the native ending sequences (C3 entries 10-15) from the original ROM.

The original loads LZ packets and raw palette rows through the pointer table at FE:0000
($7E:3691, $36AA). This step decodes them once and stores each picture in the layout the
GBA shows, as one deflate packet a scene expands on entry.
"""

import argparse
import hashlib
import json

from extract_assets import ROOT, ROM_SHA256, c_array, read_rom
from gba_video import pack4
from gfx import decode_tiles
from lz import lz_decompress
from storage_codec import deflate_packet

TABLE = 0x3E0000
OUTPUT = "ending_assets.c"
MANIFEST = "ending-assets-manifest.json"

STARS = 0x33
CARD_TILES = 0x8D
CARD_MAP = 0xD5
CARD_PALETTE = 0xA8
STAR_PALETTE = 0x39
PALETTE_ROW = 32
ROOM_PATTERNS = 0x362220  # pointers to the rooms' third-layer characters
WHIRL_SET = 9
WHIRL_CHARACTERS = slice(0x1D, 0x21)
WHIRL_COLOUR = 4  # CGRAM $15-$17 are colours 5-7 of the second row
GROUND_TILES = 0x7E
GROUND_MAP = (0x81, 0xD2)  # its upper and lower 64 rows
FOREST_MAP = 0x84
WORLD_SPRITES = 0x87
SHIP = 0xD8
SHIP_WIDTH, SHIP_STRIDE = 32, 64
WORLD_COLOURS = (0x96, 0x99, 0x9C, 0x9F)
WORLD_SPRITE_COLOURS, SHIP_COLOURS = 0x90, 0xA5
PLANET_TILES, PLANET_MAP = 0xCF, 0xB1
PLANET_TILE_COUNT = 0xA4  # $8C6D
GLITTER_TILES = 0xC0
PLANET_COLOURS = 0x54  # an LZ packet, from CGRAM $10
CARD_COMET_COLOURS, CARD_TEXT_COLOURS = 0xA2, 0xAB  # $8DFD, $8E0A
MOON_TILES, MOON_MAP = 0xB7, 0xBA
CLOUD_TILES, FRONT_CLOUDS, BACK_CLOUDS = 0xC6, 0xC9, 0xCC
SKY_COLOURS, SKY_COLOUR_BYTES = 0x93, 96
BALLOON_TILES, BALLOON_ORDER = 0xBD, 0xB4
# The first tile and tile count of each `$A3` view: the pointers of $7E:9D25 from $D800.
BALLOON_VIEWS = {"far": (0, 128), "moon": (128, 64), "top": (192, 64), "cloud": (256, 64)}
WORLD_LATE_COLOURS = 0x8A  # an LZ packet, unlike the others


class Packets:
    """The FE:0000 pointer table, with a record of what was read."""

    def __init__(self, rom):
        self.rom = rom
        self.used = {}

    def _keep(self, slot, source, data):
        self.used[f"{slot:02X}"] = dict(
            source_file_offset=source, bytes=len(data), sha256=hashlib.sha256(data).hexdigest()
        )
        return data

    def compressed(self, slot):
        at = TABLE + slot
        source = int.from_bytes(self.rom[at : at + 3], "little") & 0x3FFFFF
        return self._keep(slot, source, bytes(lz_decompress(self.rom, source)))

    def raw(self, slot, size):
        at = TABLE + slot
        source = TABLE + int.from_bytes(self.rom[at : at + 2], "little")
        return self._keep(slot, source, bytes(self.rom[source : source + size]))


def tiles4(planar):
    return b"".join(pack4(tile) for tile in decode_tiles(planar, 4))


def text_map(entries, tile_count):
    """SNES BG map words as GBA text map words."""
    result = bytearray()
    for at in range(0, len(entries), 2):
        word = entries[at] | entries[at + 1] << 8
        tile = word & 0x3FF
        if tile >= tile_count:
            raise ValueError(f"Map tile {tile} is outside its {tile_count} loaded tiles")
        entry = tile | (word >> 14 & 3) << 10 | (word >> 10 & 7) << 12
        result += entry.to_bytes(2, "little")
    return bytes(result)


def stars_scene(packets):
    """FF2D: sprites, card tiles and card map."""
    stars = tiles4(packets.compressed(STARS))
    card = tiles4(packets.compressed(CARD_TILES))
    return stars + card + text_map(packets.compressed(CARD_MAP), len(card) // 32)


def ship_sheet(packets):
    """The Epoch's headings: one 4-bit pixel a byte, its rows padded to twice their width."""
    sheet = packets.compressed(SHIP)
    rows = [sheet[at : at + SHIP_STRIDE] for at in range(0, len(sheet), SHIP_STRIDE)]
    if any(any(row[SHIP_WIDTH:]) for row in rows) or max(sheet) > 15:
        raise ValueError("The Epoch's sheet is wider or deeper than its known shape")
    pixels = b"".join(row[:SHIP_WIDTH] for row in rows)
    return bytes(pixels[at] | pixels[at + 1] << 4 for at in range(0, len(pixels), 2))


def world_scene(packets):
    """The world of FF2A, FF2B, FF2E and FF2F."""
    ground = packets.compressed(GROUND_TILES)
    maps = b"".join(packets.compressed(slot) for slot in GROUND_MAP)
    if 0 in ground or max(ground) > 127:
        raise ValueError("The ground uses colour 0 or a sprite colour")
    colours = b"".join(packets.raw(slot, 256) for slot in WORLD_COLOURS)
    colours += packets.raw(WORLD_SPRITE_COLOURS, 64) + packets.compressed(WORLD_LATE_COLOURS)
    colours += packets.raw(SHIP_COLOURS, PALETTE_ROW)
    return {
        "ct_ending_ground_packet": ground,
        "ct_ending_world_packet": maps + tiles4(packets.compressed(WORLD_SPRITES)),
        "ct_ending_forest_packet": packets.compressed(FOREST_MAP),
        "ct_ending_ship_packet": ship_sheet(packets),
        "ct_ending_world_palette_packet": colours,
    }


def planet_scene(packets):
    """The planet as 8bpp characters and a 32x32 affine map, then the glitter's 4bpp tiles."""
    planar = packets.compressed(PLANET_TILES)[: PLANET_TILE_COUNT * 64]
    tiles = b"".join(bytes(tile) for tile in decode_tiles(planar, 8))
    plane = packets.compressed(PLANET_MAP)[::2]
    if max(plane) >= PLANET_TILE_COUNT:
        raise ValueError("The planet's map names a tile the original does not load")
    # Colour 3 is black throughout, and adding it to the planet shows nothing. As a clear pixel it
    # also lets the comet's sprites blend with the planet.
    glitter = b"".join(
        pack4(bytes(pixel % 3 for pixel in tile))
        for tile in decode_tiles(packets.compressed(GLITTER_TILES), 2)
    )
    return tiles + plane + glitter


def planet_colours(packets):
    return (
        packets.compressed(PLANET_COLOURS)
        + packets.raw(CARD_COMET_COLOURS, PALETTE_ROW)
        + packets.raw(CARD_TEXT_COLOURS, PALETTE_ROW)
    )


def sky_scene(packets):
    """The moon as 8bpp characters and a 16x16 affine map, then the clouds' tiles and maps."""
    nibbles = packets.compressed(MOON_TILES)  # $353C: two Mode 7 pixels a byte, the low one first
    moon = b"".join(bytes((pair & 15, pair >> 4)) for pair in nibbles)
    plane = packets.compressed(MOON_MAP)
    rows = [plane[at : at + 64] for at in range(0, len(plane), 64)]
    if any(any(row[16:]) for row in rows) or any(any(row) for row in rows[16:]):
        raise ValueError("The moon's map is larger than 16 characters")
    if max(plane) >= len(moon) // 64:
        raise ValueError("The moon's map names a character the original does not load")
    clouds = tiles4(packets.compressed(CLOUD_TILES))
    maps = b"".join(
        text_map(packets.compressed(slot), len(clouds) // 32)
        for slot in (FRONT_CLOUDS, BACK_CLOUDS)
    )
    return moon + b"".join(row[:16] for row in rows[:16]) + clouds + maps


def balloon_views(packets):
    """$7E:85F3 puts the sheet's tiles in order over the world's sprites, still in the buffer."""
    sheet = bytearray(packets.compressed(WORLD_SPRITES))
    tiles = packets.compressed(BALLOON_TILES)
    sheet[: len(tiles)] = tiles
    order = packets.compressed(BALLOON_ORDER)
    ordered = tiles4(b"".join(sheet[tile * 32 : tile * 32 + 32] for tile in order))
    return {
        f"ct_ending_balloon_{name}_packet": ordered[first * 32 : (first + count) * 32]
        for name, (first, count) in BALLOON_VIEWS.items()
    }


def whirl(rom):
    """FF9B's four characters in the colours the rooms keep them in."""
    at = ROOM_PATTERNS + WHIRL_SET * 3
    pointer = int.from_bytes(rom[at : at + 3], "little") & 0x3FFFFF
    characters = list(decode_tiles(lz_decompress(rom, pointer), 2))[WHIRL_CHARACTERS]
    return b"".join(
        pack4(bytes(pixel + WHIRL_COLOUR if pixel else 0 for pixel in tile)) for tile in characters
    )


def assets(rom):
    packets = Packets(rom)
    scenes = {
        "ct_ending_stars_packet": stars_scene(packets),
        **world_scene(packets),
        "ct_ending_planet_packet": planet_scene(packets),
        "ct_ending_planet_palette_packet": planet_colours(packets),
        "ct_ending_sky_packet": sky_scene(packets),
        **balloon_views(packets),
    }
    palettes = {
        "ct_ending_card_palette": packets.raw(CARD_PALETTE, PALETTE_ROW),
        "ct_ending_star_palette": packets.raw(STAR_PALETTE, PALETTE_ROW),
        "ct_ending_sky_palette": packets.raw(SKY_COLOURS, SKY_COLOUR_BYTES),
    }
    return scenes, palettes, packets.used


def words(data):
    data += bytes(-len(data) % 4)
    return [int.from_bytes(data[i : i + 4], "little") for i in range(0, len(data), 4)]


def extract(out):
    rom = read_rom()
    if hashlib.sha256(rom).hexdigest() != ROM_SHA256:
        raise ValueError("The ending art requires the verified original USA ROM")
    scenes, palettes, used = assets(rom)
    source = ['/* The endings\' original art. Local use only. */\n#include "ending_assets.h"\n']
    sizes = {}
    for name, data in scenes.items():
        packet = words(deflate_packet(data))
        source.append(c_array(name, "uint32_t", f"[{len(packet)}]", packet))
        sizes[name] = dict(expanded=len(data), stored=len(packet) * 4)
    for name, data in palettes.items():
        source.append(c_array(name, "uint8_t", f"[{len(data)}]", data))
        sizes[name] = dict(expanded=len(data), stored=len(data))
    tiles = words(whirl(rom))
    source.append(c_array("ct_portal_whirl_tiles", "uint32_t", f"[{len(tiles)}]", tiles))
    sizes["ct_portal_whirl_tiles"] = dict(expanded=len(tiles) * 4, stored=len(tiles) * 4)
    out.mkdir(parents=True, exist_ok=True)
    (out / OUTPUT).write_text("".join(source), encoding="ascii")
    manifest = dict(source_rom_sha256=ROM_SHA256, packets=used, assets=sizes)
    (out / MANIFEST).write_text(json.dumps(manifest, indent=2) + "\n", encoding="ascii")
    print(json.dumps(sizes))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--out", default=ROOT / "build/generated")
    extract((ROOT / parser.parse_args().out).resolve())
