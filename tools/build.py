"""Build the game from the player's own ROM dumps.

    python tools/build.py                  the game, with the developer menu
    python tools/build.py --no-debug-menu  the game without it
    python tools/build.py --tests          the unit test cartridges

The first build extracts the assets, which takes a while; later ones reuse them.
"""

from __future__ import annotations

import argparse
import subprocess
import sys
import time

import asset_build
import cartridge
import rom_size_report
from roms import MissingRom

MOVIES = "op_ds enosp1_ds enosp2_ds m1_ds m2_ds m3_ds m4_ds m5_ds m6_ds m7_ds".split()
SEQUENCES = (0, 7, 9)


def parse_arguments():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--no-debug-menu", action="store_true", help="leave the developer menu out")
    parser.add_argument("--pad", action="store_true", help="pad the image to a power of two")
    parser.add_argument(
        "--define",
        action="append",
        default=[],
        metavar="NAME",
        help="build a variant with this macro",
    )
    parser.add_argument("--extract-only", action="store_true", help="stop after the assets")
    parser.add_argument("--skip-assets", action="store_true", help="compile without checking them")
    parser.add_argument(
        "--redo", action="append", default=[], metavar="STEP", help="run this asset step again"
    )
    parser.add_argument("--list-steps", action="store_true", help="show the asset steps")
    kind = parser.add_mutually_exclusive_group()
    kind.add_argument("--tests", action="store_true", help="the unit test cartridges")
    kind.add_argument("--dream-tests", action="store_true", help="the bonus content's cartridges")
    kind.add_argument("--movie", choices=MOVIES, help="a player for one Theater movie")
    kind.add_argument("--sequence", type=int, choices=SEQUENCES, help="a player for one sequence")
    return parser.parse_args()


def chosen_cartridges(arguments):
    if arguments.tests:
        return [cartridge.unit_tests(), cartridge.logic_tests()]
    if arguments.dream_tests:
        return cartridge.dream_tests()
    if arguments.movie:
        data = f"build/movie/{arguments.movie}-data.s"
        command = ["tools/theater_movies.py", "--movie", arguments.movie, "--out", data]
        subprocess.run([sys.executable, *command], cwd=cartridge.ROOT, check=True)
        return [cartridge.movie_player(arguments.movie)]
    if arguments.sequence is not None:
        return [cartridge.sequence_test(arguments.sequence)]
    return [cartridge.game(not arguments.no_debug_menu, tuple(arguments.define))]


def main():
    arguments = parse_arguments()
    if arguments.list_steps:
        print("\n".join(row.name for row in asset_build.STEPS))
        return
    begin = time.monotonic()
    with cartridge.build_lock():
        if not arguments.skip_assets:
            print("Checking the extracted assets", flush=True)
            ran = asset_build.extract_assets(arguments.redo)
            print(f"{len(ran) or 'No'} asset steps needed work", flush=True)
        if arguments.extract_only:
            return
        for target in chosen_cartridges(arguments):
            rom = cartridge.build_cartridge(target, arguments.pad)
            if rom == cartridge.GAME:
                rom_size_report.write_report(target.path(".elf"), rom)
            name = rom.relative_to(cartridge.ROOT).as_posix()
            print(f"{name}: {rom.stat().st_size:,} bytes, {time.monotonic() - begin:.0f} s")


if __name__ == "__main__":
    try:
        main()
    except (MissingRom, RuntimeError) as problem:
        raise SystemExit(str(problem)) from None
