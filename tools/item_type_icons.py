"""Buttons and equipment pictures of Chrono Trigger DS's menus.

menu/obj/exicon and menu/obj/icon share one palette row. Each button has two
cells, lit while up and dark while pressed. The type pictures come in pairs,
lit then dimmed; the weapon pictures are the seven characters' weapon types.
Start and Select are 32x8 objects, the others 16x16.
"""

from __future__ import annotations

import functools
import struct

from extract_nds_assets import ROOT
from nds_runtime_assets import sprite_preview, unpack_lz10

SHEETS = {
    name: f"build/generated/nds/nitrofs/menu/obj/{name}" for name in ("exicon", "icon", "atricon")
}
ICON_SIZE = (16, 16)
WIDE_SIZE = (32, 8)
# (sheet, lit cell); the pressed cell follows each lit one.
BUTTON_CELLS = (("exicon", 54), ("exicon", 56), ("exicon", 0), ("exicon", 2))  # A, B, L, R
WIDE_BUTTON_CELLS = (("icon", 12), ("icon", 14))  # Start, Select
# The lit cell of each type, in the encyclopedia's order: consumables,
# weapons, helms, armor, accessories, key items.
TYPE_CELLS = (12, 6, 8, 10, 14, 16)
# Katana, bow, gun, arm, broadsword, fist and scythe: Crono .. Magus.
WEAPON_CELLS = (6, 62, 65, 68, 71, 74, 77)
# The elements, each with colours of its own, in the badges' order: Light,
# Shadow, Water and Fire.
ELEMENT_CELLS = (7, 6, 5, 4)
# The DS draws each element on a cream tile of this palette index. The menus here
# show the shapes directly on the window.
ELEMENT_TILE = 1
CLEAR = 0
# The DS has no element picture for Ayla or Robo. These follow its style: no
# black outline, and shades of one hue lit from the upper left.
UNKNOWN_ICON = """
................
.....llllm......
....llmmmmmd....
...llmmddmmmd...
...lmmd..dmmd...
...dmd...lmmd...
.........lmmd...
........lmmd....
.......lmmd.....
......lmmd......
......lmd.......
......dmd.......
................
......lmd.......
......mdd.......
................
"""
GEAR_ICON = """
................
......llmm......
..ll..lmmd..mm..
.llmlllmmmmmmdd.
..lmmmmmmmmmmd..
...lmmddddmmd...
.lllmd....lmddd.
.lmmmd....lmmdd.
.lmmmd....lmmdd.
.mmmmd....lmddd.
...lmmllllmmd...
..lmmmmmmmmmdd..
.mmmdmmmmmmddmd.
..dd..mmdd..dd..
......mddd......
................
"""
# Each picture with its light, middle and dark colours: Robo's, then Ayla's.
OWN_ICONS = ((GEAR_ICON, (0x62F2, 0x49CB, 0x30E5)), (UNKNOWN_ICON, (0x3F33, 0x1E47, 0x0D42)))


@functools.lru_cache(maxsize=None)
def sheet(name):
    """A sheet's graphics, cells and colours."""
    return tuple(
        unpack_lz10((ROOT / f"{SHEETS[name]}.{kind}").read_bytes())
        for kind in ("NCGR", "NCER", "NCLR")
    )


def picture(name, cell, size):
    """One cell as palette indices, checked against its expected size."""
    preview = sprite_preview(*sheet(name), cell)
    if (preview["width"], preview["height"]) != size:
        raise ValueError(f"Unexpected size of {name} cell {cell}")
    return preview["pixels"]


def pressed_pairs(cells, size):
    """Each button's lit and pressed pictures."""
    return [picture(name, cell + pressed, size) for name, cell in cells for pressed in (0, 1)]


def without_tile(pixels):
    """An element picture with the tile around its shape cleared.

    Cream reached from the edge, diagonally included, is tile; cream enclosed by
    the shape is a highlight, such as the star's core, and stays."""
    width, height = ICON_SIZE
    pixels = list(pixels)
    reached = [
        (x, y)
        for y in range(height)
        for x in range(width)
        if x in (0, width - 1) or y in (0, height - 1)
    ]
    while reached:
        x, y = reached.pop()
        if not (0 <= x < width and 0 <= y < height) or pixels[y * width + x] != ELEMENT_TILE:
            continue
        pixels[y * width + x] = CLEAR
        reached += [(x + dx, y + dy) for dx in (-1, 0, 1) for dy in (-1, 0, 1)]
    return pixels


def own_icon(art):
    """A picture drawn above as palette indices: clear, then light to dark."""
    rows = art.split()
    if len(rows) != ICON_SIZE[1] or any(len(row) != ICON_SIZE[0] for row in rows):
        raise ValueError("A drawn icon is not 16x16")
    return [".lmd".index(shade) for row in rows for shade in row]


@functools.lru_cache(maxsize=1)
def icons():
    """The palette, then the pictures of each C array, one palette index a byte."""
    palettes = {sprite_preview(*sheet(name), 0)["palette"] for name in ("exicon", "icon")}
    if len(palettes) != 1:
        raise ValueError("The DS menu sheets no longer share a palette")
    types = [picture("exicon", cell + dim, ICON_SIZE) for cell in TYPE_CELLS for dim in (0, 1)]
    weapons = [picture("exicon", cell, ICON_SIZE) for cell in WEAPON_CELLS]
    return struct.unpack("<16H", palettes.pop()), {
        "ct_button_icons": pressed_pairs(BUTTON_CELLS, ICON_SIZE),
        "ct_wide_buttons": pressed_pairs(WIDE_BUTTON_CELLS, WIDE_SIZE),
        "ct_item_tab_icons": types,
        "ct_weapon_icons": weapons,
        "ct_element_icons": [
            without_tile(picture("atricon", cell, ICON_SIZE)) for cell in ELEMENT_CELLS
        ]
        + [own_icon(art) for art, _ in OWN_ICONS],
    }


def c_source():
    """The C arrays for the menus, and their size in bytes."""
    palette, arrays = icons()
    source = ["const uint16_t ct_menu_icon_palette[16] = {" + ",".join(map(str, palette)) + "};\n"]
    size = 2 * len(palette)
    colours = [
        struct.unpack("<16H", sprite_preview(*sheet("atricon"), cell)["palette"])
        for cell in ELEMENT_CELLS
    ]
    colours += [(0, *shades) + (0,) * 12 for _, shades in OWN_ICONS]
    source.append(
        "const uint16_t ct_element_icon_palettes[6][16] = {"
        + ",".join("{" + ",".join(map(str, row)) + "}" for row in colours)
        + "};\n"
    )
    size += 2 * 16 * len(colours)
    for name, pictures in arrays.items():
        rows = ",\n".join("{" + ",".join(map(str, pixels)) + "}" for pixels in pictures)
        source.append(
            f"const uint8_t {name}[{len(pictures)}][{len(pictures[0])}] "
            "__attribute__((aligned(4))) = {\n" + rows + "\n};\n"
        )
        size += sum(map(len, pictures))
    return "".join(source), size
