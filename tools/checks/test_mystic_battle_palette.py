"""Compare the Mystic Mountain battle palette service to the original 65816.

Uses the developer checkpoint and ordinary controller input; both emulator
state and source ROM are read-only. Run after building the developer cartridge.
"""

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from battle_pan_report import open_checkpoint
from emulator_test import emulator_lock, symbol
from gba_oracle import GbaOracle
from snes_leaf import Leaf


def main():
    sym = GAME_SYMBOLS
    with emulator_lock(wait_seconds=300), GbaOracle() as o:
        open_checkpoint(o, symbol(sym, "g_developer_debug"), "mystic-mts")
        for _ in range(120):
            o.tick(64)  # Walk up to the original encounter.
        for _ in range(120):
            if o.state()[5] == 5:
                break
            o.tick(128)
        assert o.state()[5] == 5, "Mystic Mountain encounter did not start"
        o.tick(0, 80)  # Let the battle camera and entrance settle.
        world = symbol(sym, "g_world")
        assert o.read(world + 0x2A21, 1) == b"\0", "Expected ordinary encounter flags"
        source = Leaf()
        source.mem[:0x4000] = o.read(world, 0x4000)
        slot = source.mem[0x52C:0x538]
        assert slot[:3] == bytes((0x11, 0x79, 4)), "Unexpected Mystic Mountain palette track"
        observed = set()
        displayed = set()
        for _ in range(96):
            source.a = 0
            source.p = 0x20
            source.dp = 0x100
            source.db = 0
            source.bank = 0xFD
            source.s = 0x1FFF
            source.run(0xE39C)
            o.tick(0)
            record = o.read(world + 0x52C, 12)
            palette = o.read(world + 0x2200 + 0x79 * 2, 8)
            assert record == source.mem[0x52C:0x538], "Palette timing diverged from SNES"
            assert palette == source.mem[0x2200 + 0x79 * 2 : 0x2200 + 0x7D * 2], (
                "Palette colors diverged from SNES"
            )
            observed.add(bytes(palette))
            displayed.add(o.read(0x05000000 + 0x79 * 2, 8))
        assert o.state()[5] == 5 and len(observed) > 1, "Battle palette did not animate"
        assert len(displayed) > 1, "Animated colors did not reach hardware palette"
        print(
            "Mystic Mountain battle: 96 consecutive palette updates match original 65816; %d color states"
            % len(observed)
        )


if __name__ == "__main__":
    main()
