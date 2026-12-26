"""Record a prepared original R-Series entry through its real Factory events.

Only an independent SRAM fixture is prepared before boot. Afterwards the
original ROM, combat state and coordinates remain read-only; ordinary inputs
drive the shutters, Robo scene and six-robot encounter. This is a prepared
reference, not a controller-earned Factory victory movie.
"""

import argparse
import json
from pathlib import Path
import struct

import toolpath  # noqa: F401
from boss_checkpoints import ROUTE
from checkpoint_save_audit import (
    GLOBAL_OFFSET,
    LOCATION_OFFSET,
    SLOT_SIZE,
    slot_checksum,
    valid_slot,
)
from extract_assets import ROOT
from boss_prepared_reference import record_prepared

MOVIE = ROOT / "build/oracle/movies/battle-r-series.ctm"
FIELD_SETTLE_FRAMES = 90
SAVE_SLOT = 1


def prepare_battery(seed, rom):
    """Return a separate checksum-valid post-power entry; retain original resources."""
    data = bytearray(seed)
    if not valid_slot(data, SAVE_SLOT):
        raise ValueError("Factory seed must contain a valid original file 2")
    record = rom[0x3FFA7B:0x3FFA80]
    if record != bytes.fromhex("00 24 7e b0 05"):
        raise ValueError("Unexpected original character/inventory save record")
    start = SAVE_SLOT * SLOT_SIZE
    party = start + 0x2980 - int.from_bytes(record[:2], "little")
    data[party : party + 7] = bytes((0, 2, 3, 1, 128, 128, 128))
    entry = ROUTE["R-Series"]
    struct.pack_into("<H", data, start + LOCATION_OFFSET, entry["scene"])
    data[start + LOCATION_OFFSET + 2 : start + LOCATION_OFFSET + 5] = bytes(
        ((entry["x"] - 8) // 16, (entry["y"] - 16) // 16, entry["facing"])
    )
    data[start + GLOBAL_OFFSET] = entry["story"]
    for address in (0x58, 0x1ED):
        data[start + GLOBAL_OFFSET + address] = entry["global"][str(address)]
    struct.pack_into("<H", data, 0x1FF0 + SAVE_SLOT * 2, slot_checksum(data, SAVE_SLOT))
    if not valid_slot(data, SAVE_SLOT):
        raise ValueError("Prepared original save failed its checksum")
    return bytes(data)


def record(directory):
    return record_prepared(
        directory,
        MOVIE,
        prepare_battery,
        "R-Series",
        0xF8,
        FIELD_SETTLE_FRAMES,
        "Original room/script/formation reference; not a Factory victory movie",
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "build/boss-r-series-source")
    args = parser.parse_args()
    print(json.dumps(record(args.out), indent=2))


if __name__ == "__main__":
    main()
