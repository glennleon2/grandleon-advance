"""The attract demo's rooms keep to their song on every way into the demo.

From a cold start and after leaving the file menu, each room must be entered no later
than its place in src/core/attract_cues.c allows, and the picture must be gone when the
song fades out. A button pressed while the demo waits on black must still leave it.
"""

from __future__ import annotations

import re
import struct
from concurrent.futures import ProcessPoolExecutor

import toolpath  # noqa: F401
from attract_native_route import world_offsets
from cartridge import GAME, GAME_SYMBOLS
from emulator_test import ROOT, symbol
from gba_oracle import GbaOracle

A, B, START = 1, 2, 8
BOOT_TITLE, BOOT_PLAY, BOOT_START_MENU = 2, 5, 7
DEMO_SONG = 0x18
LONGEST_WAIT = 4000
LONGEST_DEMO = 9500
LATEST_ENTRY = 8  # refreshes a room may load after its place in the song
SILENCE = 282  # refreshes from the last room's entry to the song's end
SILENCE_RANGE = 20


def cues():
    source = (ROOT / "src/core/attract_cues.c").read_text()
    found = re.findall(r"\{(\d+), (\d+), ATTRACT_CUE_ROOM\}", source)
    return [(int(scene), int(refresh)) for scene, refresh in found]


class Demo:
    def __init__(self, oracle, from_menu):
        self.oracle = oracle
        self.boot = symbol(GAME_SYMBOLS, "g_boot_debug")
        self.audio = symbol(GAME_SYMBOLS, "g_audio_debug")
        self.scene_at = symbol(GAME_SYMBOLS, "g_world") + world_offsets()[1]
        oracle.run(300)
        oracle.run(3, A)  # past the health warning
        self.wait(BOOT_TITLE)
        if from_menu:
            oracle.run(200)
            oracle.run(3, START)
            self.wait(BOOT_START_MENU)
            oracle.run(60)
            oracle.run(3, B)
            self.wait(BOOT_TITLE)
        self.wait(BOOT_PLAY)

    def phase(self):
        return struct.unpack("<I", self.oracle.read(self.boot + 4, 4))[0]

    def scene(self):
        return struct.unpack("<H", self.oracle.read(self.scene_at, 2))[0]

    def song_plays(self):
        song, playing = struct.unpack("<2I", self.oracle.read(self.audio + 4, 8))
        return song & 0xFF == DEMO_SONG and playing & 1 != 0

    def wait(self, phase):
        for _ in range(LONGEST_WAIT):
            if self.phase() == phase:
                return
            self.oracle.run(1)
        raise AssertionError(f"Boot phase {phase} never came")


def play(from_menu):
    """The refresh each room was entered at, and the one the song ended at."""
    entries, heard, ended = [], False, None
    with GbaOracle(rom=GAME) as oracle:
        demo = Demo(oracle, from_menu)
        for refresh in range(LONGEST_DEMO):
            if demo.phase() == BOOT_PLAY:
                scene = demo.scene()
                if not entries or entries[-1][0] != scene:
                    entries.append((scene, refresh))
            plays = demo.song_plays()
            if heard and not plays:
                ended = refresh
                break
            heard |= plays
            oracle.run(1)
    return entries, ended


def leaves_while_waiting(refresh):
    """Press a button at a refresh of the demo; the title must come back."""
    with GbaOracle(rom=GAME) as oracle:
        demo = Demo(oracle, False)
        oracle.run(refresh)
        oracle.run(3, A)
        demo.wait(BOOT_TITLE)
        return demo.phase() == BOOT_TITLE


def main():
    places = cues()
    with ProcessPoolExecutor(3) as pool:
        cold, menu = pool.submit(play, False), pool.submit(play, True)
        left = pool.submit(leaves_while_waiting, places[2][1] - 10)
        runs = {"cold start": cold.result(), "file menu": menu.result()}
        assert left.result(), "A button leaves the demo while it waits"
    for name, (entries, ended) in runs.items():
        at = 0
        for scene, place in places:
            while at < len(entries) and entries[at][0] != scene:
                at += 1
            assert at < len(entries), f"{name}: room {scene} never came"
            late = entries[at][1] - place
            assert late <= LATEST_ENTRY, f"{name}: room {scene} is {late} refreshes late"
        assert ended is not None, f"{name}: the song never ended"
        tail = ended - places[-1][1]
        print(name, "song ends", tail, "refreshes after the last room")
        assert abs(tail - SILENCE) <= SILENCE_RANGE, (name, tail)
    assert [e[0] for e in runs["cold start"][0]] == [e[0] for e in runs["file menu"][0]]


if __name__ == "__main__":
    main()
