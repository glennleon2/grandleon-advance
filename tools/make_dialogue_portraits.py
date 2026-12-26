"""Pack the dialogue window's portraits, their speakers and the wide window.

The portraits are 32x32 indexed pictures in portraits/, a folder that is not
part of the repository. Palette entry 1 is their backdrop and shows the window.
A build without the folder has no portraits; the window is the same.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import re

from PIL import Image

import gba_video
from c_source import initializer
from extract_assets import ROOT, read_rom

SPEAKERS = ROOT / "data/dialogue-portraits.json"
PICTURES = ROOT / "portraits"
OUTPUT = "dialogue_portrait_assets.c"
SIZE, BACKDROP = 32, 1
ANY_BANK, ANY_ID = 0xFFFFFFFF, 0xFFFF
DS_BANK = 0x80000000
FIRST_PARTY_NAME = 0x13
# A window column is an OBJ of 64x64 pixels, two to a byte.
COLUMN_ROW_BYTES = 64 // 2
COLUMN_BYTES = COLUMN_ROW_BYTES * 64
EDGE_COLUMN = 3


def picture(name):
    """One portrait's 16 colours and 16 tiles, or None without its file."""
    try:
        with (PICTURES / f"{name}.png").open("rb") as stream:
            image = Image.open(stream)
            image.load()
    except FileNotFoundError:
        return None
    if image.size != (SIZE, SIZE) or image.mode != "P":
        raise ValueError(f"{name}: a portrait is a {SIZE}x{SIZE} indexed picture")
    pixels = [0 if index == BACKDROP else index for index in image.tobytes()]
    if max(pixels) > 15:
        raise ValueError(f"{name}: a portrait has at most 15 colours")
    levels = [*image.getpalette()[:48], *[0] * 48][:48]
    colours = [
        gba_video._rgb5(*(level >> 3 for level in levels[at : at + 3])) for at in range(0, 48, 3)
    ]
    tiles = b"".join(
        gba_video.pack4([pixels[(top + y) * SIZE + left + x] for y in range(8) for x in range(8)])
        for top in range(0, SIZE, 8)
        for left in range(0, SIZE, 8)
    )
    return [0, 0, *colours[2:]], tiles


def little_words(data):
    return [int.from_bytes(data[at : at + 4], "little") for at in range(0, len(data), 4)]


def bank_number(name):
    """The value EventVm.text_table holds for a bank."""
    return DS_BANK | int(name[3:]) if name.startswith("DS ") else int(name, 16)


def name_literal(name):
    """A speaker's name as the message text spells it."""
    source = re.sub(
        r"<party (\d)>", lambda match: "\1" + chr(FIRST_PARTY_NAME + int(match[1])), name
    )
    codes = source.encode("latin-1")
    return '"' + "".join(chr(c) if 32 <= c < 127 else f"\\{c:03o}" for c in codes) + '"'


def speaker_rows(speakers, numbers):
    """One row for each bank, scene and sprite a speaker is limited to.

    A row without a name is for messages that name nobody.
    """
    rows = []
    for speaker in speakers:
        if speaker["portrait"] not in numbers:
            continue
        for bank in speaker.get("banks", [None]):
            for scene in speaker.get("scenes", [ANY_ID]):
                for sprite in speaker.get("sprites", [ANY_ID]):
                    rows.append(
                        initializer(
                            [
                                name_literal(speaker["name"]) if "name" in speaker else "0",
                                f"{ANY_BANK if bank is None else bank_number(bank):#x}u",
                                str(scene),
                                str(sprite),
                                str(numbers[speaker["portrait"]]),
                            ]
                        )
                    )
    return rows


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
        narrow, palette = gba_video.window_template(art, colour)
        wide, wide_palette = gba_video.window_template(art, colour, gba_video.WIDE_WINDOW_W)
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
    data = json.loads(SPEAKERS.read_text(encoding="utf-8"))
    speakers = data["speakers"] + [
        {"sprites": [sprite], "portrait": portrait} for sprite, portrait in data["sprites"].items()
    ]
    names = sorted({row["portrait"] for row in speakers})
    pictures = {name: picture(name) for name in names}
    missing = [name for name, found in pictures.items() if not found]
    if missing and len(missing) < len(names):
        raise SystemExit("Missing portraits: " + ", ".join(missing))
    numbers = {name: at for at, name in enumerate(name for name in names if pictures[name])}
    portraits = [
        initializer([initializer(map(str, colours)), initializer(map(hex, little_words(tiles)))])
        for colours, tiles in (pictures[name] for name in numbers)
    ]
    out.mkdir(parents=True, exist_ok=True)
    (out / OUTPUT).write_text(
        "/* Generated by tools/make_dialogue_portraits.py. */\n"
        '#include "dialogue_portrait.h"\n\n'
        + table("CtDialoguePortrait", "ct_dialogue_portraits", portraits, "{{0}, {0}}")
        + table(
            "CtDialogueSpeaker",
            "ct_dialogue_speakers",
            speaker_rows(speakers, numbers),
            "{0, 0, 0, 0, 0}",
        )
        + "const uint32_t ct_wide_window_edge[8][CT_WIDE_WINDOW_EDGE_WORDS] = {\n    "
        + ",\n    ".join(wide_edges(read_rom()))
        + "\n};\n",
        encoding="ascii",
        newline="\n",
    )
    print(f"Dialogue portraits: {len(numbers)}")


if __name__ == "__main__":
    main()
