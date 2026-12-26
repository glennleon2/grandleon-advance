"""Check actual world-year placard pixels are centered within their frames."""

import struct
import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS
from checkpoints import load_catalog
from emulator_test import emulator_lock, symbol
from gba_oracle import GbaOracle


def main():
    symbols = GAME_SYMBOLS
    ui = symbol(symbols, "g_developer_debug")
    width_at = symbol(symbols, "world_date_width")
    base_at = symbol(symbols, "window_base")
    frame_at = symbol(symbols, "ct_world_year_frame")
    catalog = [c["id"] for c in load_catalog()]
    with emulator_lock(wait_seconds=60):
        for case in ("600ad-world", "1000ad-world"):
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
                    cur = struct.unpack("<8I", oracle.read(ui, 32))[2]
                    if cur == target:
                        break
                    oracle.tick(128 if cur < target else 64)
                else:
                    raise AssertionError("checkpoint selection failed")
                oracle.tick(1)
                oracle.tick(0, 180)
                width = struct.unpack("<I", oracle.read(width_at, 4))[0]
                base = struct.unpack("<I", oracle.read(base_at, 4))[0]
                if not 16 <= width <= 160:
                    raise AssertionError((case, "width", width))
                reference = oracle.read(frame_at, 320)
                tiles = oracle.read(0x06010000 + base * 32, 8192)
                changed = []
                for y in range(16):
                    for x in range(width):
                        sx = x if x < 6 else 20 - width + x if x >= width - 6 else 6 + (x - 6) % 8
                        background = reference[y * 20 + sx] & 15
                        cy = 32 + y
                        tile = ((x >> 6) << 6) + ((cy >> 3) << 3) + ((x >> 3) & 7)
                        byte = tiles[tile * 32 + (cy & 7) * 4 + (x & 7) // 2]
                        pixel = (byte >> (4 * (x & 1))) & 15
                        if pixel != background:
                            changed.append(x)
                if not changed:
                    raise AssertionError((case, "no text pixels"))
                left, right = min(changed), max(changed)
                if abs(left - (width - 1 - right)) > 2:
                    raise AssertionError((case, "off center", width, left, right))
                print(f"{case}: frame width {width}, text bounds {left}..{right}")


if __name__ == "__main__":
    main()
