"""Find which rate copies of the instrument samples the game ever plays.

Every sample is stored at full, half, quarter and eighth rate, and a key-on
picks the copy by its pitch (voice_key_on in src/audio/audio.c). This plays
every song, from both track tables and with every condition value it tests, and
every sound effect of both sets, at the lowest and highest effect pitch; the
rates between two that a voice plays count as played, for the pitches between.
It writes the copies to data/music-sample-copies.json, and tools/extract_music.py
leaves the others out.
"""

from __future__ import annotations

import argparse
import json
import struct
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS, ROOT
from emulator_test import symbol
from extract_music import SEQUENCES, flat, r16, r24
from gba_oracle import GbaOracle
from roms import snes_rom

OUT = ROOT / "data/music-sample-copies.json"
WORK = ROOT / "build/oracle/sample-copies"
VOICES, COPIES = 72, 4
SONGS, EFFECTS = 83, 256
MIXER_VOICES, VOICE_BYTES, ZONE_AT, ZONE_BYTES = 8, 52, 28, 12
ZONE_WAVE_AT = 0
SONG_FRAMES, EFFECT_FRAMES, STOP_FRAMES = 6 * 3600, 300, 20
RETURN_ZERO = bytes.fromhex("00207047")  # movs r0, #0; bx lr
PLAY, PLAY_SECOND = 0x10, 0x11
EFFECT, EFFECT_SET, CONDITION, EFFECT_PITCH, STOP_EFFECTS = 0x18, 0x70, 0x88, 0x89, 0xF2
SONG_WORD, COMMAND_WORD = 13, 22


class SoundTest:
    """The cartridge held on its first page, playing what the debug mailbox asks for."""

    def __init__(self, oracle: GbaOracle) -> None:
        self.oracle = oracle
        self.mailbox = symbol(GAME_SYMBOLS, "g_audio_debug")
        self.voices = symbol(GAME_SYMBOLS, "voices")
        self.zones = symbol(GAME_SYMBOLS, "ct_music_zones")
        self.played = [set() for _ in range(VOICES)]
        self.run(200)

    def word(self, index: int, value: int) -> None:
        self.oracle.write(self.mailbox + 4 * index, struct.pack("<I", value))
        self.run(2)

    def command(self, command: int, first: int, second: int = 0) -> None:
        self.word(COMMAND_WORD, 0xEF << 24 | command << 16 | second << 8 | first)

    def run(self, frames: int) -> None:
        for _ in range(frames):
            self.oracle._run_one()
            state = self.oracle.read(self.voices, MIXER_VOICES * VOICE_BYTES)
            for voice in range(MIXER_VOICES):
                (zone,) = struct.unpack_from("<I", state, voice * VOICE_BYTES + ZONE_AT)
                copy, instrument = divmod((zone - self.zones) // ZONE_BYTES, VOICES)
                if 0 <= copy < COPIES:
                    self.played[instrument].add(copy)


def held_cartridge() -> Path:
    """The game's cartridge with a first page that never ends."""
    rom = bytearray(GAME.read_bytes())
    at = (symbol(GAME_SYMBOLS, "ct_health_warning_tick") & ~1) - 0x08000000
    rom[at : at + len(RETURN_ZERO)] = RETURN_ZERO
    WORK.mkdir(parents=True, exist_ok=True)
    path = WORK / "held.gba"
    path.write_bytes(rom)
    return path


def conditions(song: int) -> list[int]:
    """0, and every value that a condition ($FA) in the song's bytes could compare with."""
    pointer = SEQUENCES + 3 * song
    rom = snes_rom().read_bytes()
    start = flat(r24(rom, pointer))
    data = rom[start + 2 : start + 2 + r16(rom, start)]
    return sorted({0} | {value & 15 for test, value in zip(data, data[1:]) if test == 0xFA})


def play_song(test: SoundTest, song: int) -> None:
    for table in (PLAY, PLAY_SECOND):
        for condition in conditions(song) if table == PLAY else (0,):
            test.word(SONG_WORD, song + 1)
            if table == PLAY_SECOND:
                test.command(0xF1, 0)
                test.command(PLAY_SECOND, song)
            test.command(CONDITION, condition)
            test.run(SONG_FRAMES if condition == 0 else SONG_FRAMES // 2)


def play_effects(test: SoundTest, effect_set: int, first: int, last: int) -> None:
    test.word(SONG_WORD, 1)
    test.command(EFFECT_SET, effect_set)
    for pitch in (0, 255):
        test.command(EFFECT_PITCH, pitch)
        for effect in range(first, last):
            test.command(EFFECT, effect, 0x80)
            test.run(EFFECT_FRAMES)
            test.command(STOP_EFFECTS, 0)
            test.run(STOP_FRAMES)


def finest_stored() -> list[int]:
    """The level of each voice's first zone entry in the cartridge under test.

    Voices of one wave share its stored copies, which start at the finest level
    that any of them plays."""
    kept = json.loads(OUT.read_text())["copies"]
    rom = GAME.read_bytes()
    zones = symbol(GAME_SYMBOLS, "ct_music_zones") - 0x08000000
    waves = [r16(rom, zones + voice * ZONE_BYTES + ZONE_WAVE_AT) for voice in range(VOICES)]
    finest = {}
    for wave, levels in zip(waves, kept):
        finest[wave] = min([finest.get(wave, COPIES), *(levels or [0])])
    return [finest[wave] for wave in waves]


def with_between(copies: set[int]) -> list[int]:
    return list(range(min(copies), max(copies) + 1)) if copies else []


def job(work: tuple[Path, str, tuple[int, ...]]) -> list[set[int]]:
    rom, kind, arguments = work
    with GbaOracle(rom=rom, directory=WORK / f"{kind}-{'-'.join(map(str, arguments))}") as oracle:
        test = SoundTest(oracle)
        (play_song if kind == "song" else play_effects)(test, *arguments)
        return test.played


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--jobs", type=int, default=8)
    parser.add_argument("--check", action="store_true", help="compare with the data file instead")
    a = parser.parse_args()
    rom = held_cartridge()
    work = [(rom, "song", (song,)) for song in range(SONGS)]
    work += [(rom, "effects", (s, at, at + 32)) for s in (0, 1) for at in range(0, EFFECTS, 32)]
    with ProcessPoolExecutor(a.jobs) as pool:
        results = list(pool.map(job, work))
    played = []
    for first, found in zip(finest_stored(), zip(*results)):
        levels = {min(first + entry, COPIES - 1) for entry in set().union(*found)}
        played.append(with_between(levels))
    if a.check:
        kept = json.loads(OUT.read_text())["copies"]
        missing = [voice for voice in range(VOICES) if set(played[voice]) - set(kept[voice])]
        if missing:
            raise SystemExit(f"Voices that play a copy that is not stored: {missing}")
        print("Every copy the game plays is stored")
        return
    OUT.write_text(json.dumps(dict(copies=played)) + "\n")
    print(played)


if __name__ == "__main__":
    main()
