"""Decode original world labels and the idle-year placard frame.

No screenshots or running SNES core are used. Entrance record byte2 selects
the location string, independently of its destination scene ID.
"""

from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import extract_opening_assets as opening
import ds_names
from dialogue_restoration import name_letters
import world_1999
from extract_events import cstring
from extract_assets import ROOT, read_rom, c_array
from opening_content import WORLD_ERAS
from roms import snes_rom

# Year placard bolts: rows holding the top/bottom bolt and its rust pixel, and
# the frame columns each side's bolt is moved to (source columns 3 and 18).
BOLT_ROWS = (3, 4, 12, 13)
BOLT_X = (1, 17)


def decode_year_frame(rom):
    """Read the idle-year placard from original OBJ graphics, without a font.

    C3:E000[0x7B] selects C3:F84E, whose one-op animation points to the
    two-piece '?' descriptor at C3:F875. C2:2768 loads the world's four
    C6:FDF0 packets into OBJ VRAM. The visible plate occupies the last20
    columns of its32x16 assembly; its first12 columns are transparent padding
    apart from a stray source pixel. Keep the complete assembly for auditing,
    plus a clean plate with only the question mark removed for GBA reflow.
    """
    header = 0x60000 + int.from_bytes(rom[0x6FD00:0x6FD02], "little")
    vram = bytearray(0x8000)
    packet_ids = list(rom[header + 12 : header + 16])
    for k, index in enumerate(packet_ids):
        if index & 0x80:
            continue
        data = opening.packet(rom, 0x6FDF0, index)
        start = k * 0x1000
        if start + len(data) > len(vram):
            raise ValueError("Original world OBJ packet overruns research buffer")
        vram[start : start + len(data)] = data
    chips = list(opening.maps.decode_tiles(vram, 4))
    animation = 0x30000 + int.from_bytes(rom[0x3E0F6:0x3E0F8], "little")
    if rom[animation] != 4:
        raise ValueError("Unexpected original question-mark placard animation")
    descriptor = 0x30000 + int.from_bytes(rom[animation + 1 : animation + 3], "little")
    if rom[descriptor] != 2:
        raise ValueError("Unexpected original question-mark placard piece count")
    pixels = bytearray(32 * 16)
    for i in range(2):
        q = rom[descriptor + 1 + i * 4 : descriptor + 5 + i * 4]
        dx = int.from_bytes(q[:1], "little", signed=True) + 12
        dy = int.from_bytes(q[1:2], "little", signed=True)
        word = int.from_bytes(q[2:], "little")
        if word & ~0x1FF or not 0 <= dx <= 16 or dy != 0:
            raise ValueError("Unexpected original question-mark placard geometry")
        for y in range(16):
            for x in range(16):
                pixels[y * 32 + dx + x] = chips[word + (y // 8) * 16 + x // 8][
                    (y & 7) * 8 + (x & 7)
                ]
    raw_palette = opening.packet(rom, 0x6FEA0, rom[header + 10])
    palette = [
        int.from_bytes(raw_palette[i : i + 2], "little") & 0x7FFF for i in range(256, 288, 2)
    ]
    # C2:2D13 writes these four colors after loading the environmental palette.
    palette[:4] = [0, 0x14A5, 0x294A, 0x6B5A]
    frame = bytearray(c for y in range(16) for c in pixels[y * 32 + 12 : y * 32 + 32])
    for y in range(5, 12):
        for x in range(7, 17):
            frame[y * 20 + x] = 5
    # The source bolts (with their rust pixel below) sit three pixels inside
    # the left edge but on the right edge's shade column. Seat each one on the
    # first column inside its edge, as they already are at the top and bottom,
    # and give the vacated pixels the plain plate and the right-hand shade.
    plain, shade = frame[6 * 20 + 3], frame[6 * 20 + 18]
    for y in BOLT_ROWS:
        frame[y * 20 + BOLT_X[0]], frame[y * 20 + 3] = frame[y * 20 + 3], plain
        frame[y * 20 + BOLT_X[1]], frame[y * 20 + 18] = frame[y * 20 + 18], shade
    # The regular GBA text primitive uses indices1/2. Permute the whole
    # palette and plate together so every original border color stays exact.
    remap = list(range(16))
    remap[1], remap[12] = 12, 1
    remap[2], remap[6] = 6, 2
    palette = [palette[remap[i]] for i in range(16)]
    pixels = bytes(remap[c] for c in pixels)
    frame = bytes(remap[c] for c in frame)
    return dict(
        width=32,
        height=16,
        pixels=pixels,
        palette=palette,
        background=5,
        ink=1,
        shadow=2,
        frame_width=20,
        frame_height=16,
        frame_pixels=frame,
        slice_x=(6, 8, 6),
        slice_y=(3, 10, 3),
        source_crop_x=12,
        source_animation=animation,
        source_descriptor=descriptor,
        source_packets=packet_ids,
        source_palette_permutation=remap,
    )


# C2:5DC4 draws a location name in the FF bank's 8x12 font: two bitplanes per
# row, the left eight columns at FF:2060 + code*24 and columns 8..11 in a
# nibble of FF:3860 + (code/2)*24 (even codes the left nibble, odd the right).
# Colors 1/2/3 are shadow, antialias and body. C2:5E28 advances by C2:60E6.
FONT_BANK = 0x3F0000
FONT_LEFT = 0x2060
FONT_RIGHT = 0x3860
FONT_ADVANCE = 0x260E6
FONT_FIRST = 0xA0
FONT_ROWS = 12
FONT_COLUMNS = 12


def font_pixel(rom, code, x, y):
    if x < 8:
        at, bit = FONT_BANK + FONT_LEFT + code * 24 + y * 2, 7 - x
    else:
        at, bit = FONT_BANK + FONT_RIGHT + (code >> 1) * 24 + y * 2, 7 - (code & 1) * 4 - (x - 8)
    return (rom[at] >> bit & 1) | (rom[at + 1] >> bit & 1) << 1


def decode_label_font(rom):
    """ASCII 32..127 in the original label font: 2bpp rows, x0 in bits 0..1."""
    codes = {}
    for code in range(FONT_FIRST, 0x100):
        char = opening.text.parse_character(code)
        char = {"\u2019": "'", "\u2018": "'"}.get(char, char)
        if len(char) == 1 and 32 <= ord(char) < 128 and char not in codes:
            codes[char] = code
    codes[" "] = 0xEF  # the typeable space; C2:60E6 gives it four pixels
    rows, advances = [], []
    for ascii_code in range(32, 128):
        code = codes.get(chr(ascii_code), codes["?"])
        glyph = [
            sum(font_pixel(rom, code, x, y) << (x * 2) for x in range(FONT_COLUMNS))
            for y in range(FONT_ROWS)
        ]
        rows.append(glyph)
        advances.append(rom[FONT_ADVANCE + code - FONT_FIRST])
    return dict(rows=rows, advances=advances, codes=codes)


def decode(rom):
    dictionary = opening.text.load_dict(rom)
    names = [ds_names.rename_place(name) for name in opening.text.location_names(rom, dictionary)]
    eras = opening.text.world_names(rom, dictionary)
    save_eras = []
    for i in range(8):
        at = 0x3F0000 + int.from_bytes(rom[0x3FD396 + i * 2 : 0x3FD398 + i * 2], "little")
        end = rom.index(0, at, at + 64)
        save_eras.append("".join(opening.text.parse_character(c) for c in rom[at:end]).strip())
    scene_eras = [(rom[0x3FD296 + (scene >> 1)] >> ((scene & 1) * 4)) & 15 for scene in range(512)]
    thresholds = list(rom[0x3FD024:0x3FD03E])
    chapters = []
    for i in range(27):
        at = 0x3F0000 + int.from_bytes(rom[0x3FD03E + i * 2 : 0x3FD040 + i * 2], "little")
        chapters.append(
            ds_names.rename_text(opening.text.decode_string(rom, at, dictionary).strip())
        )
    labels = []
    for era in WORLD_ERAS:
        h = 0x60000 + int.from_bytes(rom[0x6FD00 + era * 2 : 0x6FD02 + era * 2], "little")
        records = opening.packet(rom, 0x6FFC0, rom[h + 21])
        for i in range(records[0]):
            q = records[1 + i * 7 : 8 + i * 7]
            if len(q) != 7:
                raise ValueError("Truncated original entrance")
            cell = int.from_bytes(q[:2], "little")
            if not cell & 128:
                continue
            if q[2] >= len(names):
                raise ValueError("Original location name index out of bounds")
            labels.append((496 + era, (cell & 127) * 16, ((cell >> 8) & 63) * 16, q[2]))
    if len(names) != world_1999.FIRST_NAME:
        raise ValueError("Original location name count changed")
    names += world_1999.place_names()
    completed = world_1999.entrance_records()
    for at in range(0, len(completed), 7):
        x, y, name = completed[at] & 127, completed[at + 1] & 63, completed[at + 2]
        labels.append((496 + world_1999.ERA, x * 16, y * 16, name))
    # C2:2D18/1F/26's immediate colors for font colors 1..3: shadow,
    # antialias and body, on a transparent canvas.
    palette = [0] * 16
    palette[1] = int.from_bytes(rom[0x22D19:0x22D1B], "little")
    palette[2] = int.from_bytes(rom[0x22D20:0x22D22], "little")
    palette[3] = int.from_bytes(rom[0x22D27:0x22D29], "little")
    if palette[1:4] != [0x14A5, 0x294A, 0x6B5A]:
        raise ValueError("Original world label colors moved")
    missing = sorted(set("".join(names)) - set(decode_label_font(rom)["codes"]))
    if missing:
        raise ValueError(f"Location names use characters outside the label font: {missing}")
    return dict(
        names=names,
        eras=eras,
        save_eras=save_eras,
        scene_eras=scene_eras,
        thresholds=thresholds,
        chapters=chapters,
        labels=labels,
        palette=palette,
    )


def string_array(name, rows):
    return "const char *const %s[%d]={\n%s\n};\n" % (name, len(rows), ",\n".join(rows))


def extract(rom, out):
    data = decode(rom)
    year = decode_year_frame(rom)
    out.mkdir(parents=True, exist_ok=True)
    source = [
        '/* Generated directly from verified local USA ROM. Local use only. */\n#include "world_labels.h"\n'
    ]
    source.append(c_array("ct_world_year_frame", "uint8_t", "[320]", year["frame_pixels"]))
    source.append(c_array("ct_world_year_palette", "uint16_t", "[16]", year["palette"]))
    for name, values in (
        ("ct_location_names", map(name_letters, data["names"])),
        ("ct_era_names", data["eras"]),
        ("ct_save_era_names", data["save_eras"]),
        ("ct_chapter_names", data["chapters"]),
    ):
        source.append(string_array(name, [cstring(v) for v in values]))
    source.append(c_array("ct_scene_era_indices", "uint8_t", "[512]", data["scene_eras"]))
    source.append(c_array("ct_chapter_thresholds", "uint8_t", "[26]", data["thresholds"]))
    source.append(
        "const CtWorldEntranceLabel ct_world_entrance_labels[]={\n"
        + ",\n".join("{%d,%d,%d,%d}" % v for v in data["labels"])
        + "\n};\n"
    )
    source.append(
        "const unsigned ct_world_entrance_label_count=sizeof(ct_world_entrance_labels)/sizeof(ct_world_entrance_labels[0]);\n"
    )
    source.append(c_array("ct_world_text_palette", "uint16_t", "[16]", data["palette"]))
    font = decode_label_font(rom)
    source.append(
        "const uint32_t ct_world_label_font[96][%d]={\n%s\n};\n"
        % (FONT_ROWS, ",\n".join("{" + ",".join(map(str, g)) + "}" for g in font["rows"]))
    )
    source.append(c_array("ct_world_label_advance", "uint8_t", "[96]", font["advances"]))
    (out / "world_label_assets.c").write_text("".join(source), encoding="ascii")
    manifest = dict(
        rom_sha256=hashlib.sha256(rom).hexdigest(),
        location_pointer_offset=0x6F400,
        era_pointer_offset=0x6F4D4,
        names=data["names"],
        eras=data["eras"],
        save_eras=data["save_eras"],
        scene_eras=data["scene_eras"],
        chapters=data["chapters"],
        thresholds=data["thresholds"],
        entrances=data["labels"],
        name_offset_y=-48,
        date_idle_threshold=120,
        date_anchor=[8, 192],
        date_frame=dict(
            width=20,
            height=16,
            slice_x=year["slice_x"],
            source_descriptor=year["source_descriptor"],
            sha256=hashlib.sha256(year["frame_pixels"]).hexdigest(),
        ),
        font=dict(
            left=FONT_BANK + FONT_LEFT,
            right=FONT_BANK + FONT_RIGHT,
            advance=FONT_ADVANCE,
            rows=FONT_ROWS,
            columns=FONT_COLUMNS,
        ),
        source="original entrance byte2; C2:5628 banner anchor/palette/font; original C3 idle-year frame, reflowed for the normal GBA font",
    )
    (out / "world-label-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    return manifest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated")
    args = parser.parse_args()
    m = extract(read_rom(args.rom), args.out)
    print(
        "Extracted %d original entrance labels and %d era names"
        % (len(m["entrances"]), len(m["eras"]))
    )
