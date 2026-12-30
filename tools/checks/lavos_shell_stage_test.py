"""The shell's stage on the cartridge: spines, mist, the menu, and the next form by itself.

The shell's top edge blends into the storm in colours mixed as the palette changes.
The spines are painted in the sky, so every still row of it must show the shell layer's own
column, whatever the camera does, while the mist above the shell's edge moves. The start menu
must open over a dark screen, and the next form's fight begins without a walk to the shell.
"""

import argparse
import struct
from pathlib import Path

import toolpath  # noqa: F401
from cartridge import GAME, ROOT
from checkpoints import prepare_named_save
from early_scene_test import SceneProbe
from emulator_test import symbol
from gba_oracle import GbaOracle
from lavos_stage_assets import constants
from PIL import Image

START = 8
ROW_WORDS, LINES = 9, 161
ROW_BG1, ROW_X = 2, 7
BATTLE_RUNNING = 2
PALETTE = 0x05000000
SKY_ROW, SHELL_ROW, HALF_ROW = 3, 7, 11
SHELL_SHADOW = 14  # a colour of the shell's row that is its shadow's, in every row


def signed(value, bits):
    return value - (1 << bits) if value >> (bits - 1) else value


class ShellRun:
    def __init__(self, oracle, rom):
        self.oracle = oracle
        self.symbols = rom.with_suffix(".sym")
        oracle.load_battery_save(bytes(prepare_named_save("boss-lavos-shell")[0]))
        SceneProbe(oracle, self.at("g_boot_debug")).start_menu()
        oracle.tick(1)

    def at(self, name):
        return symbol(self.symbols, name)

    def fighting(self):
        return struct.unpack("<2I", self.oracle.read(self.at("g_battle_debug"), 8))[1] == (
            BATTLE_RUNNING
        )

    def rows(self):
        """Each line's words of the raster on show."""
        lines = struct.unpack("<I", self.oracle.read(self.at("active_raster_lines"), 4))[0]
        words = struct.unpack(
            f"<{ROW_WORDS * (LINES - 1)}I", self.oracle.read(lines, ROW_WORDS * (LINES - 1) * 4)
        )
        return [words[at : at + ROW_WORDS] for at in range(0, len(words), ROW_WORDS)]


def check_blend(run, frame):
    """The colours of the shell's top edge lie halfway between the sky's and the shell's as
    shown, in a flash too."""
    colours = struct.unpack("<256H", run.oracle.read(PALETTE, 512))
    behind = struct.unpack("<16H", run.oracle.read(run.at("ct_lavos_shell_shades_behind"), 32))
    for colour in set(range(1, 16)) - {SHELL_SHADOW}:
        sky, shell = colours[SKY_ROW * 16 + 1 + behind[colour]], colours[SHELL_ROW * 16 + colour]
        for part in (0, 5, 10):
            low, high, mixed = (
                word >> part & 31 for word in (sky, shell, colours[HALF_ROW * 16 + colour])
            )
            assert mixed == (low + high) // 2, (frame, colour, part, low, high, mixed)
    return colours[SHELL_ROW * 16 + 1 : SHELL_ROW * 16 + 16]


def check_layers(run, numbers, frames=700):
    """The still rows keep to the shell; the mist passes over them."""
    still, mist, views, lights = numbers["LAVOS_SKY_STILL_ROWS"], set(), set(), set()
    for frame in range(frames):
        run.oracle.run(1, int(frame % 24 < 2))
        if frame % 5:
            continue
        lights.add(check_blend(run, frame))
        rows = run.rows()
        shell = rows[-1][ROW_BG1]
        column, top = shell & 511, -signed(shell >> 16 & 511, 9)
        views.add(column)
        for line in range(still - 6):
            across = signed(rows[line][ROW_X] & 0x0FFFFFFF, 28) >> 8
            assert across == signed(column, 9), (frame, line, across, column)
        if top > 1:
            mist.add((rows[0][ROW_BG1] - column) & 255)
            assert rows[top][ROW_BG1] == shell, (frame, top)
    assert len(mist) > 40, f"The mist took {len(mist)} places"
    assert len(views) > 1, "The camera never moved"
    assert len(lights) > 1, "No flash changed the shell's colours"


def check_menu(run, out):
    """From Start to the menu, a frame shows the whole stage, darkness or the menu."""
    picture = out / "menu.png"

    def shown():
        run.oracle.screenshot(picture)
        return Image.open(picture).convert("RGB").copy()

    def difference(one, other):
        pairs = zip(one.get_flattened_data(), other.get_flattened_data())
        return sum(a != b for a, b in pairs) / (one.width * one.height)

    run.oracle.run(60, 0)
    stage = shown()
    frames = []
    for frame in range(16):
        run.oracle.run(1, START if frame < 2 else 0)
        frames.append(shown())
    run.oracle.run(60, 0)
    menu = shown()
    dark = Image.new("RGB", stage.size)
    for number, frame in enumerate(frames):
        nearest = min(difference(frame, dark), difference(frame, menu), difference(frame, stage))
        # The water and the light turn between two frames of the stage: its shell does not.
        if nearest > 0.02:
            box = (60, 40, 180, 72)
            assert difference(frame.crop(box), stage.crop(box)) < 0.05, f"Torn frame {number}"
            assert frame.crop((0, 0, 40, 40)).getextrema() != ((0, 0),) * 3, number
    assert difference(menu, dark) > 0.5, "The menu did not open"
    run.oracle.run(300, 0)
    assert not run.fighting(), "A fight began behind the menu"
    run.oracle.run(2, 2)


def check_next_form(run):
    """The fight begins with no more input, a pause after the menu has closed."""
    for frame in range(600):
        if run.fighting():
            assert frame > 110, f"No pause: {frame} frames"
            return frame
        run.oracle.run(1, 0)
    raise AssertionError("The next form waits for the party to walk up to it")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--out", type=Path, default=ROOT / "build/lavos-shell-stage")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    with GbaOracle(args.rom) as oracle:
        run = ShellRun(oracle, args.rom)
        check_menu(run, args.out)
        paused = check_next_form(run)
        check_layers(run, constants("src/battle/lavos_stage.h", "LAVOS_"))
    print(f"The shell's stage holds together; the next form came after {paused} frames")


if __name__ == "__main__":
    main()
