"""Check world-map terrain palettes in the actual development cartridge."""

import struct
from pathlib import Path

import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS
from checkpoints import load_catalog
from emulator_test import emulator_lock, symbol
from gba_oracle import GbaOracle

ROOT = Path(__file__).resolve().parents[2]
CASES = (
    "1000ad-world",
    "600ad-world",
    "future-world",
    "prehistoric-world",
    "ice-age-world",
    "zeal-world",
    "last-village-world",
)


def main():
    catalog = [c["id"] for c in load_catalog()]
    ui = symbol(GAME_SYMBOLS, "g_developer_debug")
    with emulator_lock(wait_seconds=60):
        for case in CASES:
            with GbaOracle(GAME) as oracle:
                oracle.run(200)
                oracle.tick(12)
                for _ in range(60):
                    if struct.unpack("<8I", oracle.read(ui, 32))[1] == 1:
                        break
                    oracle.tick(0)
                else:
                    raise AssertionError("checkpoint menu did not open")
                target = catalog.index(case)
                for _ in range(len(catalog) + 2):
                    current = struct.unpack("<8I", oracle.read(ui, 32))[2]
                    if current == target:
                        break
                    oracle.tick(128 if current < target else 64)
                else:
                    raise AssertionError(f"could not select {case}")
                oracle.tick(1)
                oracle.tick(0, 240)
                colors = struct.unpack("<128H", oracle.read(0x05000000, 256))
                if sum(bool(c) for c in colors) < 32:
                    raise AssertionError(f"{case}: terrain palette is mostly black")
                print(f"{case}: {sum(bool(c) for c in colors)} nonblack terrain colours")
                if case == "600ad-world":
                    save = (
                        ROOT
                        / "build/reference-saves/oracle/saves/fantasyanime/ctsave01-kidnapping.srm"
                    )
                    if save.exists():
                        source = save.read_bytes()[0x603:0x803]
                        vm = oracle.opening()[31]
                        if oracle.read(vm + 0x4000, 512) != source:
                            raise AssertionError(
                                "600ad-world: live global state differs from SNES slot 1"
                            )
                        print("600ad-world: all 512 live global bytes match SNES slot 1")


if __name__ == "__main__":
    main()
