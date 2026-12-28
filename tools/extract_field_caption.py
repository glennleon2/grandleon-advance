"""Extract the original field-caption records from the verified ROM.

Also sets the port's caption letters out as the letters src/field/field_caption.c draws."""

from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
from string import ascii_uppercase
from extract_assets import ROOT, read_rom, c_array
import port_font
from roms import snes_rom

LETTER_ROWS = 7
FACE = 13  # BG palette 0's copy of source BG3 palette 3, lightest color


def letters():
    """Each letter's rows as 4bpp pixels, then its width with the one-column gap."""
    font, out = port_font.glyphs(), []
    for character in ascii_uppercase + ".":
        columns = [bits for bits in font[ord(character) - 32] if bits]
        if any(bits >> LETTER_ROWS for bits in columns):
            raise ValueError(f"Caption letter {character} is taller than {LETTER_ROWS} rows")
        rows = [
            sum(FACE << x * 4 for x, bits in enumerate(columns) if bits >> y & 1)
            for y in range(LETTER_ROWS)
        ]
        out.append("{{" + ",".join(f"0x{row:x}" for row in rows) + f"}},{len(columns) + 1}}}")
    return out


def extract(path, out):
    rom = read_rom(path)
    offsets = []
    cursor = 0
    records = []
    for _ in range(47):
        offsets.append(cursor)
        begin = cursor
        while not rom[0x3DA000 + cursor] & 0x80:
            cursor += 1
        cursor += 1
        records.append(rom[0x3DA000 + begin : 0x3DA000 + cursor])
    text = rom[0x3DA000 : 0x3DA000 + cursor]
    for record in records:
        if any(len(line) > 32 for line in record[:-1].split(b"/")):
            raise ValueError("Caption line exceeds32 cells")
    out.mkdir(parents=True, exist_ok=True)
    source = [
        '/* Generated from verified local USA ROM. DO NOT distribute. */\n#include "field_caption.h"\n',
        c_array("field_caption_text", "uint8_t", "[]", list(text)),
        "const unsigned field_caption_text_size=%d;\n" % len(text),
        c_array("field_caption_offsets", "uint16_t", "[FIELD_CAPTION_RECORDS]", offsets),
        "const FieldCaptionLetter field_caption_letters[FIELD_CAPTION_LETTERS]={\n"
        + ",\n".join(letters())
        + "\n};\n",
    ]
    (out / "field_caption_assets.c").write_text("".join(source), encoding="ascii")
    manifest = {
        "schema_version": 1,
        "source_rom_sha256": hashlib.sha256(rom).hexdigest(),
        "source_records": "FD:A000,47 records terminated by bit7, followed by non-table code",
        "records": len(records),
        "text_bytes": len(text),
        "text_sha256": hashlib.sha256(text).hexdigest(),
        "output_sha256": hashlib.sha256((out / "field_caption_assets.c").read_bytes()).hexdigest(),
    }
    (out / "field-caption-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    return manifest


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("--rom", type=Path, default=snes_rom())
    p.add_argument("--out", type=Path, default=ROOT / "build/generated")
    a = p.parse_args()
    print(json.dumps(extract(a.rom, a.out), indent=2))
