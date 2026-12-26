"""List checksum-valid SNES saves with matching checkpoint story counters.

Matching a counter is only a candidate: optional flags and route choices differ.
The report never imports save data or alters a checkpoint.
"""

from pathlib import Path
import argparse
import json

import toolpath  # noqa: F401
from checkpoints import load_catalog

SLOT_SIZE = 0xA00
GLOBAL_OFFSET = 0x603  # FF:FA7B: 05B0 + 0033 + 0010 + 0010
LOCATION_OFFSET = 0x5F3  # FF:FA7B copies low WRAM $0100..010F here


def slot_checksum(image, slot):
    """Return the original slot's 16-bit end-around-carry word sum."""
    if len(image) != 8192 or not 0 <= slot < 3:
        raise ValueError("Expected one of three slots in an original 8 KiB save")

    def word(offset):
        return int.from_bytes(image[offset : offset + 2], "little")

    start = slot * SLOT_SIZE
    total = carry = 0
    for offset in range(SLOT_SIZE - 2, -1, -2):
        total += word(start + offset) + carry
        carry, total = total >> 16, total & 0xFFFF
    return total


def valid_slot(image, slot):
    if len(image) != 8192 or not 0 <= slot < 3:
        return False

    def word(offset):
        return int.from_bytes(image[offset : offset + 2], "little")

    return word(0x1FF8 + 2 * slot) == 0xE41B and slot_checksum(image, slot) == word(
        0x1FF0 + 2 * slot
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("saves", type=Path)
    args = parser.parse_args()
    candidates = {}
    for path in sorted(args.saves.rglob("*.srm")):
        image = path.read_bytes()
        for slot in range(3):
            if not valid_slot(image, slot):
                continue
            start = slot * SLOT_SIZE + GLOBAL_OFFSET
            flags = image[start : start + 0x200]
            location = slot * SLOT_SIZE + LOCATION_OFFSET
            scene = int.from_bytes(image[location : location + 2], "little")
            x, y = image[location + 2 : location + 4]
            candidates.setdefault(flags[0], []).append((path, slot, flags, scene, x, y))
    report = []
    for checkpoint in load_catalog():
        expected = bytearray(512)
        expected[0] = checkpoint["story"]
        for offset, value in checkpoint["global"].items():
            expected[offset] = value
        matches = []
        for path, slot, flags, scene, x, y in candidates.get(checkpoint["story"], []):
            differences = sum(a != b for a, b in zip(expected, flags))
            matches.append(
                {
                    "save": str(path),
                    "slot": slot + 1,
                    "scene": scene,
                    "source_x": x,
                    "source_y": y,
                    "same_world_location": scene == checkpoint["scene"]
                    and 0x1F0 <= scene <= 0x1F7
                    and x * 8 == checkpoint["x"]
                    and y * 8 == checkpoint["y"],
                    "different_global_bytes": differences,
                }
            )
        matches.sort(
            key=lambda x: (
                not x["same_world_location"],
                x["different_global_bytes"],
                x["save"],
                x["slot"],
            )
        )
        report.append(
            {"checkpoint": checkpoint["id"], "story": checkpoint["story"], "candidates": matches}
        )
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
