"""Battle music on the real cartridge: the original C0:1BAB / CD:3E44 / C0:1BE6 flow.

Loads the developer checkpoint `gato` (Millennial Fair, Leene Square's song) through the
Start+Select menu with ordinary controller input, then follows the audio
mailbox while the battle runs: the battle song $45 must replace the field song
with command $14 (saving it), the battle pause must hold the music, and after
the win, by attacking with A, the saved field song must resume rather than
restart. Reads RAM only.
"""

from __future__ import annotations

import json
import struct

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from checkpoints import load_catalog
from emulator_test import emulator_lock, symbol
from gba_oracle import GbaOracle

A, B, SELECT, START, RIGHT, LEFT, UP, DOWN, R, L = (1 << i for i in range(10))
READY, FAILED = 2, 3
BATTLE_OFF, BATTLE_VICTORY = 0, 3
NAME = "gato"


def run() -> dict:
    catalog = load_catalog()
    index = next(i for i, entry in enumerate(catalog) if entry["id"] == NAME)
    sym = GAME_SYMBOLS
    checks, timeline = [], []

    def check(condition, label):
        if not condition:
            raise AssertionError(label)
        checks.append(label)

    with emulator_lock(wait_seconds=3600):
        ui_at, battle_at = symbol(sym, "g_developer_debug"), symbol(sym, "g_battle_debug")
        audio_at, saved_at = symbol(sym, "g_audio_debug"), symbol(sym, "saved")
        with GbaOracle() as o:
            o.load_battery_save(bytes((i * 37 + 11) & 255 for i in range(32768)))
            for _ in range(128):
                try:
                    o.state()
                    break
                except RuntimeError:
                    o.run(1)

            def ui():
                return struct.unpack("<8I", o.read(ui_at, 32))

            def battle():
                return struct.unpack("<32I", o.read(battle_at, 128))

            def song():
                return struct.unpack("<2I", o.read(audio_at, 8))[1]

            def saved():
                return o.read(saved_at, 1)[0]

            o.tick(START | SELECT)
            for _ in range(100):
                if ui()[1] == 1:
                    break
                o.tick(0)
            for _ in range(len(catalog) + 1):
                if ui()[2] == index:
                    break
                o.tick(DOWN if ui()[2] < index else UP)
            o.tick(A)
            for _ in range(int(catalog[index].get("timeout", 1000)) + 100):
                if not ui()[1] and ui()[4] == READY:
                    break
                if ui()[4] == FAILED:
                    raise AssertionError("checkpoint failed to load")
                o.tick(0)
            else:
                raise AssertionError("checkpoint never became ready")
            for frame in range(600):
                if battle()[1] != BATTLE_OFF:
                    break
                o.tick(0)
            o.tick(0, 30)
            field = saved()
            timeline.append(dict(event="battle", song=song(), saved=field))
            check(song() == 0x45, "C0:1BAB: the battle plays $45")
            check(
                field != 0xFF, f"command $14 saved the field song for the exit (saved {field:#x})"
            )
            o.tick(START)
            o.tick(0, 20)
            check(battle()[27] == 1, "Start pauses the battle")
            o.tick(START)
            o.tick(0, 20)
            check(battle()[27] == 0, "Start resumes the battle")
            for frame in range(20000):
                phase = battle()[1]
                if phase == BATTLE_OFF:
                    break
                o.tick(A if frame % 8 < 2 else 0)
            else:
                raise AssertionError(f"battle did not end: {battle()[:12]}")
            o.tick(0, 30)
            timeline.append(dict(event="field", song=song(), saved=saved()))
            check(
                song() == field, f"C0:1BE6: the field song is back (song {song()}, field {field})"
            )
            check(saved() == 0xFF, "the field song was resumed from its saved state, not restarted")
    return dict(checks=checks, timeline=timeline)


if __name__ == "__main__":
    print(json.dumps(run(), indent=1))
