"""Prepare an equipment-restored original save for the Blackbird Golem Boss scene.

Original file 2 supplies character resources and inventory. It is copied into
file 1 before boot, with only the wing entry, story and D2 event state changed.
This is a prepared encounter reference, not an earned Blackbird route.
"""

import argparse
import hashlib
import json
from pathlib import Path
import struct

import toolpath  # noqa: F401
from boss_checkpoints import ROUTE
from boss_prepared_reference import record_prepared
from checkpoint_save_audit import (
    GLOBAL_OFFSET,
    LOCATION_OFFSET,
    SLOT_SIZE,
    slot_checksum,
    valid_slot,
)
from extract_assets import ROOT

MOVIE = ROOT / "build/oracle/movies/events-blackbird.ctm"
SOURCE_SLOT = 1
BOOT_SLOT = 0


def prepare_battery(seed, rom):
    """Retain the restored original inventory and sheets; select the pre-fight wing state."""
    if not valid_slot(seed, SOURCE_SLOT):
        raise ValueError("Blackbird source must contain checksum-valid original file 2")
    if rom[0x3FFA7B:0x3FFA80] != bytes.fromhex("00 24 7e b0 05"):
        raise ValueError("Unexpected original character/inventory save record")
    data = bytearray(seed)
    data[:SLOT_SIZE] = seed[SOURCE_SLOT * SLOT_SIZE : (SOURCE_SLOT + 1) * SLOT_SIZE]
    entry = ROUTE["Golem Boss"]
    struct.pack_into("<H", data, LOCATION_OFFSET, entry["scene"])
    data[LOCATION_OFFSET + 2 : LOCATION_OFFSET + 5] = bytes(
        ((entry["x"] - 8) // 16, (entry["y"] - 15) // 16, entry["facing"])
    )
    data[GLOBAL_OFFSET] = entry["story"]
    data[GLOBAL_OFFSET + 0xD2] = entry["global"]["210"]
    struct.pack_into("<H", data, 0x1FF0, slot_checksum(data, BOOT_SLOT))
    if not valid_slot(data, BOOT_SLOT):
        raise ValueError("Prepared original save failed its checksum")
    return bytes(data)


def record(directory, resources_save=None, resources_slot=0):
    prepare = prepare_battery
    resource_metadata = None
    if resources_save is not None:
        original = resources_save.read_bytes()
        if not valid_slot(original, resources_slot):
            raise ValueError("Resource fixture must be a checksum-valid original save slot")

        def prepare(seed, rom):
            data = bytearray(prepare_battery(seed, rom))
            start = resources_slot * SLOT_SIZE
            # FF:FA7B's first record includes inventory and all seven sheets.
            data[:0x430] = original[start : start + 0x430]
            struct.pack_into("<H", data, 0x1FF0, slot_checksum(data, BOOT_SLOT))
            return bytes(data)

        resource_metadata = dict(
            save_sha256=hashlib.sha256(original).hexdigest(),
            slot=resources_slot,
            copied_save_bytes=[0, 0x430],
            changed_before_boot=True,
        )
    report = record_prepared(
        directory,
        MOVIE,
        prepare,
        "Golem Boss",
        0xF3,
        0,
        "Prepared original wing entry; not an earned Blackbird route",
    )
    report.update(source_slot=SOURCE_SLOT, boot_slot=BOOT_SLOT)
    if resource_metadata:
        report["resource_fixture"] = resource_metadata
    (directory / "prepared-reference.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "build/boss-golem-boss-source")
    parser.add_argument("--resources-save", type=Path)
    parser.add_argument("--resources-slot", type=int, choices=range(3), default=0)
    args = parser.parse_args()
    print(json.dumps(record(args.out, args.resources_save, args.resources_slot), indent=2))


if __name__ == "__main__":
    main()
