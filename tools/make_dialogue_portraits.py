"""Pack the dialogue window's portraits, their speakers and the wide window.

The portraits are 32x32 indexed pictures in portraits/. Palette entry 0 is their
backdrop and shows the window. A build without the folder has no portraits; the
window is the same.
"""

from __future__ import annotations

import argparse
from functools import cache
import itertools
import json
from pathlib import Path
import re

import numpy as np
from PIL import Image

import gba_video
from c_source import initializer
from extract_assets import ROOT, read_rom
from extract_opening_assets import sprite_data, sprites
import window_shades

SPEAKERS = ROOT / "data/dialogue-portraits.json"
PICTURES = ROOT / "portraits"
OUTPUT = "dialogue_portrait_assets.c"
SIZE, COLOURS = 32, 32
# The eyes in a battle line fill the twelve rows inside its box.
FACE_ROWS, FACE_COLOURS = 12, 15
# CT_PORTRAIT_FIRST_COLOUR in src/event/dialogue_portrait.h.
FIRST_COLOUR = 192
# DIALOGUE_NOBODY in the same file.
NOBODY = 255
ANY_BANK, ANY_ID = 0xFFFFFFFF, 0xFFFF
DS_BANK = 0x80000000
FIRST_PARTY_NAME = 0x13
# A window column is an OBJ of 64x64 pixels, two to a byte.
COLUMN_ROW_BYTES = 64 // 2
COLUMN_BYTES = COLUMN_ROW_BYTES * 64
EDGE_COLUMN = 3


@cache
def palette_overrides():
    """Native indexed-palette changes; picture indices and pupil glints stay intact."""
    return json.loads(SPEAKERS.read_text(encoding="utf-8")).get("palette_overrides", {})


def portrait_palette(image, name):
    levels = image.getpalette()
    for index, colour in palette_overrides().get(name, {}).items():
        at = int(index) * 3
        levels[at : at + 3] = bytes.fromhex(colour.removeprefix("#"))
    return levels


def picture(name):
    """One portrait's 32 colours and 16 tiles, or None without its file."""
    try:
        with (PICTURES / f"{name}.png").open("rb") as stream:
            image = Image.open(stream)
            image.load()
    except FileNotFoundError:
        return None
    if image.size != (SIZE, SIZE) or image.mode != "P":
        raise ValueError(f"{name}: a portrait is a {SIZE}x{SIZE} indexed picture")
    pixels = image.tobytes()
    if max(pixels) > COLOURS:
        raise ValueError(f"{name}: a portrait has at most {COLOURS} colours")
    pixels = bytes(index and index - 1 + FIRST_COLOUR for index in pixels)
    levels = [*portrait_palette(image, name)[3:], *[0] * COLOURS * 3]
    colours = [
        gba_video._rgb5(*(level >> 3 for level in levels[at : at + 3]))
        for at in range(0, COLOURS * 3, 3)
    ]
    tiles = b"".join(
        b"".join(pixels[(top + y) * SIZE + left :][:8] for y in range(8))
        for top in range(0, SIZE, 8)
        for left in range(0, SIZE, 8)
    )
    return colours, tiles


def sprite_picture(rom, sprite, frame):
    """The middle columns of a frame of an original sprite, from its first drawn row,
    and its colours.
    """
    data = sprite_data(rom, sprite)
    pixels = np.frombuffer(data["frames"][frame], np.uint8) & 15
    pixels = pixels.reshape(data["height"], data["width"])
    rows, columns = np.flatnonzero(pixels.any(1)), np.flatnonzero(pixels.any(0))
    left = (columns[0] + columns[-1] + 1) // 2 - SIZE // 2
    palette = sprites.read_sprite_palette(
        rom, sprites.parse_tables(rom)[2], sprites.read_header(rom, sprite)["palette"]
    )
    return pixels[rows[0] :, left : left + SIZE], np.array(palette)


def portrait_picture(name):
    """A portrait's pixels and colours."""
    with Image.open(PICTURES / f"{name}.png") as image:
        levels = portrait_palette(image, name)[: 3 * (COLOURS + 1)]
        return np.asarray(image), np.array(levels + [0] * 3 * COLOURS).reshape(-1, 3)


def battle_face(pixels, levels, top):
    """The colours, tiles and width of the eyes of a picture, for a line in battle.

    The columns beside the head that are mostly backdrop are left out, so the head
    starts at the edge of the box.
    """
    rows = pixels[top : top + FACE_ROWS]
    shown = np.flatnonzero((rows > 0).sum(0) * 2 >= FACE_ROWS)
    rows = rows[:, shown[0] : shown[-1] + 1]
    solid = rows > 0
    colours = (levels[rows[solid]] & 0xF8).astype(np.uint8)
    drawn = Image.fromarray(colours[None]).quantize(
        FACE_COLOURS, Image.Quantize.MEDIANCUT, kmeans=FACE_COLOURS, dither=Image.Dither.NONE
    )
    pixels = np.zeros((16, SIZE), np.uint8)
    pixels[:FACE_ROWS, : rows.shape[1]][solid] = np.asarray(drawn)[0] + 1
    palette = [*drawn.getpalette(), *[0] * 3 * FACE_COLOURS]
    words = [0] + [
        gba_video._rgb5(*(level >> 3 for level in palette[at : at + 3]))
        for at in range(0, FACE_COLOURS * 3, 3)
    ]
    tiles = b"".join(
        gba_video.pack4(pixels[y : y + 8, x : x + 8].tobytes())
        for y in range(0, 16, 8)
        for x in range(0, SIZE, 8)
    )
    return initializer(
        [
            initializer(map(str, words)),
            initializer(map(hex, little_words(tiles))),
            str(rows.shape[1]),
        ]
    )


def battle_faces(rows, rom):
    """The eyes of every speaker in battle, and which enemy sprites they belong to."""
    rows = [row for row in rows if "frame" in row or (PICTURES / f"{row['portrait']}.png").exists()]
    faces = [
        battle_face(
            *(
                sprite_picture(rom, *row["frame"])
                if "frame" in row
                else portrait_picture(row["portrait"])
            ),
            row["top"],
        )
        for row in rows
    ]
    sprites = sorted((sprite, at) for at, row in enumerate(rows) for sprite in row["sprites"])
    return faces, [initializer(map(str, pair)) for pair in sprites]


def little_words(data):
    return [int.from_bytes(data[at : at + 4], "little") for at in range(0, len(data), 4)]


def bank_number(name):
    """The value EventVm.text_table holds for a bank."""
    return DS_BANK | int(name[3:]) if name.startswith("DS ") else int(name, 16)


def name_codes(name):
    """A speaker's name as the message text spells it."""
    source = re.sub(
        r"<party (\d)>", lambda match: "\1" + chr(FIRST_PARTY_NAME + int(match[1])), name
    )
    return source.encode("latin-1")


def name_literal(name):
    """That name as a C string."""
    codes = name_codes(name)
    return '"' + "".join(chr(c) if 32 <= c < 127 else f"\\{c:03o}" for c in codes) + '"'


def message_numbers(speaker):
    """The messages a speaker is limited to, given as one or as a list."""
    messages = speaker.get("messages", [speaker["message"]] if "message" in speaker else [])
    return [int(message, 16) for message in messages] or [ANY_ID]


def speaker_rows(speakers, numbers):
    """One row for each bank, scene, sprite and message a speaker is limited to.

    A row without a name is for messages that name nobody.
    """
    rows = []
    for speaker in speakers:
        if speaker["portrait"] not in numbers:
            continue
        limits = itertools.product(
            speaker.get("banks", [None]),
            speaker.get("scenes", [ANY_ID]),
            speaker.get("sprites", [ANY_ID]),
            message_numbers(speaker),
        )
        for bank, scene, sprite, message in limits:
            rows.append(
                initializer(
                    [
                        name_literal(speaker["name"]) if "name" in speaker else "0",
                        f"{ANY_BANK if bank is None else bank_number(bank):#x}u",
                        str(scene),
                        str(sprite),
                        str(numbers[speaker["portrait"]]),
                        str(speaker.get("from_page", 1) - 1),
                        str(message),
                    ]
                )
            )
    return rows


def first_character(speaker):
    """What the speaker table is grouped by; 0 for a row without a name."""
    return name_codes(speaker["name"])[0] if "name" in speaker else 0


def group_starts(speakers, numbers):
    """The first row of each first character, and the end of the last."""
    counts = [0] * 256
    for speaker in speakers:
        counts[first_character(speaker)] += len(speaker_rows([speaker], numbers))
    return [sum(counts[:character]) for character in range(257)]


def sprite_portraits(sprites, numbers):
    """A portrait number for every sprite up to the last that has one."""
    found = {int(sprite): numbers.get(portrait, NOBODY) for sprite, portrait in sprites.items()}
    return [str(found.get(sprite, NOBODY)) for sprite in range(max(found) + 1)]


def table(kind, name, rows, empty):
    """A table and its length; C has no empty arrays, so an empty one has a blank row."""
    body = ",\n    ".join(rows or [empty])
    return (
        f"const {kind} {name}[] = {{\n    {body}\n}};\nconst unsigned {name}_count = {len(rows)};\n"
    )


def wide_edges(rom):
    """The last column of the 240-pixel window; the others are the narrow window's."""
    art = gba_video.menu_art(rom)
    edges = []
    for colour in range(gba_video.WINDOW_COLOURS):
        narrow, palette = window_shades.window_template(art, colour)
        wide, wide_palette = window_shades.window_template(art, colour, gba_video.WIDE_WINDOW_W)
        columns = [wide[at : at + COLUMN_BYTES] for at in range(0, len(wide), COLUMN_BYTES)]
        first, middle = narrow[:COLUMN_BYTES], narrow[COLUMN_BYTES : 2 * COLUMN_BYTES]
        if palette != wide_palette or columns[:EDGE_COLUMN] != [first, middle, middle]:
            raise ValueError(f"Window colour {colour} does not repeat its middle column")
        edge = little_words(columns[EDGE_COLUMN][: gba_video.WINDOW_H * COLUMN_ROW_BYTES])
        edges.append(initializer(map(hex, edge)))
    return edges


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated")
    out = parser.parse_args().out
    rom = read_rom()
    data = json.loads(SPEAKERS.read_text(encoding="utf-8"))
    speakers = sorted(data["speakers"], key=first_character)
    names = sorted(({row["portrait"] for row in speakers} | set(data["sprites"].values())) - {None})
    pictures = {name: picture(name) for name in names}
    missing = [name for name, found in pictures.items() if not found]
    if missing and len(missing) < len(names):
        raise SystemExit("Missing portraits: " + ", ".join(missing))
    numbers = {name: at for at, name in enumerate(name for name in names if pictures[name])}
    if len(numbers) >= NOBODY:
        raise SystemExit(f"More than {NOBODY} portraits")
    drawn = list(numbers)
    if numbers:
        numbers[None] = NOBODY
    portraits = [
        initializer([initializer(map(str, colours)), initializer(map(hex, little_words(tiles)))])
        for colours, tiles in (pictures[name] for name in drawn)
    ]
    faces, face_sprites = battle_faces(data["battle"], rom)
    out.mkdir(parents=True, exist_ok=True)
    (out / OUTPUT).write_text(
        "/* Generated by tools/make_dialogue_portraits.py. */\n"
        '#include "dialogue_portrait.h"\n\n'
        + table("CtDialoguePortrait", "ct_dialogue_portraits", portraits, "{{0}, {0}}")
        + table(
            "CtDialogueSpeaker",
            "ct_dialogue_speakers",
            speaker_rows(speakers, numbers),
            "{0, 0, 0, 0, 0, 0, 0}",
        )
        + "const uint16_t ct_dialogue_speaker_first[257] = "
        + initializer(map(str, group_starts(speakers, numbers)))
        + ";\n"
        + table(
            "uint8_t",
            "ct_dialogue_sprite_portraits",
            sprite_portraits(data["sprites"], numbers),
            str(NOBODY),
        )
        + table("CtBattleFace", "ct_battle_faces", faces, "{{0}, {0}, 0}")
        + table("CtBattleFaceSprite", "ct_battle_face_sprites", face_sprites, "{0, 0}")
        + "const uint32_t ct_wide_window_edge[8][CT_WIDE_WINDOW_EDGE_WORDS] = {\n    "
        + ",\n    ".join(wide_edges(rom))
        + "\n};\n",
        encoding="ascii",
        newline="\n",
    )
    print(f"Dialogue portraits: {len(drawn)}")


if __name__ == "__main__":
    main()
