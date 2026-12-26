"""Compare an in-flight enemy segment with Wait active in original SNES9x.

Uses the recorded canyon battle state and writes test setup only to emulated
WRAM; no ROM or save file is changed. Requires build/oracle/canyon-battle-32184.state.
"""

import ctypes as C
import toolpath  # noqa: F401
from roms import snes_rom
from snes_oracle import ROOT, SnesOracle

BATTLE = ROOT / "build/oracle/canyon-battle-32184.state"


def main():
    if not BATTLE.is_file():
        print(f"skipped: {BATTLE.name} is not recorded")
        return
    oracle = SnesOracle(snes_rom())
    try:
        oracle.load(BATTLE)
        oracle.run(1)
        w = oracle.wram()
        mem = oracle.lib.retro_get_memory_data(2)
        x, y = w[0x1D0F], w[0x1D26]
        setup = {
            0x95DB: 2,
            0x99E1: 0x40,
            0x99E0: 0x40,
            0xA013: 0,
            0xA0FD: 0,
            0x98A7: 1,
            0x9819: 1,
            0x9742: 2,
            0x9737: 0,
            0x98C2: 1,
            0x9786: 0,
            0x98AF: x,
            0x98B7: y,
            0xAFAE: 100,
            0x9897: 7,
        }
        for address, value in setup.items():
            C.memmove(mem + address, bytes([value]), 1)
        observed = []
        for _ in range(15):
            oracle.run(1)
            w = oracle.wram()
            observed.append(
                (w[0x99E0], w[0x9737], w[0x1D0F] - x, w[0x1D26] - y, w[0xAFAE], w[0x9897])
            )
        expected = [
            (
                0x40,
                (frame + 1) // 2 if frame < 15 else 0,
                ((frame + 1) // 2) - 1 if frame < 15 else 7,
                0,
                100,
                7,
            )
            for frame in range(1, 16)
        ]
        assert observed == expected, (observed, expected)
        print("SNES Wait movement:", observed)
    finally:
        oracle.close()


if __name__ == "__main__":
    main()
