"""Put a file with every Extras entry discovered into a battery save.

The file is an ordinary New Game in Crono's room; only its collection records
are filled in. It replaces one of the three files. The other two are kept, and
the whole save is first copied beside itself as *.before-extras.sav.
"""

from __future__ import annotations

import argparse
import shutil
import struct
from pathlib import Path

import toolpath  # noqa: F401
from cartridge import GAME
from early_scene_test import HEADER, checksum, records

ROOT = Path(__file__).resolve().parents[2]
SEED = ROOT / "build/oracle/early-scene-bedroom-seed.sav"
SLOT_BYTES = 10240  # two journal banks, src/core/save.h
SLOT_FIELD = 21  # in a bank's header, outside its checksum
STORY = 32
SYSTEM = 32 + 512 + 64  # of the $7E:2000 span in a file's payload
# Offsets and sizes in that span: src/menu/extras.h and src/menu/extras_discovery.h.
COLLECTION, VIEWS, MUSIC = (0xF00, 94), (0xF60, 22), (0xFF0, 9)


def prepared_save(story: int | None = None, everything: bool = True) -> bytes:
    """A battery image with one file, with a full or an empty collection."""
    if not SEED.exists():
        raise SystemExit(f"{SEED.name} is missing: run tools/checks/early_scene_test.py first.")
    seed = SEED.read_bytes()
    source = max(records(seed), key=lambda record: record["generation"])
    header, body = bytearray(source["header"]), bytearray(source["body"])
    if story is not None:
        body[STORY] = story
    for offset, size in (COLLECTION, VIEWS, MUSIC):
        start = SYSTEM + offset
        body[start : start + size] = (b"\xff" if everything else b"\0") * size
    header[SLOT_FIELD] = 0
    struct.pack_into("<I", header, 8, 1)
    struct.pack_into("<I", header, 16, 0xFFFFFFFE)
    struct.pack_into("<I", header, 12, checksum((header[:12], body)))
    image = bytearray(b"\xff" * 32768)
    image[:HEADER] = header
    image[HEADER : HEADER + len(body)] = body
    return bytes(image)


def replace_file(battery: bytes, slot: int) -> bytes:
    """`battery` with the unlocked file in `slot` and every other byte kept."""
    banks = bytearray(prepared_save()[:SLOT_BYTES])
    banks[SLOT_FIELD] = slot
    start = slot * SLOT_BYTES
    return battery[:start] + bytes(banks) + battery[start + SLOT_BYTES :]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--file", type=int, choices=(1, 2, 3), required=True, help="the file to replace"
    )
    parser.add_argument("--save", type=Path, default=GAME.with_suffix(".sav"))
    args = parser.parse_args()
    backup = args.save.with_suffix(".before-extras.sav")
    if backup.exists():
        raise SystemExit(f"{backup} already exists; move it away first")
    shutil.copy2(args.save, backup)
    args.save.write_bytes(replace_file(args.save.read_bytes(), args.file - 1))
    print(f"File {args.file} of {args.save} replaced; the earlier save is {backup}")


if __name__ == "__main__":
    main()
