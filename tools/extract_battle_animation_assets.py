"""Extract original native battle palettes, death masks and number/move motion.

The original sword is already present in Crono's assembly/sheet (including
palette indices 13..15). It is not a separate effect object. Reuse the native
pre-tiled opening sprite frames and append these three palette colours.

Source: pinned BelthasarProject 9dcdf6261fa1b85ad282bfa82222350008633032,
src/move.c ctVmC2F5ED (C2/F5ED), src/field.c ctAnimengPcBlit (C1/1C4A),
and src/battle/battle.c CtBattlePcPoseStage (CC/E97E). CD/010A's death masks and
FD/E962's red-only fade were verified through REA against this cartridge;
CF/E781 reads the D1/5E10/5E49 digit-row motion. Original cell ownership is
retained in Blue Imp per-pixel threshold rasters before GBA tile packing.
These are lookup data in game ROM, never a runtime software framebuffer.
MIT notice in
third_party/belthasar/LICENSE. Generated cartridge data is local-use only.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from collections import Counter
from pathlib import Path

from extract_assets import ROOT, ROM_SHA256, read_rom
import sprites
from lz import lz_decompress
import port_font
from roms import snes_rom

WEAPON_COUNT = 90
PALETTE_MAP = 0x0D6CEC
PALETTE_BASE = 0x114B00
STRIKE_ASSEMBLIES = (0x50, 0x51, 0x52, 0x53, 0x54)
DISSOLVE_INCREMENTS = 0x0EEFEA
DISSOLVE_MASKS = 0x0EF1C2
DISSOLVE_RED_RECORD = 0x0EEFE1
POPUP_STEPS = (0x115E10, 0x115E49)
# Semibold port glyphs occupy two vertically stacked GBA tiles each.
POPUP_CHARACTERS = "0123456789MIS"
MOVE_SINE = 0x00F900
ATB_CAPS = 0x3F9230
ATB_FILL = 0x3F92D0
ATB_PALETTES = 0x3F9C68


def object_effect_sheet(rom: bytes, sheet: int) -> bytes:
    """CD:1368/1488/152E: reconstruct one original 32-tile OBJ packet.

    The pool is stored as two or three planes plus a palette-quadrant mask,
    with source flips in the descriptor. Decode before GBA nibble packing.
    """
    quadrant = u16(rom, 0x0FE000 + sheet * 2)
    result = bytearray()
    for tile in range(32):
        word = u16(rom, 0x0FA000 + sheet * 64 + tile * 2)
        # CD/1383 copies the word into CC9D *and* CC9F: the second
        # 16-tile row repeats the same palette quadrants, rather than
        # shifting beyond the 16-bit word. Bow's all-zero word hid this.
        q = (quadrant >> (((tile & 8) >> 3) * 8 + (tile & 6))) & 3
        mask = u16(rom, 0x0D1300 + q * 2)
        src = 0x100000 + ((word & 0x1FFF) << 3)
        raw = bytearray(32)
        for row in range(8):
            p0, p1 = rom[src + row * 2 : src + row * 2 + 2]
            raw[row * 2 : row * 2 + 2] = bytes((p0, p1))
            high = (p0 | p1) * 0x101 & mask
            if not word & 0x2000:
                third = rom[src + 16 + row]
                high = (high | third) & mask
                high = ((high >> 8) | (high << 8)) & 65535
                high |= third
            raw[16 + row * 2 : 18 + row * 2] = high.to_bytes(2, "little")
        if word & 0x8000:
            for half in (0, 16):
                raw[half : half + 16] = b"".join(
                    raw[half + row * 2 : half + row * 2 + 2] for row in reversed(range(8))
                )
        if word & 0x4000:
            raw = bytearray(int(f"{value:08b}"[::-1], 2) for value in raw)
        result.extend(raw)
    return bytes(result)


def gato_song_effect(rom: bytes) -> dict:
    """Enemy tech10's original 16x16 note cells and animation records.

    CD:5596 selects sheetsC8..CB/00..01, D1:1ED6's LZ cell packet,
    CD:F089's palette records and CE:C280's object animation. The first
    three records of the cell packet have one 16x16 cell each. Keep source
    pixel indices and flips intact before converting to GBA tile order.
    """
    config_offset = 0x0D5526 + 0x10 * 7
    config = rom[config_offset : config_offset + 7]
    if config != bytes.fromhex("10 c8 00 0d 0f 0f 5b"):
        raise ValueError("Unsupported Gato song effect configuration")
    sheets = list(range(config[1], config[1] + 4)) + list(range(config[2], config[2] + 2))
    atlas = b"".join(object_effect_sheet(rom, index) for index in sheets)
    packet_offset = 0x110000 + u16(rom, 0x110060 + config[3] * 2)
    packet = lz_decompress(rom, packet_offset)
    if len(packet) != 18:
        raise ValueError("Gato song cell packet no longer contains three cells")
    frames = []
    tile_codes = []
    attributes = []
    for offset in range(0, len(packet), 6):
        header, mask, tile, attribute, tail0, tail1 = packet[offset : offset + 6]
        if (header, mask, tail0, tail1) != (0x11, 0x80, 0xFF, 0xFF):
            raise ValueError("Unsupported Gato song cell layout")
        code = tile | ((attribute & 1) << 8)
        tile_codes.append(code)
        attributes.append(attribute)
        packed = bytearray()
        for source in (code, code + 1, code + 16, code + 17):
            raw = atlas[(source - 0xC0) * 32 : (source - 0xC0 + 1) * 32]
            if len(raw) != 32:
                raise ValueError("Gato note references an unloaded effect tile")
            decoded = list(sprites.decode_tiles(raw, 4))[0]
            packed.extend(decoded[x] | (decoded[x + 1] << 4) for x in range(0, 64, 2))
        frames.append(bytes(packed))
    palette_record = 0x0D0000 + u16(rom, 0x0D6A2C + config[4] * 2)
    palette_id, flags = rom[palette_record : palette_record + 2]
    if flags != 2:
        raise ValueError("Gato song palette no longer uses its third quadrant")
    palette = [0] * 16
    start = 1 + (flags & 3) * 4
    palette[start : start + 3] = [
        u16(rom, 0x114100 + palette_id * 6 + color * 2) for color in range(3)
    ]
    # The song writes only9..11. Its opaque index12 retains field OBJ
    # row0's old colour: the genuine opening-route Gato state holds Marle's
    # twelve-colour sprite record there (E4:0018..002F), even though her
    # live battle palette is row6. Use that source-verified retained colour
    # as the atlas default; a host with field palette-slot history can
    # override12 independently without changing the original note pixels.
    _, _, sprite_palettes, _ = sprites.parse_tables(rom)
    marle = sprites.read_header(rom, 1)
    inherited_offset = sprite_palettes[marle["palette"]] + 11 * 2
    palette[12] = u16(rom, inherited_offset)
    animation_offset = 0x0E0000 + u16(rom, 0x0D666E + config[5] * 2)
    animations = [
        rom[animation_offset + i * 16 : animation_offset + (i + 1) * 16] for i in range(2)
    ]
    if animations[0] != bytes.fromhex("00 f8 f8 06 01 f8 f8 06 02 f8 f8 06 21 f8 f8 06"):
        raise ValueError("Unsupported Gato stationary-note animation")
    return dict(
        tiles=frames,
        palette=palette,
        tile_codes=tile_codes,
        attributes=attributes,
        animations=animations,
        config_offset=config_offset,
        config=config,
        sheets=sheets,
        packet_offset=packet_offset,
        packet=packet,
        palette_record=palette_record,
        palette_id=palette_id,
        palette_flags=flags,
        inherited_palette_offset=inherited_offset,
        animation_offset=animation_offset,
        counts=[
            sum(bool((byte >> shift) & 15) for byte in frame for shift in (0, 4))
            for frame in frames
        ],
    )


def cyclone_effect(rom: bytes) -> dict:
    """Crono's Cyclone (tech1) whirl: CD:45A6+7 stages sheets DA..DD/EF..F0,
    D1:0060[20]'s LZ packet of four 32x32 frames (2x2 16x16 cells; frames
    2 and 3 repeat 0 and 1 turned by H+V flips), CD:692C[1]'s palette
    record and CD:656E[1]'s animation set in bank CE. Track 8 plays
    animation 0 (02 00): four [frame/end, dx, dy, dwell] records whose
    offsets from Crono's foot carry the whirl round him.
    """
    config_offset = 0x0D45A6 + 1 * 7
    config = rom[config_offset : config_offset + 7]
    if config != bytes.fromhex("01 da ef 20 01 01 ff"):
        raise ValueError("Unsupported Cyclone effect configuration")
    sheets = list(range(config[1], config[1] + 4)) + list(range(config[2], config[2] + 2))
    atlas = b"".join(object_effect_sheet(rom, index) for index in sheets)
    packet_offset = 0x110000 + u16(rom, 0x110060 + config[3] * 2)
    packet = lz_decompress(rom, packet_offset)
    if len(packet) != 52:
        raise ValueError("Cyclone packet no longer contains four 2x2 frames")
    codes, frames = [], []
    for offset in range(0, 52, 13):
        record = packet[offset : offset + 13]
        if record[:3] != bytes((0x22, 0xC0, 0xC0)) or record[11:] != b"\xff\xff":
            raise ValueError("Unsupported Cyclone frame layout")
        cells = []
        for k in range(4):
            tile, attribute = record[3 + k * 2], record[4 + k * 2]
            code = tile | ((attribute & 1) << 8)
            if code not in codes:
                codes.append(code)
            # SNES OBJ attribute bit7 = V flip, bit6 = H flip.
            cells.append((codes.index(code), (attribute >> 6) & 3))
        frames.append(cells)
    tiles = []
    for code in codes:
        packed = bytearray()
        for source in (code, code + 1, code + 16, code + 17):
            raw = atlas[(source - 0xC0) * 32 : (source - 0xC0 + 1) * 32]
            if len(raw) != 32:
                raise ValueError("Cyclone references an unloaded effect tile")
            decoded = list(sprites.decode_tiles(raw, 4))[0]
            packed.extend(decoded[x] | (decoded[x + 1] << 4) for x in range(0, 64, 2))
        tiles.append(bytes(packed))
    palette_record = 0x0D0000 + u16(rom, 0x0D692C + config[4] * 2)
    palette_id, flags = rom[palette_record : palette_record + 2]
    palette = [0] * 16
    start = 1 + (flags & 3) * 4
    palette[start : start + 3] = [
        u16(rom, 0x114100 + palette_id * 6 + color * 2) for color in range(3)
    ]
    animation_offset = 0x0E0000 + u16(rom, 0x0D656E + config[5] * 2)
    animation = rom[animation_offset : animation_offset + 16]
    if [animation[i] & 0x1F for i in range(0, 16, 4)] != [0, 1, 2, 3] or not animation[12] & 0x20:
        raise ValueError("Unsupported Cyclone whirl animation")
    return dict(
        tiles=tiles,
        frames=frames,
        codes=codes,
        palette=palette,
        animation=[animation[i : i + 4] for i in range(0, 16, 4)],
        config_offset=config_offset,
        config=config,
        sheets=sheets,
        packet_offset=packet_offset,
        packet=packet,
        palette_record=palette_record,
        palette_id=palette_id,
        palette_flags=flags,
        animation_offset=animation_offset,
    )


def crossbow_effect(rom: bytes) -> dict:
    """Bow17 far/critical record CD:4114 loads sheets0A..0D/0E..0F.

    The projectile uses12E vertically and12C horizontally, followed by
    expanding impact rings108,10C,10E. Each16x16 cell uses
    T,T+1,T+10,T+11. CE:8910 supplies the direction groups and flips;
    D1:02E2 supplies the compressed cell tile/attribute records.
    """
    if rom[0x0D4114:0x0D4119] != bytes((10, 14, 5, 20, 2)):
        raise ValueError("Unsupported Bow far effect record")
    atlas = b"".join(object_effect_sheet(rom, index) for index in range(10, 16))
    frames = []
    for tile in (0x12E, 0x108, 0x10C, 0x10E, 0x12C):
        packed = bytearray()
        for source in (tile, tile + 1, tile + 16, tile + 17):
            raw = atlas[(source - 0xC0) * 32 : (source - 0xC0 + 1) * 32]
            decoded = list(sprites.decode_tiles(raw, 4))[0]
            packed.extend(decoded[x] | (decoded[x + 1] << 4) for x in range(0, 64, 2))
        frames.append(bytes(packed))
    # CE:0439's60:00 /60:01 use CD:EE9B words06/00: three colours
    # in OBJ palette0 slots1..3, then slot0 remains transparent.
    palette_ids = [u16(rom, 0x0DEE9B + index * 2) for index in range(2)]
    palettes = [
        [0] + [u16(rom, 0x114100 + p * 6 + k * 2) for k in range(3)] + [0] * 12 for p in palette_ids
    ]
    return dict(
        tiles=frames,
        palettes=palettes,
        palette_ids=palette_ids,
        tile_codes=[0x12E, 0x108, 0x10C, 0x10E, 0x12C],
        frame_palette=[0, 1, 1, 1, 0],
        counts=[
            sum(bool((byte >> shift) & 15) for byte in frame for shift in (0, 4))
            for frame in frames
        ],
    )


def u16(rom: bytes, pos: int) -> int:
    return rom[pos] | rom[pos + 1] << 8


def pack_2bpp_rows(rom: bytes, offset: int) -> list[int]:
    rows = []
    for y in range(8):
        plane0, plane1 = rom[offset + y * 2 : offset + y * 2 + 2]
        rows.append(
            sum(
                (((plane0 >> (7 - x)) & 1) | (((plane1 >> (7 - x)) & 1) << 1)) << (x * 2)
                for x in range(8)
            )
        )
    return rows


def port_popup_glyphs() -> dict:
    """Semibold 5x7 port glyphs, with a one-pixel edge in 8x16 OBJ cells."""
    font = port_font.glyphs()
    tiles = []
    for character in POPUP_CHARACTERS:
        ink = {
            (x + 1, y + 1)
            for x, column in enumerate(font[ord(character) - 32])
            for y in range(7)
            if column >> y & 1
        }
        ink |= {(x + 1, y) for x, y in ink}
        edge = {
            (x + dx, y + dy)
            for x, y in ink
            for dx, dy in ((-1, 0), (1, 0), (0, -1), (0, 1), (1, 1))
        } - ink
        rows = [0] * 16
        for pixels, colour in ((edge, 15), (ink, 13)):
            for x, y in pixels:
                if not 0 <= x < 8 or not 0 <= y < 16:
                    raise ValueError("Port feedback glyph exceeds its OBJ cell")
                rows[y] |= colour << (x * 4)
        tiles.extend((rows[:8], rows[8:]))
    # Quantized preview colours: warm white damage, green healing, dark edge.
    colours = [[0x6FFF, 0x0820], [0x53F2, 0x0820]]
    return dict(tiles=tiles, colours=colours)


def dissolve_tables(rom: bytes) -> dict:
    """CD/00CA calls CD/010A twice per level; derive rather than fit a matrix.

    CD/012B adds CE/EFEA[CD01&7], with CD01=7 from CD/00A0. The low3
    counter bits pick a two-plane AND mask; bits3..5 pick an8x8 tile row.
    Every call clears that bit in all four SNES planes, across all corpse
    tiles. The64 consecutive calls form32 levels, exactly two pixels each.
    """
    kind = rom[0x0D00A1]  # CD/00A0 LDA #07, then STA CD01.
    increment = rom[DISSOLVE_INCREMENTS + (kind & 7)]
    order = [-1] * 64
    masks = [u16(rom, DISSOLVE_MASKS + index * 2) for index in range(8)]
    counter = 0
    for call in range(64):
        counter = (counter + increment) & 255
        mask = masks[counter & 7]
        clear = (~mask) & 255
        if (mask >> 8) != (mask & 255) or not clear or clear & (clear - 1):
            raise ValueError("Dissolve mask no longer clears one bit per plane")
        column = 7 - (clear.bit_length() - 1)
        pixel = ((counter & 0x38) >> 3) * 8 + column
        if order[pixel] != -1:
            raise ValueError("Dissolve counter revisited a pixel before64 calls")
        order[pixel] = call // 2
    if sorted(order) != [step for step in range(32) for _ in range(2)]:
        raise ValueError("Dissolve no longer has exactly32 two-pixel levels")
    # CD/00A5 copies CE/EFE1..E9 into the mode4 red-only palette record.
    record = rom[DISSOLVE_RED_RECORD : DISSOLVE_RED_RECORD + 9]
    if record != bytes.fromhex("40 c0 0f 10 00 01 01 00 ff"):
        raise ValueError("Unsupported death recolour palette record")
    accumulator = record[7]
    accumulators = []
    while accumulator < record[8]:
        accumulator = min(record[8], accumulator + record[3])
        accumulators.append(accumulator)
    # FD/E962 uses the multiplier's HIGH byte; green and blue remain live.
    red = [
        [component + ((acc * (31 - component)) >> 8) for component in range(32)]
        for acc in accumulators
    ]
    if len(red) != 16:
        raise ValueError("Death red fade no longer has sixteen frames")
    return dict(
        order=order,
        red=red,
        increment=increment,
        masks=masks,
        red_record=record,
        red_accumulators=accumulators,
    )


def compose_dissolve_mask(rom: bytes, sprite: int, frame: int, order) -> dict:
    """Preserve the original frontmost opaque cell's local8x8 coordinates.

    Sprite raster packing changes tile origins. For mixed-offset poses a
    repeated screen-relative pattern is wrong: gather the threshold beside
    each pixel while composing its original cell, before cropping/repacking.
    The first original OAM cell wins, exactly as sprites.compose_frame does.
    """
    _, gfx, _, assemblies = sprites.parse_tables(rom)
    header = sprites.read_header(rom, sprite)
    tiles = list(sprites.decode_tiles(sprites.read_sprite_graphics(rom, gfx, header["bitmap"]), 4))
    chips, offsets, units = sprites.assembly_frame(rom, assemblies, header, frame)
    size, origin = 96, 40
    pixels = [0] * (size * size)
    levels = [255] * (size * size)
    for cell in range(units):
        ox, oy = offsets[cell]
        for quad in range(4):
            word = chips[cell * 4 + quad]
            source = word & 0x7FF
            if source >= len(tiles):
                continue
            tile = tiles[source]
            lx, ly = sprites.CHIP_LOCAL[quad]
            for y in range(8):
                for x in range(8):
                    value = tile[
                        (7 - y if word & 0x8000 else y) * 8 + (7 - x if word & 0x4000 else x)
                    ]
                    px, py = origin + ox + lx + x, origin + oy + ly + y
                    if not value or not (0 <= px < size and 0 <= py < size):
                        continue
                    pos = py * size + px
                    if pixels[pos]:
                        continue
                    pixels[pos] = value
                    levels[pos] = order[y * 8 + x]
    reference, _, _, _ = sprites.compose_frame(rom, sprite, frame)
    if pixels != reference:
        raise ValueError(
            f"Dissolve pixel ownership differs from native sprite{sprite} frame{frame}"
        )
    opaque = [pos for pos, value in enumerate(pixels) if value]
    if not opaque:
        return dict(x=0, y=0, width=0, height=0, levels=b"", pixels=b"")
    x0, x1 = min(p % size for p in opaque), max(p % size for p in opaque) + 1
    y0, y1 = min(p // size for p in opaque), max(p // size for p in opaque) + 1

    def crop(values):
        return bytes(
            value for y in range(y0, y1) for value in values[y * size + x0 : y * size + x1]
        )

    return dict(
        x=x0 - origin,
        y=y0 - origin,
        width=x1 - x0,
        height=y1 - y0,
        levels=crop(levels),
        pixels=crop(pixels),
    )


def decode(rom: bytes) -> dict:
    palette_ids = rom[PALETTE_MAP : PALETTE_MAP + WEAPON_COUNT]
    palettes = [
        [u16(rom, PALETTE_BASE + index * 6 + color * 2) for color in range(3)]
        for index in palette_ids
    ]
    _, gfx, _, assemblies = sprites.parse_tables(rom)
    header = sprites.read_header(rom, 0)
    source_graphics = sprites.read_sprite_graphics(rom, gfx, header["bitmap"])
    source_tiles = len(source_graphics) // 32
    extracted_assemblies = {
        frame
        for action in range(64)
        for frames, _ in sprites.build_anim(rom, 0, action)
        for frame in frames
    }
    proof = []
    for frame in STRIKE_ASSEMBLIES:
        chips, offsets, _ = sprites.assembly_frame(rom, assemblies, header, frame)
        pixels, _, size, origin = sprites.compose_frame(rom, 0, frame)
        counts = Counter(pixels)
        proof.append(
            dict(
                assembly=frame,
                assembly_offset=assemblies[0] + frame * 40,
                max_sheet_tile=max(chip & 0x7FF for chip in chips),
                weapon_pixels=[counts[color] for color in range(13, 16)],
                native_opening_frame=frame in extracted_assemblies,
                raster_sha256=hashlib.sha256(bytes(pixels)).hexdigest(),
            )
        )
        if not any(counts[color] for color in range(13, 16)):
            raise ValueError(f"Crono strike {frame:02X} lost embedded weapon colours")
        if max(chip & 0x7FF for chip in chips) >= source_tiles:
            raise ValueError(f"Crono strike {frame:02X} references missing sheet tiles")
        if frame not in extracted_assemblies:
            raise ValueError(f"Crono strike {frame:02X} absent from opening frame extraction")
    dissolve = dissolve_tables(rom)
    popup = []
    for source in POPUP_STEPS:
        steps = rom[source : source + 57]
        if steps.index(0x80) != 56:
            raise ValueError("Original popup no longer has56 steps and a terminator")
        y = 0
        curve = []
        for step in steps[:56]:
            y += step - 256 if step >= 128 else step
            curve.append(y)
        popup.append(curve + [y])
    digits = port_popup_glyphs()
    # Original idle12/13 have independently offset16x16 cells. Publish a
    # phase only when every nonblank cell agrees, never guess a common one.
    imp_header = sprites.read_header(rom, 268)
    imp_frames = {
        frame
        for action in range(64)
        for frames, _ in sprites.build_anim(rom, 268, action)
        for frame in frames
    }
    imp_phases = [[255, 255] for _ in range(256)]
    imp_masks = {}
    mixed = []
    for frame in imp_frames:
        chips, offsets, _ = sprites.assembly_frame(rom, assemblies, imp_header, frame)
        phases = {
            (x & 7, y & 7)
            for cell, (x, y) in enumerate(offsets)
            if any(word & 0x7FF for word in chips[cell * 4 : cell * 4 + 4])
        }
        if len(phases) == 1:
            imp_phases[frame] = list(next(iter(phases)))
        else:
            mixed.append(frame)
        imp_masks[frame] = compose_dissolve_mask(rom, 268, frame, dissolve["order"])
    mask_refs = [-1] * 256
    unique_masks = []
    mask_keys = {}
    for frame in sorted(imp_masks):
        mask = imp_masks[frame]
        key = (mask["x"], mask["y"], mask["width"], mask["height"], mask["levels"])
        if key not in mask_keys:
            mask_keys[key] = len(unique_masks)
            unique_masks.append(mask)
        mask_refs[frame] = mask_keys[key]
    sine = rom[MOVE_SINE : MOVE_SINE + 256 * 4 : 4]
    atb_caps = [pack_2bpp_rows(rom, ATB_CAPS + cap * 16) for cap in range(2)]
    atb_fill = [pack_2bpp_rows(rom, ATB_FILL + fill * 16) for fill in range(9)]
    atb_palettes = [
        [u16(rom, ATB_PALETTES + (row * 4 + color) * 2) for color in range(4)] for row in range(2)
    ]
    mask_bytes = sum(len(mask["levels"]) for mask in unique_masks)
    bow = crossbow_effect(rom)
    gato = gato_song_effect(rom)
    cyclone = cyclone_effect(rom)
    manifest = dict(
        rom_sha256=ROM_SHA256,
        weapon_count=WEAPON_COUNT,
        palette_map_offset=PALETTE_MAP,
        palette_base_offset=PALETTE_BASE,
        weapon_palette_bytes=WEAPON_COUNT * 3 * 2,
        rom_bytes=WEAPON_COUNT * 3 * 2
        + 64
        + 16 * 32
        + 2 * 57
        + 256 * 2
        + 256
        + 256 * 12
        + mask_bytes
        + 192
        + 5 * 128
        + 2 * 32
        + 5
        + 3 * 128
        + 32
        + 32,
        work_ram_bytes=0,
        additional_obj_tiles=16,
        gato_song=dict(
            tech=0x10,
            config_offset=gato["config_offset"],
            config_hex=gato["config"].hex(" "),
            sheets=gato["sheets"],
            packet_offset=gato["packet_offset"],
            packet_hex=gato["packet"].hex(" "),
            tile_codes=gato["tile_codes"],
            attributes=gato["attributes"],
            width=16,
            height=16,
            opaque_pixels=gato["counts"],
            palette_record_offset=gato["palette_record"],
            palette_id=gato["palette_id"],
            palette_flags=gato["palette_flags"],
            palette=gato["palette"],
            inherited_palette_offset=gato["inherited_palette_offset"],
            inherited_palette_rule="Slot12 is retained field OBJ row0 colour; default matches the verified Marle opening-route palette",
            animation_offset=gato["animation_offset"],
            animation_hex=[a.hex(" ") for a in gato["animations"]],
            rom_bytes=448,
            work_ram_bytes=0,
            sha256=[hashlib.sha256(frame).hexdigest() for frame in gato["tiles"]],
        ),
        cyclone=dict(
            tech=1,
            config_offset=cyclone["config_offset"],
            config_hex=cyclone["config"].hex(" "),
            sheets=cyclone["sheets"],
            packet_offset=cyclone["packet_offset"],
            packet_hex=cyclone["packet"].hex(" "),
            tile_codes=cyclone["codes"],
            frames=[[list(cell) for cell in frame] for frame in cyclone["frames"]],
            palette_record_offset=cyclone["palette_record"],
            palette_id=cyclone["palette_id"],
            palette_flags=cyclone["palette_flags"],
            palette=cyclone["palette"],
            animation_offset=cyclone["animation_offset"],
            animation_hex=[bytes(a).hex(" ") for a in cyclone["animation"]],
            sha256=[hashlib.sha256(t).hexdigest() for t in cyclone["tiles"]],
        ),
        crossbow=dict(
            weapon=17,
            record_offset=0x0D4114,
            sheets=list(range(10, 16)),
            tile_codes=bow["tile_codes"],
            opaque_pixels=bow["counts"],
            palette_ids=bow["palette_ids"],
            frame_palette=bow["frame_palette"],
            sha256=[hashlib.sha256(frame).hexdigest() for frame in bow["tiles"]],
        ),
        crono_sheet_offset=gfx[0],
        crono_sheet_tiles=source_tiles,
        crono_assembly_offset=assemblies[0],
        strike_proof=proof,
        wood_sword=dict(
            item_id=1,
            palette_id=palette_ids[1],
            palette_offset=PALETTE_BASE + palette_ids[1] * 6,
            colors=palettes[1],
        ),
        dissolve=dict(
            increment_offset=DISSOLVE_INCREMENTS + 7,
            increment=dissolve["increment"],
            masks_offset=DISSOLVE_MASKS,
            masks=dissolve["masks"],
            order=dissolve["order"],
            red_record_offset=DISSOLVE_RED_RECORD,
            red_record_hex=dissolve["red_record"].hex(" "),
            red_accumulators=dissolve["red_accumulators"],
        ),
        popup=dict(
            step_offsets=list(POPUP_STEPS),
            dy=popup,
            lifetime_frames=57,
            font_source="third_party/adafruit-gfx/caption_font.c",
            characters=POPUP_CHARACTERS,
            weight="semibold",
            cell_size=[8, 16],
            advance=9,
            tile_bytes=len(digits["tiles"]) * 32,
            colours=digits["colours"],
            gba_indices=[13, 15],
        ),
        imp_dissolve=dict(
            phases=imp_phases,
            mixed_frames=sorted(mixed),
            valid_frames=sorted(imp_frames),
            unique_masks=len(unique_masks),
            mask_bytes=mask_bytes,
            descriptor_bytes=256 * 12,
            masks={
                str(frame): {k: v for k, v in mask.items() if k not in ("levels", "pixels")}
                for frame, mask in imp_masks.items()
            },
        ),
        move_sine=dict(offset=MOVE_SINE, stride=4, count=256),
        atb=dict(
            caps_offset=ATB_CAPS,
            cap_codes=[0x5D, 0x5E],
            caps=atb_caps,
            palette_offset=ATB_PALETTES,
            palettes=atb_palettes,
            fill_offset=ATB_FILL,
            fill_codes=list(range(0x67, 0x70)),
            fill=atb_fill,
            caps_attribute=0x29,
            ready_attribute=0x29,
            charging_attribute=0x2D,
        ),
    )
    return dict(
        palettes=palettes,
        palette_ids=palette_ids,
        manifest=manifest,
        dissolve_order=dissolve["order"],
        dissolve_red=dissolve["red"],
        popup_dy=popup,
        popup_digits=digits,
        imp_dissolve_phase=imp_phases,
        imp_masks=imp_masks,
        imp_mask_refs=mask_refs,
        imp_unique_masks=unique_masks,
        move_sine=sine,
        atb_caps=atb_caps,
        atb_palettes=atb_palettes,
        atb_fill=atb_fill,
        crossbow=bow,
        gato_song=gato,
        cyclone=cyclone,
    )


def extract(rom: bytes, output: Path) -> dict:
    data = decode(rom)
    output.mkdir(parents=True, exist_ok=True)
    source = (
        "/* Generated from the verified local USA ROM; local use only. */\n"
        '#include "battle_animation_assets.h"\n'
    )
    source += "const uint16_t ct_battle_weapon_palettes[90][3] __attribute__((aligned(4))) = {\n"
    source += ",\n".join("    {" + ",".join(map(str, row)) + "}" for row in data["palettes"])
    source += "\n};\n"
    source += "const uint8_t ct_battle_dissolve_order[64] = {\n"
    source += ",\n".join(
        "    " + ",".join(map(str, data["dissolve_order"][row : row + 8]))
        for row in range(0, 64, 8)
    )
    source += "\n};\n"
    source += "const uint8_t ct_battle_dissolve_red[16][32] = {\n"
    source += ",\n".join("    {" + ",".join(map(str, row)) + "}" for row in data["dissolve_red"])
    source += "\n};\n"
    source += "const int8_t ct_battle_popup_dy[2][57] = {\n"
    source += ",\n".join("    {" + ",".join(map(str, row)) + "}" for row in data["popup_dy"])
    source += "\n};\n"
    source += "const uint32_t ct_battle_popup_tiles[CT_BATTLE_POPUP_TILES][8] __attribute__((aligned(4))) = {\n"
    source += ",\n".join(
        "    {" + ",".join(map(str, tile)) + "}" for tile in data["popup_digits"]["tiles"]
    )
    source += "\n};\n"
    source += "const uint16_t ct_battle_popup_colours[2][2] = {\n"
    source += ",\n".join(
        "    {" + ",".join(map(str, row)) + "}" for row in data["popup_digits"]["colours"]
    )
    source += "\n};\n"
    source += "const uint8_t ct_battle_imp_dissolve_phase[256][2] = {\n"
    source += ",\n".join(
        "    {" + ",".join(map(str, row)) + "}" for row in data["imp_dissolve_phase"]
    )
    source += "\n};\n"
    for index, mask in enumerate(data["imp_unique_masks"]):
        source += f"static const uint8_t imp_dissolve_levels_{index}[{len(mask['levels'])}] = {{\n"
        values = mask["levels"]
        source += ",\n".join(
            "    " + ",".join(map(str, values[row : row + 32])) for row in range(0, len(values), 32)
        )
        source += "\n};\n"
    source += "const CtBattleDissolveMask ct_battle_imp_dissolve_masks[256] = {\n"
    descriptors = []
    for reference in data["imp_mask_refs"]:
        if reference < 0:
            descriptors.append("    {0,0,0,0,0}")
        else:
            mask = data["imp_unique_masks"][reference]
            descriptors.append(
                "    {%d,%d,%d,%d,imp_dissolve_levels_%d}"
                % (mask["x"], mask["y"], mask["width"], mask["height"], reference)
            )
    source += ",\n".join(descriptors) + "\n};\n"
    source += "const uint8_t ct_battle_move_sine[256] = {\n"
    source += ",\n".join(
        "    " + ",".join(map(str, data["move_sine"][row : row + 32])) for row in range(0, 256, 32)
    )
    source += "\n};\n"
    for name, height, width in [("atb_caps", 2, 8), ("atb_palettes", 2, 4), ("atb_fill", 9, 8)]:
        source += f"const uint16_t ct_battle_{name}[{height}][{width}] = {{\n"
        source += ",\n".join("    {" + ",".join(map(str, row)) + "}" for row in data[name])
        source += "\n};\n"
    source += "const uint32_t ct_battle_crossbow_tiles[CT_BATTLE_CROSSBOW_FRAMES][32] __attribute__((aligned(4))) = {\n"
    source += (
        ",\n".join(
            "    {"
            + ",".join(str(int.from_bytes(frame[i : i + 4], "little")) for i in range(0, 128, 4))
            + "}"
            for frame in data["crossbow"]["tiles"]
        )
        + "\n};\n"
    )
    source += "const uint16_t ct_battle_crossbow_palettes[2][16] = {\n"
    source += (
        ",\n".join("    {" + ",".join(map(str, row)) + "}" for row in data["crossbow"]["palettes"])
        + "\n};\n"
    )
    source += (
        "const uint8_t ct_battle_crossbow_frame_palette[CT_BATTLE_CROSSBOW_FRAMES] = {0,1,1,1,0};\n"
    )
    source += "const uint32_t ct_battle_gato_song_tiles[CT_BATTLE_GATO_SONG_FRAMES][32] __attribute__((aligned(4))) = {\n"
    source += (
        ",\n".join(
            "    {"
            + ",".join(str(int.from_bytes(frame[i : i + 4], "little")) for i in range(0, 128, 4))
            + "}"
            for frame in data["gato_song"]["tiles"]
        )
        + "\n};\n"
    )
    source += "const uint16_t ct_battle_gato_song_palette[16] = {"
    source += ",".join(map(str, data["gato_song"]["palette"])) + "};\n"
    source += "const uint8_t ct_battle_gato_song_animations[2][4][4] = {\n"
    source += (
        ",\n".join(
            "    {"
            + ",".join(
                "{" + ",".join(map(str, animation[i : i + 4])) + "}" for i in range(0, 16, 4)
            )
            + "}"
            for animation in data["gato_song"]["animations"]
        )
        + "\n};\n"
    )
    cyclone = data["cyclone"]

    def signed(v):
        return v - 256 if v > 127 else v

    source += "const uint32_t ct_battle_cyclone_tiles[CT_BATTLE_CYCLONE_CELLS][32] __attribute__((aligned(4))) = {\n"
    source += (
        ",\n".join(
            "    {"
            + ",".join(str(int.from_bytes(cell[i : i + 4], "little")) for i in range(0, 128, 4))
            + "}"
            for cell in cyclone["tiles"]
        )
        + "\n};\n"
    )
    source += "const uint8_t ct_battle_cyclone_frames[4][4][2] = {\n"
    source += (
        ",\n".join(
            "    {" + ",".join("{%d,%d}" % cell for cell in frame) + "}"
            for frame in cyclone["frames"]
        )
        + "\n};\n"
    )
    source += (
        "const uint16_t ct_battle_cyclone_palette[16] = {"
        + ",".join(map(str, cyclone["palette"]))
        + "};\n"
    )
    source += "const int8_t ct_battle_cyclone_animation[4][4] = {\n"
    source += (
        ",\n".join(
            "    {%d,%d,%d,%d}" % (a[0] & 0x1F, signed(a[1]), signed(a[2]), a[3])
            for a in cyclone["animation"]
        )
        + "\n};\n"
    )
    (output / "battle_animation_assets.c").write_text(source, encoding="ascii")
    (output / "battle_animation_manifest.json").write_text(
        json.dumps(data["manifest"], indent=2) + "\n", encoding="ascii"
    )
    return data["manifest"]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated")
    args = parser.parse_args()
    print(json.dumps(extract(read_rom(args.rom), args.out), indent=2))


if __name__ == "__main__":
    main()
