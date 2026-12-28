"""Extract original FF01/61 staff-page text and letters as spaced native GBA pages.

The source's title/sequence overlay supplies the five text streams. The pinned
read-only SNES oracle executes the original loader once to resolve its static
2bpp/4bpp fonts, independently checks page1's VRAM/OAM, and records all105 source
brightness visits. Each page is then set in the port's own fonts with even gaps
between the letters' ink (DIV-009) and stored as one background. No video, emulator or SNES RAM image enters the
cartridge.
"""

from __future__ import annotations

import argparse
import ctypes as C
import hashlib
import json
from pathlib import Path
from string import ascii_uppercase

from extract_assets import ROOT, ROM_SHA256, c_array, read_rom
import port_font
from gba_video import pack4
from lz import lz_decompress
from make_small_font import glyphs
from snes_oracle import SnesOracle
from storage_codec import deflate_packet
from roms import snes_rom

OVERLAY_OFFSET = 0x31313
OVERLAY_BASE = 0x3000
BG_POINTERS = (0x6CC0, 0x6D1D, 0x6D72, 0x6DCE, 0x6DFD)
OBJ_POINTERS = (0x6D06, 0x6D51, 0x6DA4, 0x6DF2, 0x6E37)
PALETTE = (0, 0x77BD)  # backdrop and the source letters' face

# The native view is a 240x160 crop of the SNES picture at this position.
CROP_X = 8
CROP_Y = 32
SCREEN_WIDTH = 240
SCREEN_HEIGHT = 160
MAP_COLUMNS = 32
MAP_ROWS = SCREEN_HEIGHT // 8

# Blank columns between two letters' ink, and between two words' ink.
NAME_LETTER_GAP = 1
NAME_WORD_GAP = 5
ROLE_LETTER_GAP = 1
ROLE_WORD_GAP = 4
# Names on consecutive source rows are 8 lines apart for 7 lines of ink.
NAME_LINE_PITCH = 10

MENU_FONT_FIRST = 32

# Source spellings and the text the native pages show (DIV-009).
SPELLING = {"DIRECTER": "DIRECTOR", "GRAPHIC": "GRAPHICS"}


def text_stream(overlay, address, kind):
    start = address
    records = []
    while True:
        at = address - OVERLAY_BASE
        if not 0 <= at < len(overlay):
            raise ValueError("Staff stream left source overlay")
        if overlay[at] == 255:
            return records, address + 1
        if at + 2 >= len(overlay):
            raise ValueError("Truncated staff position")
        a, b = overlay[at : at + 2]
        end = overlay.find(b"\0", at + 2)
        if end < 0:
            raise ValueError("Unterminated staff text")
        text = overlay[at + 2 : end]
        if not text or any(c != 32 and not 65 <= c <= 90 for c in text):
            raise ValueError("Unexpected staff font character")
        if kind == "bg":
            word = a | b << 8
            if not 0x400 <= word < 0x800 or (word - 0x400) % 32 + len(text) > 32:
                raise ValueError("Staff BG text leaves source32x32map")
            record = dict(source=address, word=word, text=text.decode("ascii"))
        else:
            record = dict(source=address, x=a, y=b, text=text.decode("ascii"))
        records.append(record)
        address = OVERLAY_BASE + end + 1
        if address - start > 512:
            raise ValueError("Staff stream did not terminate")


def pages(overlay):
    result = []
    for bg, obj in zip(BG_POINTERS, OBJ_POINTERS):
        names, bg_end = text_stream(overlay, bg, "bg")
        roles, obj_end = text_stream(overlay, obj, "obj")
        tilemap = [0] * 1024
        snes_oam = bytearray(b"\xe0" * 512 + b"\0" * 32)
        slot = 0
        for record in names:
            at = record["word"] - 0x400
            for c in record["text"]:
                tilemap[at] = 0 if c == " " else ord(c) - 64
                at += 1
        for record in roles:
            x, y = record["x"], record["y"]
            for c in record["text"]:
                if c != " ":
                    if slot >= 128:
                        raise ValueError("Staff page exhausts source OAM")
                    tile = ord(c) - 0x21
                    snes_oam[slot * 4 : slot * 4 + 4] = bytes((x, y, tile, 0))
                    slot += 1
                x = (x + 5) & 255
        result.append(
            dict(
                names=names,
                roles=roles,
                bg_range=[bg, bg_end],
                obj_range=[obj, obj_end],
                map=tilemap,
                snes_oam=bytes(snes_oam),
                sprites=slot,
            )
        )
    return result


def letter_ink(rows):
    """A letter's rows of 0/1 pixels cut to its inked columns."""
    inked = [x for x in range(len(rows[0])) if any(row[x] for row in rows)]
    if not inked:
        raise ValueError("Staff letter has no ink")
    return [row[inked[0] : inked[-1] + 1] for row in rows]


def place_letters(text, x, letters, letter_gap, word_gap):
    """Yield (x, ink) for each letter, a constant gap after the previous ink."""
    for word in text.split():
        for character in word:
            ink = letters[character]
            yield x, ink
            x += len(ink[0]) + letter_gap
        x += word_gap - letter_gap


def native_text(record):
    """The line as the native page spells it."""
    return SPELLING.get(record["text"], record["text"])


def page_lines(page, name_letters, role_letters):
    """Yield (y, placed letters) for every line of a page in native coordinates."""
    previous_word = None
    drop = 0
    for record in page["names"]:
        row, column = divmod(record["word"] - 0x400, MAP_COLUMNS)
        follows = previous_word is not None and record["word"] == previous_word + MAP_COLUMNS
        drop = drop + NAME_LINE_PITCH - 8 if follows else 0
        previous_word = record["word"]
        yield (
            row * 8 - CROP_Y + drop,
            list(
                place_letters(
                    native_text(record),
                    column * 8 - CROP_X,
                    name_letters,
                    NAME_LETTER_GAP,
                    NAME_WORD_GAP,
                )
            ),
        )
    for record in page["roles"]:
        yield (
            record["y"] - CROP_Y,
            list(
                place_letters(
                    native_text(record),
                    record["x"] - CROP_X,
                    role_letters,
                    ROLE_LETTER_GAP,
                    ROLE_WORD_GAP,
                )
            ),
        )


def compose_page(page, name_letters, role_letters):
    """Draw a page and return its unique packed tiles and its visible tile map."""
    canvas = [[0] * SCREEN_WIDTH for _ in range(SCREEN_HEIGHT)]
    for y, placed in page_lines(page, name_letters, role_letters):
        for x, ink in placed:
            if x < 0 or x + len(ink[0]) > SCREEN_WIDTH or y < 0 or y + 8 > SCREEN_HEIGHT:
                raise ValueError("Staff letter leaves the native screen")
            for dy, row in enumerate(ink):
                for dx, colour in enumerate(row):
                    if colour and canvas[y + dy][x + dx]:
                        raise ValueError("Staff letters overlap")
                    if colour:
                        canvas[y + dy][x + dx] = colour
    tiles = {bytes(32): 0}
    tilemap = [0] * (MAP_COLUMNS * MAP_ROWS)
    for row in range(MAP_ROWS):
        for column in range(SCREEN_WIDTH // 8):
            pixels = [
                value
                for line in canvas[row * 8 : row * 8 + 8]
                for value in line[column * 8 : column * 8 + 8]
            ]
            tilemap[row * MAP_COLUMNS + column] = tiles.setdefault(pack4(pixels), len(tiles))
    return list(tiles), tilemap


def staff_letters():
    """Capitals and period of the port's caption letters, for names, and window font, for roles."""
    menu = port_font.glyphs()
    window = glyphs()
    names = {}
    roles = {}
    for letter in ascii_uppercase + ".":
        columns = menu[ord(letter) - MENU_FONT_FIRST]
        names[letter] = letter_ink([[column >> y & 1 for column in columns] for y in range(8)])
        glyph = window[letter]
        roles[letter] = letter_ink(
            [[row >> x & 1 for x in range(glyph.width)] for row in glyph.rows]
        )
    return names, roles


def source_capture(path, expected):
    oracle = SnesOracle(path)
    first = None
    trace = []
    try:
        oracle.run(2700)
        for _ in range(800):
            oracle.run(1)
            ram = oracle.wram()
            count = int.from_bytes(ram[8:10], "little")
            if ram[0x384] == 0x61 and ram[0x382] == 1 and count == 1:
                first = oracle.frame
                break
        if first is None:
            raise ValueError("Original attract did not reach staff page1")
        raw = C.string_at(oracle.lib.retro_get_memory_data(3), 65536)
        font = raw[:2048]
        original_map = bytes(v for w in expected["map"] for v in (w & 255, w >> 8))
        if raw[0x800:0x1000] != original_map:
            raise ValueError("Decoded staff page1 differs from original VRAM")
        # OAM is internal to the PPU, obtained from a read-only serialization.
        from snes_state import SnesState

        snapshot = C.create_string_buffer(oracle.lib.retro_serialize_size())
        if not oracle.lib.retro_serialize(snapshot, len(snapshot)):
            raise ValueError("Original staff snapshot failed")
        state = SnesState(snapshot.raw)
        if state.oam != expected["snes_oam"]:
            raise ValueError("Decoded staff roles differ from original PPU OAM")
        for counter in range(1, 106):
            if counter > 1:
                oracle.run(1)
            ram = oracle.wram()
            if int.from_bytes(ram[8:10], "little") != counter:
                raise ValueError("Original staff counter failed to advance")
            if ram[0x384] != 0x61 or ram[0x382] != 1:
                raise ValueError("Original staff page changed before completion")
            trace.append(ram[0x38D])
            if bool(ram[0]) != (counter == 105):
                raise ValueError("Original staff completion deadline changed")
        other = C.string_at(oracle.lib.retro_get_memory_data(3), 65536)
        if other[:2048] != font:
            raise ValueError("Staff font was not static")
        return font, trace, first, oracle.system["core_sha256"]
    finally:
        oracle.lib.retro_unload_game()
        oracle.lib.retro_deinit()


def palette_level(level):
    return [
        sum(((c >> shift & 31) * level + 7) // 15 << shift for shift in (0, 5, 10)) for c in PALETTE
    ]


def extract(path, out):
    rom = read_rom(path)
    overlay = lz_decompress(rom, OVERLAY_OFFSET)
    if len(overlay) != 34175:
        raise ValueError("Unexpected title/sequence overlay size")
    decoded = pages(overlay)
    font, brightness, first, core = source_capture(path, decoded[0])
    name_letters, role_letters = staff_letters()
    source = [
        '/* Generated from verified local USA ROM; local use only. */\n#include "credits_assets.h"\n'
    ]
    source.append(
        "const uint16_t ct_credits_palette[16][2] __attribute__((aligned(4)))={\n"
        + ",\n".join(
            "    {" + ",".join(map(str, palette_level(level))) + "}" for level in range(16)
        )
        + "\n};\n"
    )
    source.append(c_array("ct_credits_source_brightness", "uint8_t", "[105]", brightness))
    tile_counts = []
    packet_bytes = 0
    for number, page in enumerate(decoded, 1):
        tiles, tilemap = compose_page(page, name_letters, role_letters)
        tile_counts.append(len(tiles))
        packet = deflate_packet(
            b"".join(entry.to_bytes(2, "little") for entry in tilemap) + b"".join(tiles)
        )
        packet_bytes += len(packet)
        source.append(c_array(f"ct_credits_page{number}", "uint8_t", "[]", packet))
    source.append(
        "const CtCreditsPageAssets ct_credits_pages[CT_CREDITS_PAGES]={\n"
        + ",\n".join(
            f"    {{ct_credits_page{number}, {count}}}"
            for number, count in enumerate(tile_counts, 1)
        )
        + "\n};\n"
    )
    out.mkdir(parents=True, exist_ok=True)
    output = out / "credits_assets.c"
    output.write_text("".join(source), encoding="ascii")
    records = []
    for page in decoded:
        records.append({k: v for k, v in page.items() if k not in ("map", "snes_oam")})
    manifest = dict(
        rom_sha256=ROM_SHA256,
        source_overlay_offset=OVERLAY_OFFSET,
        source_overlay_sha256=hashlib.sha256(overlay).hexdigest(),
        reference_commit="9dcdf6261fa1b85ad282bfa82222350008633032",
        core_sha256=core,
        original_page1_first_frame=first,
        source_font_sha256=hashlib.sha256(font).hexdigest(),
        generated_bytes=64 + 105 + packet_bytes + len(tile_counts) * 8,
        page_tiles=tile_counts,
        source_brightness=brightness,
        crop=[CROP_X, CROP_Y, SCREEN_WIDTH, SCREEN_HEIGHT],
        pages=records,
        files={"credits_assets.c": hashlib.sha256(output.read_bytes()).hexdigest()},
        limitations=[
            "Original five interstitial staff pages; not complete ending/credits overlays",
            "Port menu and window fonts; even letter, word and name-line spacing, DIRECTOR for the source DIRECTER and GRAPHICS for GRAPHIC (DIV-009)",
            "Palette brightness uses existing port RGB555 rounding",
        ],
    )
    (out / "credits-assets-manifest.json").write_text(
        json.dumps(manifest, indent=2) + "\n", encoding="ascii"
    )
    return manifest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated")
    args = parser.parse_args()
    result = extract(args.rom, args.out)
    print(
        json.dumps(
            dict(
                passed=True,
                pages=len(result["pages"]),
                generated_bytes=result["generated_bytes"],
                source_ticks=len(result["source_brightness"]),
            )
        )
    )
