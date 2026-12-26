"""Extract the original overworld object scripts, cloud layer and sprites.

The world engine (bank C2) loads an era from its 23-byte descriptor at
C6:FD00[era] (C2:2C5C). Everything below is read straight from those packets:

  d[0x16] -> C6:FFE0  object script, decompressed to $7F:0400 and run by the
                      object VM (C2:0F63, opcode table C2:0F91)
  d[0x08] -> C6:FE20  BG3 2bpp chars, VRAM $7000
  d[0x14] -> C6:FF40  BG3 64x32 map, VRAM $7800 (clouds in 1000 A.D.)
  d[0x0C..0x0F] -> C6:FDF0  OBJ chars, VRAM $0000/$0800/$1000/$1800 (C2:2768)
  d[0x0A] -> C6:FEA0  palette, $7F:8C00 = CGRAM (C2:2882)
  d[0x0B] -> C6:FEA0  palette-cycle rows, $7E:C000 (C2:2930), copied by class
                      C2:1DD4 into the CGRAM staging buffer

plus the shared animation bank C3:E000-FFFF (C2:0E1D programs and C2:0D08
piece descriptors), the random table C0:FE00 (C2:2336) and the bird
velocities C6:F640 (C2:7598), and the sine table C0:F900 (C2:225E) that the
600 A.D. mist wave (C2:7652) reads. Each source was compared byte for byte with the
SNES oracle's VRAM/WRAM during the New Game opening (docs/world-ambient.md).
No screenshots or emulator state are used here. Run --help.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

import extract_opening_assets as opening
import gba_video
import world_script_walk
from extract_assets import ROOT, read_rom, c_array
from opening_content import WORLD_ERAS
from roms import snes_rom

ANIM_BANK = 0x3E000  # C3:E000, file offset
ANIM_SIZE = 0x2000
NATIVE_BANK = 0x20000  # bank C2, file offset
NATIVE_FIRST = 0x2E00  # the cartridge keeps C2:2E00-754F
NATIVE_SIZE = 0x4750
OBJ_SLOT = 0x1000  # bytes of OBJ VRAM per C6:FDF0 packet


def descriptor(rom, era):
    at = 0x60000 + int.from_bytes(rom[0x6FD00 + era * 2 : 0x6FD02 + era * 2], "little")
    return rom[at : at + 23]


def cloud_layer(rom, d, allow_low=False):
    """BG3 as GBA 4bpp tiles plus a 64x32 GBA map (two screen blocks).

    A 2bpp SNES palette k is CGRAM 4k..4k+3, i.e. GBA BG row k>>2 at entries
    (k&3)*4+p; the world's GBA palette keeps the CGRAM layout. GBA priority is
    per layer, so the extractor proves every low-priority BG3 entry is blank:
    in these eras BG3 is only the high-priority cloud/mist overlay.
    """
    if d[8] & 0x80:
        # Absent graphics selector: do not decode the following pointer table
        # as a CHR packet. This native resource is transparent.
        return bytes(32), 1, [0] * 2048
    chars = list(opening.maps.decode_tiles(opening.packet(rom, 0x6FE20, d[8]), 2))
    raw = opening.packet(rom, 0x6FF40, d[0x14])
    if len(raw) != 4096:
        raise ValueError("Original BG3 map is not 64x32")
    bank = gba_video.TileBank()
    entries = []
    for i in range(2048):
        e = raw[i * 2] | raw[i * 2 + 1] << 8
        tile, pal, high = e & 1023, (e >> 10) & 7, e & 0x2000
        pixels = chars[tile] if tile < len(chars) else [0] * 64
        if not any(pixels):
            entries.append(0)
            continue
        if not high and not allow_low:
            raise ValueError(
                "Original BG3 has a visible low-priority tile; one GBA layer cannot hold it"
            )
        pixels = [(pal & 3) * 4 + v if v else 0 for v in pixels]
        entries.append(
            gba_video.screen_entry(bank, pixels, bool(e & 0x4000), bool(e & 0x8000), pal >> 2)
        )
    # SNES 64x32 (SC size 1) and GBA 64x32 both store the left screen first.
    return b"".join(bank.tiles), len(bank.tiles), entries


def obj_tiles(rom, d):
    vram = bytearray(4 * OBJ_SLOT)
    for k, index in enumerate(d[0x0C:0x10]):
        if index & 0x80:
            continue
        data = opening.packet(rom, 0x6FDF0, index)
        # Packet2 occupies two slots (the recording/1999 effects). A later
        # selector may overwrite its following slot; an80 selector preserves it.
        size = min(len(data), len(vram) - k * OBJ_SLOT)
        vram[k * OBJ_SLOT : k * OBJ_SLOT + size] = data[:size]
    return b"".join(gba_video.pack4(t) for t in opening.maps.decode_tiles(bytes(vram), 4))


# C2:7389 builds the Epoch's time gauge. C2:71F9 decompresses entry $08 of
# the (source, destination) table at C2:7220 from the bank its caller loads
# (the LDA #bank operands below), to $7F:9000 or $7F:8C00.
GAUGE_TABLE = 0x27220
GAUGE_BANK_OPERANDS = (0x2738C, 0x273DB, 0x27407)
GAUGE_OBJ_ORDER = 0x27321  # C2:72D8: the source tile of OBJ tiles 0-63
GAUGE_OBJ_SECOND = 0x800  # C2:7390 sends $7F:9800 on as OBJ tiles 64-
GAUGE_PLANE_CHARS = 0x27371  # C2:7370 LDA C6:F700,X: two pixels a byte
GAUGE_PLANE_ROW = 0x40  # C2:7254: 32 (map, char) words per map row
GAUGE_PLANE_CELLS = 32


def gauge_packet(rom, entry):
    bank = rom[GAUGE_BANK_OPERANDS[entry]]
    source = int.from_bytes(rom[GAUGE_TABLE + entry * 4 : GAUGE_TABLE + entry * 4 + 2], "little")
    return opening.maps.lz_decompress(rom, (bank & 0x3F) << 16 | source)


def gauge_assets(rom):
    """The gauge's OBJ tiles (GBA 4bpp), CGRAM, and its Mode 7 plane: 32
    8bpp characters and the 32x32 cell pattern C2:7254 repeats 4x4."""
    objects = gauge_packet(rom, 0)
    order = rom[GAUGE_OBJ_ORDER : GAUGE_OBJ_ORDER + 64]
    if max(order) * 32 + 32 > GAUGE_OBJ_SECOND or len(objects) <= GAUGE_OBJ_SECOND:
        raise ValueError("Time gauge OBJ packet bounds changed")
    # $7F:9800 is sent 2 KiB long; past the packet's end it carries no tiles
    # the gauge draws, so the cartridge keeps the packet's own tiles only.
    planar = b"".join(objects[b * 32 : b * 32 + 32] for b in order) + objects[GAUGE_OBJ_SECOND:]
    obj_tiles = b"".join(gba_video.pack4(tile) for tile in opening.maps.decode_tiles(planar, 4))
    palette = words(gauge_packet(rom, 1))
    chars_at = int.from_bytes(rom[GAUGE_PLANE_CHARS : GAUGE_PLANE_CHARS + 3], "little") & 0x3FFFFF
    chars = bytes(
        nibble for byte in rom[chars_at : chars_at + 0x400] for nibble in (byte >> 4, byte & 15)
    )
    pattern = gauge_packet(rom, 2)
    plane_map = pattern[0 : GAUGE_PLANE_ROW * GAUGE_PLANE_CELLS : 2]
    if len(palette) != 256 or len(plane_map) != GAUGE_PLANE_CELLS**2 or max(plane_map) >= 32:
        raise ValueError("Time gauge palette or plane bounds changed")
    # The GBA shows colour 0 as transparent; the original plane has none.
    if any(0 in chars[cell * 64 : cell * 64 + 64] for cell in set(plane_map)):
        raise ValueError("Time gauge plane uses a transparent pixel")
    return dict(
        obj_tiles=obj_tiles,
        palette=palette,
        plane_chars=chars,
        plane_map=plane_map,
        obj_packet=objects,
    )


DITHER_PATTERN = 0x27C28  # C2:7BFE's 32 bytes for each 64-byte block


def dither_tiles(rom):
    """C2:7BD8's tile buffer as the OBJ tiles $E0-$E5 and $F0-$F5 that op 33
    sends it to: two blocks of thinning rows in planes 0 and 2, then colour 15."""
    buffer = bytearray(0x100) + b"\xff" * 0x40
    at = 0
    for value in rom[DITHER_PATTERN : DITHER_PATTERN + 32]:
        buffer[at] = buffer[at + 0x20] = value
        at += 2
        if at & 0x0F == 0:
            at += 0x30
    top, bottom = [], []
    for source, row in (
        (0x00, top),
        (0x40, bottom),
        (0x80, top),
        (0xC0, bottom),
        (0x100, top),
        (0x100, bottom),
    ):
        row.extend(opening.maps.decode_tiles(bytes(buffer[source : source + 0x40]), 4))
    return b"".join(gba_video.pack4(tile) for tile in top + bottom)


STORM_STILL_COLOUR = 3  # C6 script 0811 flashes colours 1 and 2 only


def storm_layer(rom):
    """C2:7AFC/7B20 with $6C and $0F: BG3's left screen of a storm, and its
    outline: the first and end column (first << 8 | end) on each of the 256
    lines, 0 where it is absent. The right screen is never scrolled into view
    and stays blank.

    Gaps inside the outline take the colour that never flashes. Over BG2 it
    makes the sea's own colour, which is what BG1 shows there on the SNES."""
    chars = list(opening.maps.decode_tiles(opening.packet(rom, 0x6FE20, 36), 2))
    raw = words(opening.packet(rom, 0x6FF40, 5))
    if len(raw) != 1024 or any((entry >> 10) & 7 for entry in raw):
        raise ValueError("Storm map bounds or palette changed")
    lines = [[0] * 256 for _ in range(256)]
    for at, entry in enumerate(raw):
        tile = entry & 1023
        # Entries past the packet name tiles the layer leaves blank.
        if tile >= len(chars):
            continue
        for index, value in enumerate(chars[tile]):
            y = index >> 3 ^ (7 if entry & 0x8000 else 0)
            x = index & 7 ^ (7 if entry & 0x4000 else 0)
            lines[(at >> 5) * 8 + y][(at & 31) * 8 + x] = value
    outline = []
    for line in lines:
        columns = [x for x, value in enumerate(line) if value]
        if columns and columns[-1] == 255:
            raise ValueError("Storm outline reaches the map's last column")
        outline.append(columns[0] << 8 | columns[-1] + 1 if columns else 0)
        for x in range(columns[0], columns[-1]) if columns else ():
            line[x] = line[x] or STORM_STILL_COLOUR
    bank = gba_video.TileBank()
    entries = []
    for at in range(1024):
        pixels = [
            value
            for line in lines[(at >> 5) * 8 : (at >> 5) * 8 + 8]
            for value in line[(at & 31) * 8 : (at & 31) * 8 + 8]
        ]
        entries.append(gba_video.screen_entry(bank, pixels, False, False, 0) if any(pixels) else 0)
    return b"".join(bank.tiles), len(bank.tiles), entries + [0] * 1024, outline


def story_graphics(rom, source):
    """The packets the era scripts load for their own story scenes."""
    wreck = opening.packet(rom, 0x6FDF0, 13)
    wreck_palette = words(opening.packet(rom, 0x6FEA0, 2))
    if len(wreck) != 192 * 32 or len(wreck_palette) != 64:
        raise ValueError("Wreckage graphics packet bounds changed")
    tiles = b"".join(gba_video.pack4(tile) for tile in opening.maps.decode_tiles(wreck, 4))
    source.append(
        c_array(
            "ct_world_wreck_tiles", "uint32_t", "[CT_WORLD_WRECK_TILE_WORDS]", words_le32(tiles)
        )
    )
    source.append(
        c_array("ct_world_wreck_palette", "uint16_t", "[CT_WORLD_WRECK_COLOURS]", wreck_palette)
    )
    source.append(
        c_array(
            "ct_world_dither_tiles",
            "uint32_t",
            "[CT_WORLD_DITHER_WORDS]",
            words_le32(dither_tiles(rom)),
        )
    )
    storm_tiles, storm_count, storm_map, storm_outline = storm_layer(rom)
    source.append(
        c_array(
            "ct_world_storm_tiles",
            "uint32_t",
            f"[{len(storm_tiles) // 4}]",
            words_le32(storm_tiles),
        )
    )
    source.append(c_array("ct_world_storm_map", "uint16_t", "[2048]", storm_map))
    source.append(c_array("ct_world_storm_outline", "uint16_t", "[256]", storm_outline))
    source.append(f"const uint16_t ct_world_storm_tile_count={storm_count};\n")


def words(data):
    return [int.from_bytes(data[i : i + 2], "little") for i in range(0, len(data), 2)]


def era_data(rom, era):
    d = descriptor(rom, era)
    completed = opening.completed_world(rom, era)
    script = opening.packet(rom, 0x6FFE0, d[0x16])
    if script[:1] != b"\x00":
        raise ValueError(f"World {era} script does not start with the object init opcode")
    tiles, tile_count, cloud_map = cloud_layer(rom, d, allow_low=True)
    raw_cloud = opening.packet(rom, 0x6FF40, d[0x14])
    chars = (
        list(opening.maps.decode_tiles(opening.packet(rom, 0x6FE20, d[8]), 2))
        if not d[8] & 0x80
        else []
    )
    low_cells = sum(
        not entry & 0x2000 and (entry & 1023) < len(chars) and any(chars[entry & 1023])
        for entry in words(raw_cloud)
    )
    if tile_count > 256:
        raise ValueError("Cloud layer exceeds its 256-tile char block")
    palette = words(opening.packet(rom, 0x6FEA0, d[0x0A]))
    obj_palette = [c & 0x7FFF for c in palette[128:256]]
    # C2:2D13-2D2C sets the shared Epoch and shadow colours in $7F:8D00.
    obj_palette[:4] = [
        0,
        *(int.from_bytes(rom[at : at + 2], "little") for at in (0x22D19, 0x22D20, 0x22D27)),
    ]
    # C2:2D3A-2D45 then copies C6:F620's black row over OBJ row 7 ($0B00).
    obj_palette[112:128] = words(rom[0x6F620:0x6F640])
    cycle = opening.packet(rom, 0x6FEA0, d[0x0B]) if not d[0x0B] & 0x80 else b""
    return dict(
        descriptor=d,
        script=script,
        cloud_tiles=tiles,
        cloud_tile_count=tile_count,
        cloud_map=cloud_map,
        obj_tiles=obj_tiles(rom, d),
        obj_palette=obj_palette,
        cycle=cycle,
        property_blocks=(
            completed["property_blocks"] if completed else opening.packet(rom, 0x6FF80, d[0x12])
        ),
        regions=opening.packet(rom, 0x6FFA0, d[0x13]),
        cloud_low_priority_cells=low_cells,
        cloud_graphics_absent=bool(d[8] & 0x80),
    )


def extract(rom, out):
    out.mkdir(parents=True, exist_ok=True)
    eras = {era: era_data(rom, era) for era in WORLD_ERAS}
    anim = rom[ANIM_BANK : ANIM_BANK + ANIM_SIZE]
    # Unused C3:E000 entries hold small garbage words; the runtime ignores
    # any pointer below the bank. Every real program lies inside it.
    if max(words(anim[:512])) >= 0xE000 + ANIM_SIZE:
        raise ValueError("C3:E000 animation pointers leave the extracted bank")
    source = [
        "/* Generated directly from the verified local USA ROM. Local use only. */\n"
        '#include "world_ambient_assets.h"\n'
    ]
    # The rest of bank C2 is 65816 code. The walk proves that every script
    # and table the engine reads lies inside the kept part.
    world_script_walk.check_native_window(rom, NATIVE_FIRST, NATIVE_SIZE)
    source.append(
        c_array(
            "ct_world_native_bank",
            "uint8_t",
            f"[{NATIVE_SIZE}]",
            rom[NATIVE_BANK + NATIVE_FIRST : NATIVE_BANK + NATIVE_FIRST + NATIVE_SIZE],
        )
    )
    source.append(c_array("ct_world_anim_bank", "uint8_t", f"[{ANIM_SIZE}]", anim))
    source.append(c_array("ct_world_random", "uint8_t", "[256]", rom[0xFE00:0xFF00]))
    source.append(c_array("ct_world_bird_velocity", "uint8_t", "[128]", rom[0x6F640:0x6F6C0]))
    source.append(c_array("ct_world_sine", "uint8_t", "[1024]", rom[0xF900:0xFD00]))
    source.append(c_array("ct_world_vehicle_tables", "uint8_t", "[1536]", rom[0xF300:0xF900]))
    party_packet = opening.packet(rom, 0x6FDF0, 0)
    party_tiles = b"".join(
        gba_video.pack4(tile) for tile in opening.maps.decode_tiles(party_packet, 4)
    )
    party_palette_packet = opening.packet(rom, 0x6FEA0, 0)
    if len(party_tiles) != 8192 or len(party_palette_packet) < 7 * 32:
        raise ValueError("Original world party graphics/palette packet bounds changed")
    party_palette = []
    for member in range(7):
        party_palette.extend(words(party_palette_packet[member * 32 : member * 32 + 16]))
    source.append(c_array("ct_world_party_tiles", "uint32_t", "[2048]", words_le32(party_tiles)))
    source.append(c_array("ct_world_party_palette", "uint16_t", "[56]", party_palette))
    # C2:27BC supplies C2:0F00's animation DMA source at $7E:C800.
    obj_animation = opening.packet(rom, 0x6FDF0, 1)
    if len(obj_animation) != OBJ_SLOT:
        raise ValueError("World OBJ animation packet is not 4096 bytes")
    animation_tiles = b"".join(
        gba_video.pack4(tile) for tile in opening.maps.decode_tiles(obj_animation, 4)
    )
    source.append(
        c_array(
            "ct_world_obj_anim_tiles",
            "uint32_t",
            "[CT_WORLD_OBJ_ANIM_BYTES / 4]",
            words_le32(animation_tiles),
        )
    )
    # C2:2D91 (story $D4 on): the Black Omen's OBJ tiles (C6:FDF0 packet 3), its
    # palette row (C6:FEA0 packet 3) and its glow rows at $7E:C600 (packet 18).
    omen_packet = opening.packet(rom, 0x6FDF0, 3)
    omen_palette = words(opening.packet(rom, 0x6FEA0, 3))
    omen_cycle = opening.packet(rom, 0x6FEA0, 18)
    if len(omen_packet) != 0x800 or len(omen_palette) != 16 or len(omen_cycle) != 224:
        raise ValueError("Black Omen world graphics packet bounds changed")
    omen_tiles = b"".join(
        gba_video.pack4(tile) for tile in opening.maps.decode_tiles(omen_packet, 4)
    )
    source.append(
        c_array(
            "ct_world_omen_tiles", "uint32_t", "[CT_WORLD_OMEN_TILE_WORDS]", words_le32(omen_tiles)
        )
    )
    source.append(c_array("ct_world_omen_palette", "uint16_t", "[16]", omen_palette))
    source.append(
        c_array("ct_world_omen_cycle", "uint8_t", "[CT_WORLD_OMEN_CYCLE_BYTES]", omen_cycle)
    )
    gauge = gauge_assets(rom)
    source.append(
        c_array(
            "ct_world_gauge_obj_tiles",
            "uint32_t",
            "[CT_WORLD_GAUGE_OBJ_TILES * 8]",
            words_le32(gauge["obj_tiles"]),
        )
    )
    source.append(c_array("ct_world_gauge_palette", "uint16_t", "[256]", gauge["palette"]))
    source.append(
        c_array("ct_world_gauge_plane_chars", "uint32_t", "[512]", words_le32(gauge["plane_chars"]))
    )
    source.append(
        c_array("ct_world_gauge_plane_map", "uint32_t", "[256]", words_le32(gauge["plane_map"]))
    )
    source.append(c_array("ct_world_shake_bytes", "uint8_t", "[448]", rom[:448]))
    source.append(c_array("ct_world_color_steps", "uint8_t", "[64]", rom[0x22062:0x220A2]))
    # C2:7AFC/7B20, C6:E028/E04D: Arris's world recording resource loads.
    recording_descriptor = bytearray(23)
    recording_descriptor[8], recording_descriptor[20] = 0x22, 2
    recording_tiles, recording_tile_count, recording_map = cloud_layer(rom, recording_descriptor)
    recording_objects = b"".join(
        gba_video.pack4(tile)
        for tile in opening.maps.decode_tiles(opening.packet(rom, 0x6FDF0, 2), 4)
    )
    recording_palette = words(opening.packet(rom, 0x6FEA0, 1))
    if len(recording_objects) != 8192 or len(recording_palette) != 80:
        raise ValueError("Original recording OBJ resource bounds changed")
    source.append(
        c_array(
            "ct_recording_cloud_tiles",
            "uint32_t",
            f"[{len(recording_tiles) // 4}]",
            words_le32(recording_tiles),
        )
    )
    source.append(c_array("ct_recording_cloud_map", "uint16_t", "[2048]", recording_map))
    source.append(
        c_array("ct_recording_obj_tiles", "uint32_t", "[2048]", words_le32(recording_objects))
    )
    source.append(c_array("ct_recording_obj_palette", "uint16_t", "[80]", recording_palette))
    source.append(
        "const CtWorldRecordingAssets ct_world_recording={"
        f"ct_recording_cloud_tiles,ct_recording_cloud_map,ct_recording_obj_tiles,ct_recording_obj_palette,{recording_tile_count},2048"
        + "};\n"
    )
    story_graphics(rom, source)
    initializers = []
    for era, e in eras.items():
        pre = f"ct_world{era}"
        source.append(c_array(pre + "_script", "uint8_t", f"[{len(e['script'])}]", e["script"]))
        source.append(
            c_array(
                pre + "_cloud_tiles",
                "uint32_t",
                f"[{len(e['cloud_tiles']) // 4}]",
                words_le32(e["cloud_tiles"]),
            )
        )
        source.append(c_array(pre + "_cloud_map", "uint16_t", "[2048]", e["cloud_map"]))
        source.append(c_array(pre + "_obj_tiles", "uint32_t", "[4096]", words_le32(e["obj_tiles"])))
        source.append(c_array(pre + "_obj_palette", "uint16_t", "[128]", e["obj_palette"]))
        source.append(c_array(pre + "_property_blocks", "uint8_t", "[512]", e["property_blocks"]))
        if len(e["regions"]) != 3072:
            raise ValueError("World music-region map is not96x64 packed nibbles")
        source.append(c_array(pre + "_regions", "uint8_t", "[3072]", e["regions"]))
        cycle = e["cycle"] or b"\0"
        source.append(c_array(pre + "_cycle", "uint8_t", f"[{len(cycle)}]", cycle))
        initializers.append(
            f"    [{era}]={{{pre}_script,{pre}_cloud_tiles,{pre}_cloud_map,{pre}_obj_tiles,"
            f"{pre}_obj_palette,{pre}_property_blocks,{pre}_regions,{pre}_cycle,{len(e['script'])},{e['cloud_tile_count']},"
            f"{len(e['cycle'])}}},"
        )
    source.append(
        "const CtWorldAmbientEra ct_world_ambient[CT_WORLD_AMBIENT_ERAS]={\n"
        + "\n".join(initializers)
        + "\n};\n"
    )
    (out / "world_ambient_assets.c").write_text("".join(source), encoding="ascii")
    manifest = dict(
        rom_sha256=hashlib.sha256(rom).hexdigest(),
        obj_animation=dict(
            source="C6:FDF0 packet 1",
            bytes=len(obj_animation),
            sha256=hashlib.sha256(obj_animation).hexdigest(),
        ),
        vehicle_tables=dict(
            source="C0:F300-F8FF", bytes=1536, sha256=hashlib.sha256(rom[0xF300:0xF900]).hexdigest()
        ),
        time_gauge=dict(
            source="C2:7389 (C3:8000, C6:FB00, C6:2000, C6:F700)",
            obj_tiles=len(gauge["obj_tiles"]) // 32,
            obj_sha256=hashlib.sha256(gauge["obj_packet"]).hexdigest(),
            plane_sha256=hashlib.sha256(gauge["plane_chars"] + gauge["plane_map"]).hexdigest(),
        ),
        party_graphics=dict(
            source="C6:FDF0 packet0",
            bytes=len(party_packet),
            sha256=hashlib.sha256(party_packet).hexdigest(),
        ),
        party_palette=dict(
            source="C6:FEA0 packet0",
            bytes=len(party_palette_packet),
            sha256=hashlib.sha256(party_palette_packet).hexdigest(),
        ),
        eras={
            era: dict(
                descriptor=e["descriptor"].hex(" "),
                script_bytes=len(e["script"]),
                script_sha256=hashlib.sha256(e["script"]).hexdigest(),
                cloud_tiles=e["cloud_tile_count"],
                cycle_bytes=len(e["cycle"]),
                property_selector=e["descriptor"][0x12],
                property_sha256=hashlib.sha256(e["property_blocks"]).hexdigest(),
                region_selector=e["descriptor"][0x13],
                region_sha256=hashlib.sha256(e["regions"]).hexdigest(),
                cloud_low_priority_cells=e["cloud_low_priority_cells"],
                cloud_priority_adaptation="Low cells share the high cloud layer"
                if e["cloud_low_priority_cells"]
                else None,
                cloud_graphics_absent=e["cloud_graphics_absent"],
            )
            for era, e in eras.items()
        },
    )
    (out / "world-ambient-manifest.json").write_text(
        json.dumps(manifest, indent=2), encoding="ascii"
    )
    return manifest


def words_le32(data):
    return [int.from_bytes(data[i : i + 4], "little") for i in range(0, len(data), 4)]


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated")
    args = parser.parse_args()
    print(json.dumps(extract(read_rom(args.rom), args.out), indent=2))


if __name__ == "__main__":
    main()
