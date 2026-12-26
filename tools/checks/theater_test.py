"""Play movies from the Theater page of the real cartridge, by controller input.

Opens title Extras on a prepared saved file, starts a movie and checks it the
way tools/checks/movie_player_test.py checks the standalone player, then checks that
the game comes back to the same Theater row, silent as before, with an unharmed save and
working menus. A second movie is cut short with B.
"""

from __future__ import annotations

import argparse
import json
import struct
from pathlib import Path

import numpy as np

import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS
from early_scene_test import SceneProbe
from emulator_test import symbol
from extras_save import prepared_save
from gba_oracle import GbaOracle
from movie_player_test import check_playback, differs, movie_loaded
from nds_extras_unlocks import MOVIE_ORDER
from stack_probe import stack_usage
from theater_movies import NAMES

ROOT = Path(__file__).resolve().parents[2]
A, B, UP, DOWN = 1, 2, 64, 128
EXTRAS_PHASE, START_MENU_PHASE = 9, 7
SONG_ID, NO_SONG = 14, 255  # in the driver's seq
VIEW_FLAGS = 124  # in CtExtrasState


class Theater:
    """The cartridge with its menus, driven by ordinary key presses."""

    def __init__(self, oracle: GbaOracle, symbols: Path, save: bytes) -> None:
        self.oracle, self.symbols, self.save = oracle, symbols, save
        oracle.load_battery_save(save)
        self.probe = SceneProbe(oracle, symbol(symbols, "g_boot_debug"))
        self.probe.start_menu()
        for key in (UP, 32, A, A):
            self.press(key)
        assert self.probe.boot()[1] == EXTRAS_PHASE, "title Extras did not open"

    def press(self, key: int) -> None:
        self.oracle.tick(key)
        self.oracle.tick(0)

    def page(self) -> dict:
        """The stable prefix of CtExtrasState."""
        values = struct.unpack("<I4H3B", self.oracle.read(symbol(self.symbols, "g_extras"), 15))
        return dict(
            zip(
                ("revision", "cursor", "scroll", "slot", "playing", "page", "root", "message"),
                values,
            )
        )

    def song(self) -> int:
        """The sound driver's song, or NO_SONG."""
        return self.oracle.read(symbol(self.symbols, "seq") + SONG_ID, 1)[0]

    def white(self) -> bool:
        """True when the emulator shows a mostly white line, as forced blank does."""
        width, height, pitch, data = self.oracle.video
        if self.oracle.pixel_format == 2:
            lines, full = np.frombuffer(data, "<u2").reshape(height, pitch // 2), 0xFFDF
        else:
            lines, full = np.frombuffer(data, "<u4").reshape(height, pitch // 4), 0xF8F8F8
        return bool(((lines[:, :width] & full) == full).all(1).any())

    def wait_for_page(self) -> None:
        """After a movie: until the restarted game runs its Extras page again."""
        for _ in range(240):
            self.oracle._run_one()
            assert not self.white(), "the return from a movie flashed white"
            if not movie_loaded(self.oracle, self.symbols) and self.probe.boot()[1] == EXTRAS_PHASE:
                break
        else:
            raise AssertionError("the game did not come back from the movie")
        self.oracle.tick(0, 4)


def run(rom: Path, symbols: Path, row: int, out: Path) -> dict:
    out.mkdir(parents=True, exist_ok=True)
    name = NAMES[MOVIE_ORDER[row]]
    with GbaOracle(rom=rom, directory=ROOT / f"build/oracle/theater-{row}") as oracle:
        theater = Theater(oracle, symbols, prepared_save(214, True))
        oracle.screenshot(out / "extras-home.png")
        theater.press(A)
        for _ in range(row):
            theater.press(DOWN)
        before = theater.page()
        assert before["cursor"] == row and before["root"] == 0, before
        oracle.screenshot(out / "theater.png")
        oracle.keys = A
        report = check_playback(oracle, symbols, name, in_game=True)
        theater.wait_for_page()
        after = theater.page()
        assert all(
            after[key] == before[key] for key in ("cursor", "scroll", "slot", "page", "root")
        ), (before, after)
        oracle.tick(0, 30)
        assert theater.song() == NO_SONG, "a song started after the movie"
        oracle.screenshot(out / f"after-{name}.png")
        # The next movie, cut short with B, must not also leave the page.
        theater.press(UP if row else DOWN)
        second = theater.page()["cursor"]
        oracle.keys = A
        for _ in range(150):
            oracle._run_one()
            oracle.keys = 0
        assert struct.unpack("<2I", oracle.read(symbol(symbols, "g_movie_status"), 8))[1] > 10, (
            "the second movie did not play"
        )
        oracle.keys = B
        theater.wait_for_page()
        assert theater.page()["cursor"] == second and theater.page()["page"] == before["page"]
        theater.press(B)
        theater.press(B)
        assert theater.probe.boot()[1] == START_MENU_PHASE, "B did not lead back to the file menu"
        assert oracle.battery_save() == theater.save, "watching movies changed the save"
        report["stack"] = stack_usage(oracle)
        assert report["stack"]["canary_present"], "the stack overflowed"
    if differs(report):
        raise SystemExit(f"{name} differs from the encoder: {json.dumps(report)}")
    return report


def locked_rows(rom: Path, symbols: Path, story: int) -> list[int]:
    """The rows a file at `story` with an empty collection cannot play."""
    with GbaOracle(rom=rom, directory=ROOT / "build/oracle/theater-locked") as oracle:
        theater = Theater(oracle, symbols, prepared_save(story, False))
        view = oracle.read(symbol(symbols, "g_extras") + VIEW_FLAGS, 2)
        return [
            row
            for row, number in enumerate(MOVIE_ORDER)
            if not view[number >> 3] >> (number & 7) & 1
        ]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--symbols", type=Path, default=GAME_SYMBOLS)
    parser.add_argument("--row", type=int, default=1, choices=range(len(MOVIE_ORDER)))
    parser.add_argument("--out", type=Path, default=ROOT / "build/previews/theater")
    a = parser.parse_args()
    if a.row == 1:
        assert locked_rows(a.rom, a.symbols, 3) == list(range(1, 10))
        assert locked_rows(a.rom, a.symbols, 141) == [5, 6, 7, 8, 9]
    result = run(a.rom, a.symbols, a.row, a.out)
    (ROOT / f"build/movie/theater-{result['movie']}.json").write_text(
        json.dumps(result, indent=2) + "\n"
    )
    print(json.dumps(result))
