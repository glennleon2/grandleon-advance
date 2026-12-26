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


def assets(rom):
    packets = Packets(rom)
    scenes = {"ct_ending_stars_packet": stars_scene(packets)}
    palettes = {
        "ct_ending_card_palette": packets.raw(CARD_PALETTE, PALETTE_ROW),
        "ct_ending_star_palette": packets.raw(STAR_PALETTE, PALETTE_ROW),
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
    out.mkdir(parents=True, exist_ok=True)
    (out / OUTPUT).write_text("".join(source), encoding="ascii")
    manifest = dict(source_rom_sha256=ROM_SHA256, packets=used, assets=sizes)
    (out / MANIFEST).write_text(json.dumps(manifest, indent=2) + "\n", encoding="ascii")
    print(json.dumps(sizes))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--out", default=ROOT / "build/generated")
    extract((ROOT / parser.parse_args().out).resolve())
