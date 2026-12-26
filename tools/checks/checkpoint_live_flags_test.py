"""Verify the compiled early checkpoints against the SNES route's globals."""

import struct

import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS
from checkpoints import ROOT, load_catalog
from emulator_test import emulator_lock, symbol
from gba_oracle import GbaOracle

CASES = ("600ad-world", "600ad-residence", "600ad-market", "guardia-forest")


def main():
    save = ROOT / "build/reference-saves/oracle/saves/fantasyanime/ctsave01-kidnapping.srm"
    flags = save.read_bytes()[0x603:0x803]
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
                vm = oracle.opening()[31]
                actual = oracle.read(vm + 0x4000, 512)
                if actual != flags:
                    changes = [
                        (hex(i), flags[i], actual[i]) for i in range(512) if flags[i] != actual[i]
                    ]
                    raise AssertionError(f"{case}: live global differences {changes}")
                print(f"{case}: all 512 live global bytes match the SNES route")


if __name__ == "__main__":
    main()
