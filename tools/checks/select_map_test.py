"""Open the Select map on prepared checkpoints: screenshot it and report its draw time.

python tools/checks/select_map_test.py --tag live bedroom blue-imps
"""

import argparse
import struct
import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from checkpoints import load_catalog
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle

SELECT, START, A, DOWN = 4, 8, 1, 128


def run(ids, tag):
    catalog = load_catalog()
    out = ROOT / "build/previews"
    out.mkdir(parents=True, exist_ok=True)
    results = []
    with (
        emulator_lock(wait_seconds=500),
        GbaOracle(directory=ROOT / "build/oracle/select-map") as o,
    ):
        o.load_battery_save(b"\xff" * 32768)
        sym = GAME_SYMBOLS
        ui_at = symbol(sym, "g_developer_debug")
        try:
            build_at = symbol(sym, "g_area_map_cycles")
        except (KeyError, ValueError):
            build_at = None
        for _ in range(128):
            try:
                o.state()
                break
            except RuntimeError:
                o.run(1)

        def ui():
            return struct.unpack("<8I", o.read(ui_at, 32))

        for name in ids:
            index = next(i for i, c in enumerate(catalog) if c["id"] == name)
            o.tick(SELECT | START)
            o.tick(0)
            while ui()[2] != index:
                o.tick(DOWN)
                o.tick(0)
            o.tick(A)
            o.tick(0)
            for _ in range(240):
                o.tick(0)
            # Scripted entries may hold control briefly; the map is just a menu.
            # The map is drawn in one call when the page opens.
            o.run(2, ["select"])
            o.run(400)
            o.screenshot(out / f"select-map-{name}-{tag}.png")
            cycles = struct.unpack("<I", o.read(build_at, 4))[0] if build_at else None
            results.append((name, cycles, round(cycles / 280896, 1) if cycles else None))
            o.run(2, ["select"])
            o.run(60)
    for row in results:
        print(row)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ids", nargs="+")
    parser.add_argument("--tag", default="live")
    args = parser.parse_args()
    run(args.ids, args.tag)
