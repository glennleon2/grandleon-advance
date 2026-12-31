"""Decode SNES shop descriptions, equipment pictures and preview operands.

The map window palette is fitted from the port's dialogue art. Empty ROM
descriptions stay empty. CC:2EB1 is selected by C2:F2F3. C2:916E's operands are retained for the
read-only native equipment comparison, rather than using battle attack power.
"""

from __future__ import annotations
import argparse
import hashlib
import json
from collections import Counter
from pathlib import Path
import port_font
import portrait_colours
from extract_assets import ROOT, read_rom
from extract_events import cstring
import text
import sprites
import ds_names
from extract_opening_assets import sprite_priority_frame
import gba_video
import element_badges
import extras_text
import item_type_icons
from battle_text import DESCRIPTION_PIXELS, full_words, letter_case
from item_details import item_details, item_line
import restored_items
from nds_runtime_assets import item_discovery_map
from roms import snes_rom

# Pixel rectangles in screen order. Each row has two 8px edges and a
# 32px repeating centre (the C2:EEF5 fill pattern is four tiles wide).
PORT_WINDOWS = {
    "battle_mode": ((8, 96, 224, 48),),
    "file": tuple(
        (0, 0, width * 8, height * 8)
        for width, height in (
            (4, 2),
            (24, 2),
            (10, 11),
            (18, 11),
            (28, 3),
            (9, 3),
            (10, 3),
            (14, 3),
            (6, 3),
            (7, 3),
            (8, 3),
        )
    ),
    "field_root": ((0, 0, 96, 104), (0, 104, 96, 56), (96, 0, 144, 160)),
    # Title, body and footer of the settings, field-menu and Extras pages.
    "page": ((8, 0, 224, 24), (8, 24, 224, 112), (8, 136, 224, 24)),
    # The same for the settings, whose twelve rows need a taller body.
    "settings": ((8, 0, 224, 20), (8, 20, 224, 118), (8, 138, 224, 22)),
    # The party page's two columns. The second also holds the stable's stats.
    "party_active": ((8, 24, 120, 112),),
    "party_reserve": ((128, 24, 104, 112),),
    # The tech page's member card and list, over a one-line footer.
    "tech": ((8, 24, 88, 112), (96, 24, 136, 112)),
    # The status page's member and progress, beside its stats.
    "status": ((8, 24, 136, 84), (8, 108, 136, 52), (144, 24, 88, 136)),
    # A card and a list for the equipment pages, over a footer of two lines.
    "equipment": ((8, 24, 88, 106), (96, 24, 136, 106), (8, 130, 224, 30)),
    "bag": ((8, 24, 224, 106),),
    # The developer menu splits the page's middle panel: list, then description.
    "developer": ((8, 24, 224, 70), (8, 94, 224, 42)),
    # What an Arena match is about, shown before it begins.
    "arena": ((8, 0, 224, 40),),
    "map": ((0, 0, 240, 16), (32, 32, 176, 96)),
    "shop": (
        (0, 0, 240, 24),
        (0, 24, 88, 24),
        (0, 48, 88, 24),
        (0, 72, 88, 32),
        (88, 24, 152, 80),
        (0, 104, 240, 56),
    ),
    # The actions, and the monster or its trip, on the stable's first page.
    "stable": ((8, 24, 120, 40), (8, 64, 120, 72)),
    # The left column of its training question and of the return of a trip.
    "training": ((8, 24, 88, 40), (8, 64, 88, 72)),
    # The monster and its stats, under the title of the Arena's shop.
    "arena_shop": ((0, 24, 88, 136), (88, 24, 152, 136)),
    "arena_items": ((0, 104, 240, 40), (0, 144, 240, 16)),
}
# The name icons' two-bit pixels, and the icon before a magic tech.
ICON_OUTLINE, ICON_INK = 1, 3
MAGIC_STAR = 0x2F
ART_RAMP = 1
STRIP_EDGE = 8
STRIP_REPEAT = 32


def dialogue_window_rows(art, theme, width, height):
    image = gba_video.window_image(
        art, theme, width, height, gba_video.WINDOW_CROPS[theme], palette=range(8)
    )
    for line, pixels in enumerate(image):
        shade = gba_video.window_shade(line, height)
        inks = tuple(range(ART_RAMP + shade * 8, ART_RAMP + (shade + 1) * 8))
        yield bytes(0 if pixel is None else inks[pixel] for pixel in pixels)


def port_windows(art):
    """Intern cropped, shaded row strips shared by all bitmap window layouts."""
    strips = {}
    layouts = {}
    for name, rectangles in PORT_WINDOWS.items():
        windows = []
        for x, y, width, height in rectangles:
            assert x % 4 == 0 and width % 4 == 0
            assert width >= 2 * STRIP_EDGE
            indices = []
            for theme in range(gba_video.WINDOW_COLOURS):
                for row in dialogue_window_rows(art, theme, width, height):
                    left = row[:STRIP_EDGE]
                    middle = row[STRIP_EDGE:-STRIP_EDGE][:STRIP_REPEAT].ljust(STRIP_REPEAT, b"\0")
                    right = row[-STRIP_EDGE:]
                    inner_width = width - 2 * STRIP_EDGE
                    copies = (inner_width + STRIP_REPEAT - 1) // STRIP_REPEAT
                    assert row == left + (middle * copies)[:inner_width] + right
                    indices.append(strips.setdefault(left + middle + right, len(strips)))
            windows.append((x, y, width, height, indices))
        layouts[name] = windows
    return strips, layouts


FILE_WINDOW_COLOURS = 32


def file_window_themes(art):
    """Fit each file theme to one palette, sampled across the full dialogue ramp."""
    for dim in (False, True):
        for theme in range(gba_video.WINDOW_COLOURS):

            def file_colour(rgb):
                return (rgb & 0x7BDE) >> 1 if dim else rgb

            ramp = [
                [file_colour(rgb) for rgb in shades]
                for shades in gba_video.window_ramp(art["window_colors"][theme])
            ]
            counts = Counter()
            for _, _, width, height in PORT_WINDOWS["file"]:
                for row in dialogue_window_rows(art, theme, width, height):
                    for ink in row:
                        if ink:
                            shade, tone = divmod(ink - ART_RAMP, 8)
                            counts[ramp[shade][tone]] += 1
            yield gba_video.fit_window_palette(counts, ramp, FILE_WINDOW_COLOURS)


def port_window_source(art):
    strips, layouts = port_windows(art)
    source = [f"const uint32_t ct_port_window_strips[{len(strips)}][CT_WINDOW_STRIP_WORDS] = {{\n"]
    for strip in strips:
        words = [int.from_bytes(strip[i : i + 4], "little") for i in range(0, len(strip), 4)]
        source.append("    {" + ",".join(map(str, words)) + "},\n")
    source.append("};\n")
    file_themes = list(file_window_themes(art))
    source.append("const CtFileWindowTheme ct_file_window_themes[16] = {\n")
    for colours, remap in file_themes:
        inks = [ink for shade in remap for ink in shade]
        source.append(
            "    {{" + ",".join(map(str, colours)) + "}, {" + ",".join(map(str, inks)) + "}},\n"
        )
    source.append("};\n")
    for name, windows in layouts.items():
        for index, (_, _, _, _, rows) in enumerate(windows):
            source.append(f"static const uint16_t {name}_window_rows_{index}[] = {{\n")
            for offset in range(0, len(rows), 16):
                source.append("    " + ",".join(map(str, rows[offset : offset + 16])) + ",\n")
            source.append("};\n")
        source.append(f"const CtPortWindow ct_{name}_windows[{len(windows)}] = {{\n")
        for index, (x, y, width, height, _) in enumerate(windows):
            source.append(f"    {{{name}_window_rows_{index},{x},{y},{width},{height}}},\n")
        source.append("};\n")
    stored_bytes = len(strips) * (STRIP_EDGE * 2 + STRIP_REPEAT)
    stored_bytes += sum(
        2 * len(rows) + 8 for windows in layouts.values() for _, _, _, _, rows in windows
    )
    stored_bytes += len(file_themes) * (FILE_WINDOW_COLOURS * 2 + gba_video.WINDOW_RAMP_STEPS * 8)
    return "".join(source), stored_bytes


# Name-entry windows as (x, y, width, height) pixels on the 240-pixel screen.
# The portrait/name window and the keyboard window are both centred; the
# runtime places the portrait and name relative to NAMING_NAME_WINDOW's x
# (src/render/render_menu_art.inc NAME_PANEL_X).
# CT_NAMING_MAX_TILES and CT_NAMING_OBJ_BYTES in src/menu/shop_assets.h.
NAMING_MAX_TILES, NAMING_OBJ_BYTES = 413, 3776
NAMING_NAME_WINDOW = (28, 0, 184, 56)
NAMING_KEYBOARD_WINDOW = (8, 56, 224, 104)
NAMING_PROMPT_WINDOW = (0, 72, 240, 40)


def naming_window_images(rom, rectangles):
    """Compose the naming BG using the dialogue window borders and gradient."""
    art = gba_video.menu_art(rom)
    pictures = []
    for theme in range(gba_video.WINDOW_COLOURS):
        pixels = bytearray(240 * 160)
        for x, y, width, height in rectangles:
            for line, row in enumerate(dialogue_window_rows(art, theme, width, height)):
                start = ((y + line) * 240) + x
                for offset, ink in enumerate(row):
                    if ink:
                        pixels[start + offset] = ink
        pictures.append(bytes(pixels))
    return pictures


def naming_bases(rom):
    """Rasterize the keyboard and windows before deduplicating the BG tiles.

    The selected portrait and editable name remain runtime overlays. Keep
    the menu font, including its shadow and six-pixel advance.
    """
    font = port_font.menu_pixels()
    pictures = naming_window_images(rom, (NAMING_NAME_WINDOW, NAMING_KEYBOARD_WINDOW))
    grid = gba_video.menu_art(rom)["grid"]
    for index, picture in enumerate(pictures):
        pixels = bytearray(picture)
        for key, char in enumerate(grid):
            if isinstance(char, int):
                char = chr(char)
            data = font[ord(char) - 32]
            for dx, dy, ink in ((1, 1, 245), (0, 0, 241)):
                x = 32 + key % 10 * 20 + dx
                y = 62 + key // 10 * 12 + dy
                for col, row in data:
                    pixels[(y + row) * 240 + x + col] = ink
        pictures[index] = bytes(pixels)
    return pictures


def naming_tiles(rom, pictures=None):
    """Lossless8bpp naming BGs and original4bpp cursor/font OBJs.

    A theme's normal/prompt maps share one tile bank. The keyboard, windows,
    prompt wording, shadows and RGB5 palette remain identical to Mode4.
    """
    pictures = naming_bases(rom) if pictures is None else pictures
    art = portrait_colours.menu_art(rom)
    font = port_font.menu_pixels()
    prompt_windows = naming_window_images(rom, (NAMING_PROMPT_WINDOW,))
    backgrounds, palettes = [], []

    def write_text(pixels, x, y, value):
        for offset, char in enumerate(value):
            data = font[ord(char) - 32]
            for dx, dy, ink in ((1, 1, 245), (0, 0, 241)):
                for col, row in data:
                    pixels[(y + dy + row) * 240 + x + offset * 6 + dx + col] = ink

    for colour, picture in enumerate(pictures):
        prompted = bytearray(picture)
        for i, ink in enumerate(prompt_windows[colour]):
            if ink:
                prompted[i] = ink
        write_text(prompted, 12, 82, "Enter a name, then push the")
        write_text(prompted, 12, 94, "Start Button.")
        tiles, lookup, tilemaps = [], {}, []
        for raster in (picture, prompted):
            tilemap = [0] * 1024
            for ty in range(20):
                for tx in range(30):
                    tile = b"".join(
                        raster[(ty * 8 + y) * 240 + tx * 8 : (ty * 8 + y) * 240 + tx * 8 + 8]
                        for y in range(8)
                    )
                    if tile not in lookup:
                        lookup[tile] = len(tiles)
                        tiles.append(tile)
                    tilemap[ty * 32 + tx] = lookup[tile]
            tilemaps.append(tilemap)
        if len(tiles) > NAMING_MAX_TILES:
            raise ValueError("Naming tiles exceed the existing menu-cache backup budget")
        backgrounds.append(
            dict(tiles=b"".join(tiles), maps=tilemaps, pictures=(bytes(picture), bytes(prompted)))
        )
        palette = [0] * 256
        for shade in range(16):
            for index, value in enumerate(art["window_colors"][colour]):
                channels = [
                    max(0, min(31, ((value >> shift) & 31) + 8 - shade)) for shift in (0, 5, 10)
                ]
                palette[1 + shade * 8 + index] = channels[0] | channels[1] << 5 | channels[2] << 10
        for index in range(1, 16):
            palette[145 + index] = art["logo_palette"][index]
            palette[161 + index] = art["obj_palette"][index]
        for index, value in (
            (240, 0x2061),
            (241, 0x7FFF),
            (242, 0x739C),
            (243, 0x1F9F),
            (244, 0x5E50),
            (245, 0x0C63),
        ):
            palette[index] = value
        palettes.append(palette)

    def pack_region(pixels, width, x0, y0, w, h):
        return b"".join(
            gba_video.pack4(
                [pixels[(y0 + ty + y) * width + x0 + tx + x] for y in range(8) for x in range(8)]
            )
            for ty in range(0, h, 8)
            for tx in range(0, w, 8)
        )

    # The cuff is separate from the palm. Drop it so the fingertip can
    # sit next to the selection without covering the preceding glyph.
    hand = b"".join(bytes(art["hand"][y * 16 + 3 : (y + 1) * 16]) + bytes(3) for y in range(16))
    icons = [pack_region(icon, 16, 0, 0, 16, 16) for icon in (hand, art["arrow"])]
    glyphs = []
    # The name-entry keyboard exposes ASCII only; the accent is used by
    # item labels in the ordinary UI font, not by this OBJ glyph atlas.
    for data in font[:96]:
        raster = bytearray(8 * 16)
        for dx, dy, ink in ((1, 1, 1), (0, 0, 2)):
            for col, row in data:
                if row + dy >= 0:
                    raster[(row + dy) * 8 + col + dx] = ink
        glyphs.append(pack_region(raster, 8, 0, 0, 8, 16))
    underline = bytes([2, 2, 2, 2, 1, 0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0])
    underline = gba_video.pack4(underline.ljust(64, b"\0"))
    text_palette = [0, 0x0C63, 0x7FFF] + [0] * 13
    return dict(
        underline=underline,
        backgrounds=backgrounds,
        bg_palettes=palettes,
        icons=icons,
        glyphs=glyphs,
        obj_palettes=[art["obj_palette"], text_palette],
    )


def air_row(raster, width):
    """The first empty row between a leaping figure and its shadow, or 0."""
    rows = [any(raster[at : at + width]) for at in range(0, len(raster), width)]
    return rows.index(False) if False in rows else 0


def redrawn_star():
    """The magic star of FF:8F50 on a square grid, with the font's drop shadow.

    The original's third colour, a soft edge for its own window tiles, reads as
    stray grey dots beside the star's points on this port's panels.
    """
    ink = {
        (x, y)
        for y, row in enumerate(extras_text.SYMBOL_ART[extras_text.MAGIC])
        for x, dot in enumerate(row)
        if dot == "#"
    }
    shadow = {(x + 1, y + 1) for x, y in ink}
    return [
        ICON_INK if (x, y) in ink else ICON_OUTLINE if (x, y) in shadow else 0
        for y in range(8)
        for x in range(8)
    ]


def menu_poses(rom):
    """Only source down-facing shop poses, in the LCD's native8bpp format.

    Extend the left crop by0..3 transparent pixels so a party anchor of
    x17+80*slot always writes aligned32bit words. This is padding, not
    shifting artwork; the signed feet-relative crop offset is retained.
    """
    frames, animations = [], []
    for character in range(7):
        dedup = {}
        anims = []
        for action in (0, 11):
            refs, delays = [], []
            for directions, delay in sprites.build_anim(rom, character, action):
                assembly = directions[1]
                if assembly not in dedup:
                    pixels, _, size, origin = sprite_priority_frame(rom, character, assembly)
                    opaque = [
                        (i % size - origin, i // size - origin) for i, v in enumerate(pixels) if v
                    ]
                    x0 = min(x for x, y in opaque)
                    x1 = max(x for x, y in opaque) + 1
                    y0 = min(y for x, y in opaque)
                    y1 = max(y for x, y in opaque) + 1
                    x0 -= (17 + x0) & 3
                    width = (x1 - x0 + 3) & ~3
                    height = y1 - y0
                    raster = bytearray(width * height)
                    for y in range(height):
                        sy = y0 + y + origin
                        for x in range(width):
                            sx = x0 + x + origin
                            if 0 <= sx < size and 0 <= sy < size:
                                raster[y * width + x] = pixels[sy * size + sx]
                    frame = dict(
                        character=character,
                        assembly=assembly,
                        x=x0,
                        y=y0,
                        width=width,
                        height=height,
                        air=air_row(raster, width),
                        pixels=bytes(raster),
                    )
                    assert (17 + x0) % 4 == 0 and width % 4 == 0 and max(raster) <= 15
                    dedup[assembly] = len(frames)
                    frames.append(frame)
                refs.append(dedup[assembly])
                delays.append(delay)
            assert refs and len(refs) == len(delays)
            anims.append(dict(frames=refs, durations=delays))
        animations.append(anims)
    return frames, animations


def decode(rom):
    dictionary = text.load_dict(rom)
    descriptions, names, types = [], [], []
    for item in range(242):
        ptr = int.from_bytes(rom[0x0C2EB1 + item * 2 : 0x0C2EB3 + item * 2], "little")
        description = ds_names.rename_text(text.decode_string(rom, 0x0C0000 + ptr, dictionary))
        description = restored_items.item_text(item, "description", description)
        descriptions.append(letter_case(full_words(description, DESCRIPTION_PIXELS)))
        raw = rom[0x0C0B5E + item * 11 : 0x0C0B69 + item * 11]
        types.append(raw[0] if 0x20 <= raw[0] <= 0x2F else 0xFF)
        # Byte0 is always the type tile (FF = its empty picture), followed
        # by exactly ten name tiles. The blank type is not a leading space.
        names.append(text.decode_mapped(raw[1:]))
    snes_names = [ds_names.grandleon(name) for name in names]
    names = ds_names.rename_table("item", names)
    details = [
        restored_items.item_text(item, "details", item_details(linear))
        for item, linear in enumerate(item_discovery_map(rom)[:242])
    ]
    lines = [item_line(*row) for row in zip(names, details, descriptions)]
    icons = []
    for code in range(0x20, 0x30):
        at = 0x3F8C60 + code * 16
        icons.append(
            [
                ((rom[at + y * 2] >> (7 - x)) & 1) | (((rom[at + y * 2 + 1] >> (7 - x)) & 1) << 1)
                for y in range(8)
                for x in range(8)
            ]
        )
    icons[MAGIC_STAR - 0x20] = redrawn_star()
    weapons = restored_items.rebalanced(rom[0x0C0000:0x0D0000])
    powers = list(weapons[0x0262 + 5 * i] for i in range(90))
    powers += list(rom[0x0C047E + 3 * i] for i in range(33))
    powers += list(rom[0x0C04E1 + 3 * i] for i in range(25))
    bases = [int.from_bytes(rom[0x3FCF0E + c * 2 : 0x3FCF10 + c * 2], "little") for c in range(4)]
    strides = rom[0x3FCF18:0x3FCF1C]
    starts, limits = (0, 0x5A, 0x7B, 0x94), (0x5A, 0x7B, 0x94)
    bonus = []
    for item in range(188):
        c = sum(item >= lim for lim in limits)
        at = 0x0C0000 + bases[c] + (item - starts[c]) * strides[c]
        bonus.append(rom[at + 4])
    # C2:9935 accessory setup reads the bonus only with CC:052D's bit6.
    for item in range(0x94, 0xBC):
        at = 0x0C052C + (item - 0x94) * 4
        record = (
            rom[at : at + 4]
            if item != 0xB8
            else bytes.fromhex(restored_items.restored()["relic_record"])
        )
        bonus[item] = record[2] if record[1] & 0x40 else 0
    ayla = [int.from_bytes(rom[0x0C2D69 + i * 2 : 0x0C2D6B + i * 2], "little") for i in range(100)]
    assert len(powers) == 148 and max(bonus) < 23
    frames, animations = menu_poses(rom)
    return dict(
        descriptions=descriptions,
        details=details,
        lines=lines,
        names=names,
        snes_names=snes_names,
        types=types,
        icons=icons,
        power=powers,
        bonus=bonus,
        stat_offsets=list(rom[0x3FCF2C:0x3FCF33]),
        stat_caps=list(rom[0x3FCF33:0x3FCF3A]),
        ayla_power=ayla,
        party_frames=frames,
        party_anims=animations,
        naming_tiles=naming_tiles(rom),
    )


def extract(rom, out):
    d = decode(rom)
    out.mkdir(parents=True, exist_ok=True)
    source = [
        '/* Generated from verified local USA ROM; local use only. */\n#include "shop_assets.h"\n'
    ]
    for name in ("lines", "names", "snes_names"):
        source.append(
            "const char *const ct_shop_%s[242] = {\n%s\n};\n"
            % (name, ",\n".join(cstring(s) for s in d[name]))
        )
    for name in ("types", "power", "bonus", "stat_offsets", "stat_caps", "ayla_power"):
        source.append(
            "const %s ct_shop_%s[%d] = {%s};\n"
            % (
                "uint16_t" if name == "ayla_power" else "uint8_t",
                name,
                len(d[name]),
                ",".join(map(str, d[name])),
            )
        )
    source.append(
        "const uint8_t ct_shop_icons[16][64] = {\n"
        + ",\n".join("{" + ",".join(map(str, row)) + "}" for row in d["icons"])
        + "\n};\n"
    )
    for i, f in enumerate(d["party_frames"]):
        words = [
            int.from_bytes(f["pixels"][at : at + 4], "little")
            for at in range(0, len(f["pixels"]), 4)
        ]
        source.append(
            "static const uint32_t shop_pose_pixels_%d[%d] = {%s};\n"
            % (i, len(words), ",".join(map(str, words)))
        )
        source.append(
            "static const CtShopSpriteFrame shop_pose_%d = {shop_pose_pixels_%d,%d,%d,%d,%d,%d};\n"
            % (i, i, f["x"], f["y"], f["width"], f["height"], f["air"])
        )
    for c, anims in enumerate(d["party_anims"]):
        for a, anim in enumerate(anims):
            source.append(
                "static const CtShopSpriteFrame *const shop_poses_%d_%d[%d] = {%s};\n"
                % (c, a, len(anim["frames"]), ",".join("&shop_pose_%d" % i for i in anim["frames"]))
            )
            source.append(
                "static const uint8_t shop_delays_%d_%d[%d] = {%s};\n"
                % (c, a, len(anim["durations"]), ",".join(map(str, anim["durations"])))
            )
    source.append(
        "const CtShopSpriteAnim ct_shop_party_anims[7][2] = {\n"
        + ",\n".join(
            "{"
            + ",".join(
                "{shop_poses_%d_%d,shop_delays_%d_%d,%d}" % (c, a, c, a, len(anim["frames"]))
                for a, anim in enumerate(anims)
            )
            + "}"
            for c, anims in enumerate(d["party_anims"])
        )
        + "\n};\n"
    )
    window_source, window_bytes = port_window_source(gba_video.menu_art(rom))
    source.append(window_source)
    badge_source, badge_bytes = element_badges.c_source(rom)
    source.append(badge_source)
    tab_source, tab_bytes = item_type_icons.c_source()
    source.append(tab_source)
    native = d["naming_tiles"]

    def words(raw):
        return ",".join(
            str(int.from_bytes(raw[p : p + 4], "little")) for p in range(0, len(raw), 4)
        )

    source.append("const uint32_t ct_naming_underline[8] = {" + words(native["underline"]) + "};\n")
    for i, background in enumerate(native["backgrounds"]):
        source.append(
            "static const uint32_t naming_tiles_%d[%d] = {%s};\n"
            % (i, len(background["tiles"]) // 4, words(background["tiles"]))
        )
        source.append(
            "static const uint16_t naming_maps_%d[2][1024] __attribute__((aligned(4))) = {%s};\n"
            % (i, ",".join("{" + ",".join(map(str, m)) + "}" for m in background["maps"]))
        )
    source.append(
        "const CtNamingBackground ct_naming_backgrounds[8] = {"
        + ",".join(
            "{naming_tiles_%d,naming_maps_%d,%d}" % (i, i, len(b["tiles"]) // 64)
            for i, b in enumerate(native["backgrounds"])
        )
        + "};\n"
    )
    for name, rows, ctype, count in (
        ("bg_palettes", native["bg_palettes"], "uint16_t", 256),
        ("obj_palettes", native["obj_palettes"], "uint16_t", 16),
    ):
        source.append(
            "const %s ct_naming_%s[%d][%d] __attribute__((aligned(4))) = {%s};\n"
            % (
                ctype,
                name,
                len(rows),
                count,
                ",".join("{" + ",".join(map(str, r)) + "}" for r in rows),
            )
        )
    for name, rows, count in (
        ("icons", native["icons"], 32),
        ("glyphs", native["glyphs"], 16),
    ):
        source.append(
            "const uint32_t ct_naming_%s[%d][%d] = {%s};\n"
            % (name, len(rows), count, ",".join("{" + words(r) + "}" for r in rows))
        )
    (out / "shop_assets.c").write_text("".join(source), encoding="ascii")
    manifest = dict(
        rom_sha256=hashlib.sha256(rom).hexdigest(),
        details_source="DS msg/big/item_mes2.msg, data/item-lines.json",
        description_table="CC:2EB1",
        description_stager="C2:F2F3",
        icon_source="FF:8C60 + item type code *16 (2bpp)",
        preview="C2:916E, FF:CF2C/CF33, CC:2D69",
        item_count=242,
        empty_descriptions=sum(not s for s in d["descriptions"]),
        menu_pose_count=len(d["party_frames"]),
        menu_pose_bytes=sum(len(f["pixels"]) for f in d["party_frames"]),
        port_window_bytes=window_bytes,
        element_badges="FF:CD64 Lightning palette, C2:A2C6 per character",
        element_badge_bytes=badge_bytes,
        item_tab_source="DS menu/obj/exicon, menu/obj/icon",
        item_tab_bytes=tab_bytes,
        naming_tile_counts=[len(b["tiles"]) // 64 for b in native["backgrounds"]],
        naming_backup_budget=NAMING_MAX_TILES * 64 + NAMING_OBJ_BYTES + 8192,
        naming_obj_bytes=2624,
    )
    (out / "shop-assets-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    return manifest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated")
    args = parser.parse_args()
    print(json.dumps(extract(read_rom(args.rom), args.out), indent=2))
