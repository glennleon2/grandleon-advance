"""Inspect every video frame when entering 600 A.D. buildings from the map."""

import struct
import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS
from checkpoints import load_catalog
from emulator_test import emulator_lock, symbol
from gba_oracle import GbaOracle

CASES = (
    ("residence", 114, "D D D D L D D L L L L L L L"),
    ("market", 118, "D D D D L D D D D D L L L L L L L L L"),
)
KEYS = {"D": 128, "L": 32}


def purple_pixels(oracle):
    width, height, pitch, raw = oracle.video
    if oracle.pixel_format != 2:
        raise AssertionError("Expected mGBA RGB565 output")
    count = 0
    for y in range(height):
        for x in range(width):
            offset = y * pitch + x * 2
            color = raw[offset] | raw[offset + 1] << 8
            r, g, b = color >> 11, (color >> 5) & 63, color & 31
            count += r > 22 and g < 40 and b > 22
    return count


def main():
    ui = symbol(GAME_SYMBOLS, "g_developer_debug")
    target = [c["id"] for c in load_catalog()].index("600ad-world")
    with emulator_lock(wait_seconds=60):
        for name, scene, route in CASES:
            with GbaOracle(GAME) as oracle:
                oracle.run(200)
                oracle.tick(12)
                for _ in range(60):
                    if struct.unpack("<8I", oracle.read(ui, 32))[1] == 1:
                        break
                    oracle.tick(0)
                else:
                    raise AssertionError("checkpoint menu did not open")
                for _ in range(len(load_catalog()) + 2):
                    current = struct.unpack("<8I", oracle.read(ui, 32))[2]
                    if current == target:
                        break
                    oracle.tick(128 if current < target else 64)
                else:
                    raise AssertionError("could not select 600ad-world")
                oracle.tick(1)
                oracle.tick(0, 200)
                for step in route.split():
                    oracle.tick(KEYS[step], 8)
                oracle.override_input(1)
                maximum = 0
                try:
                    for frame in range(30):
                        oracle.run(1)
                        if frame == 2:
                            oracle.override_input(0)
                        maximum = max(maximum, purple_pixels(oracle))
                finally:
                    oracle.override_input(0)
                if oracle.status()["scene"] != scene:
                    raise AssertionError(f"{name}: wrong destination")
                if maximum > 1000:
                    raise AssertionError(f"{name}: {maximum} purple pixels in a transition frame")
                print(f"{name}: reached scene {scene}; maximum purple pixels in a frame: {maximum}")


if __name__ == "__main__":
    main()
