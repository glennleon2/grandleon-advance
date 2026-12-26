"""Compare early checkpoint globals with an actual route from an SNES save."""

import ctypes as C

import toolpath  # noqa: F401
from roms import snes_rom
from checkpoints import ROOT, get_checkpoint
from checkpoint_save_audit import GLOBAL_OFFSET, valid_slot
from snes_oracle import SnesOracle

SAVE = ROOT / "build/reference-saves/oracle/saves/fantasyanime/ctsave01-kidnapping.srm"
ROUTE = "D D D D L D D D D D D L L L D L L L L L L L L L L U L L L L U L U L U".split()
RESIDENCE_ROUTE = "D D D D L D D L L L L L L L".split()
MARKET_ROUTE = "D D D D L D D D D D L L L L L L L L L".split()
KEY = {"D": "DOWN", "L": "LEFT", "U": "UP"}


def compare(oracle, checkpoint):
    recipe = get_checkpoint(checkpoint)
    expected = bytearray(512)
    expected[0] = recipe["story"]
    for offset, value in recipe["global"].items():
        expected[offset] = value
    actual = oracle.wram()[0x10000:0x10200]
    differences = [(i, expected[i], actual[i]) for i in range(512) if expected[i] != actual[i]]
    if differences:
        raise AssertionError(f"{checkpoint}: global differences {differences}")
    print(f"{checkpoint}: all 512 global bytes match SNES")


def main():
    data = SAVE.read_bytes()
    if not valid_slot(data, 0):
        raise ValueError("Reference slot failed the original save checksum")
    oracle = SnesOracle(snes_rom())
    try:
        C.memmove(oracle.lib.retro_get_memory_data(0), data, len(data))
        for start, frames, keys in (
            (1620, 5, ["START"]),
            (2420, 2, ["DOWN"]),
            (2452, 2, ["DOWN"]),
            (2484, 2, ["DOWN"]),
            (2516, 4, ["A"]),
        ):
            oracle.run(start - oracle.frame)
            oracle.run(frames, keys)
        oracle.run(2645 - oracle.frame)
        state = oracle.status()
        if (state["scene"], state.get("world_x"), state.get("world_y")) != (497, 440, 216):
            raise AssertionError(f"Unexpected save position: {state}")
        if oracle.wram()[0x10000:0x10200] != data[GLOBAL_OFFSET : GLOBAL_OFFSET + 512]:
            raise AssertionError("Loaded globals differ from the battery save")
        compare(oracle, "600ad-world")
        size = oracle.lib.retro_serialize_size()
        state = C.create_string_buffer(size)
        if not oracle.lib.retro_serialize(state, size):
            raise RuntimeError("Could not capture the original starting state")
        for step in RESIDENCE_ROUTE:
            oracle.run(8, [KEY[step]])
        oracle.run(1, ["A"])
        result = oracle.run(180)
        if result["scene"] != 114:
            raise AssertionError(f"Residence route reached the wrong scene: {result}")
        compare(oracle, "600ad-residence")
        if not oracle.lib.retro_unserialize(state, size):
            raise RuntimeError("Could not restore the original starting state")
        for step in MARKET_ROUTE:
            oracle.run(8, [KEY[step]])
        oracle.run(1, ["A"])
        result = oracle.run(180)
        if result["scene"] != 118:
            raise AssertionError(f"Market route reached the wrong scene: {result}")
        compare(oracle, "600ad-market")
        if not oracle.lib.retro_unserialize(state, size):
            raise RuntimeError("Could not restore the original starting state")
        for step in ROUTE:
            oracle.run(8, [KEY[step]])
        oracle.run(1, ["A"])
        state = oracle.run(180)
        if state["scene"] != 119:
            raise AssertionError(f"Forest route reached the wrong scene: {state}")
        compare(oracle, "guardia-forest")
    finally:
        oracle.close()


if __name__ == "__main__":
    main()
