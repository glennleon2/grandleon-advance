"""The title's picture follows its song by the same time on every way into the title.

A cold start, leaving the file menu, a button pressed during the demo and the
demo's own end each start the song and then the picture.
"""

from __future__ import annotations

import struct

import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS
from emulator_test import symbol
from gba_oracle import GbaOracle

A, B, START = 1, 2, 8
TITLE_SONG = 0x30
BOOT_TITLE, BOOT_PLAY, BOOT_START_MENU = 2, 5, 7
LONGEST_WAIT = 12000
SONG_CHANGE = 4  # refreshes the driver may take to stop the demo's song first
TITLE_IDLE = 200  # refreshes of title before a button is pressed


class Title:
    def __init__(self, oracle):
        self.oracle = oracle
        self.audio = symbol(GAME_SYMBOLS, "g_audio_debug")
        self.boot = symbol(GAME_SYMBOLS, "g_boot_debug")
        for _ in range(300):
            try:
                oracle.state()
                return
            except RuntimeError:
                oracle.run(1)
        raise AssertionError("The game never started")

    def phase(self):
        return struct.unpack("<I", self.oracle.read(self.boot + 4, 4))[0]

    def song_plays(self):
        song, playing = struct.unpack("<2I", self.oracle.read(self.audio + 4, 8))
        return song == TITLE_SONG and playing & 0xFF != 0

    def wait(self, reached, what):
        for waited in range(LONGEST_WAIT):
            if reached():
                return waited
            self.oracle.tick(0)
        raise AssertionError(f"{what} never came")

    def lead(self):
        """Refreshes from the song's start to the picture's."""
        self.wait(lambda: self.song_plays() and self.phase() != BOOT_START_MENU, "The song")
        return self.wait(lambda: self.phase() == BOOT_TITLE, "The title")


def leads():
    with GbaOracle(rom=GAME) as oracle:
        title = Title(oracle)
        oracle.tick(0, 300)
        oracle.tick(A)  # past the health warning
        found = {"cold start": title.lead()}
        oracle.tick(0, TITLE_IDLE)
        oracle.tick(START)
        title.wait(lambda: title.phase() == BOOT_START_MENU, "The file menu")
        oracle.tick(0, TITLE_IDLE)
        oracle.tick(B)
        found["file menu"] = title.lead()
        title.wait(lambda: title.phase() == BOOT_PLAY, "The demo")
        oracle.tick(0, TITLE_IDLE)
        oracle.tick(A)
        found["button in the demo"] = title.lead()
        title.wait(lambda: title.phase() == BOOT_PLAY, "The demo")
        title.wait(lambda: title.phase() != BOOT_PLAY, "The demo's end")
        found["demo's end"] = title.lead()
    return found


def main():
    found = leads()
    print(found)
    assert max(found.values()) - min(found.values()) <= SONG_CHANGE, found


if __name__ == "__main__":
    main()
