"""Replay title Extras through normal input using an isolated saved collection fixture."""

import ctypes as C
import hashlib
import json
import struct
import wave
from contextlib import nullcontext
from pathlib import Path
import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from snes_oracle import AUDIO_BATCH
from early_scene_test import SceneProbe, edit_save_body, records
from extras_save import COLLECTION, MUSIC, SYSTEM, prepared_save
from stack_probe import stack_usage

BESTIARY_SONG, BATTLE_2_ROW, SINGING_MOUNTAIN_ROW, BLUE_IMP = 81, 33, 47, 0
L, R = 512, 256
TAB = 148  # CtExtrasState.tab
# The Crimson Shade stands two rows above the last enemy; its idle loop lasts under two seconds.
IDLE_ROWS_UP, IDLE_SAMPLES = 2, 16
MUSIC_AT = SYSTEM + MUSIC[0]


def enemy_picture(o):
    """The Bestiary's picture box in the shown frame (src/render/render_extras.inc)."""
    left, top, right, bottom = 16, 43, 120, 131
    width, _, pitch, raw = o.video
    pixel = 4 if pitch >= width * 4 else 2
    return b"".join(
        raw[y * pitch + left * pixel : y * pitch + right * pixel] for y in range(top, bottom)
    )


def undiscovered_save():
    """One file that has met one enemy and heard one song, but not Battle 2."""
    battery = bytearray(prepared_save(everything=False))
    with edit_save_body(battery) as body:
        body[SYSTEM + COLLECTION[0] + BLUE_IMP // 8] |= 1 << BLUE_IMP % 8
        body[MUSIC_AT] = 1
    return bytes(battery)


def first_viewing(rom, symbols, check, options):
    """The Music Box unlocks Singing Mountain in the file, and the Bestiary Battle 2."""
    with GbaOracle(rom=rom, **options) as o:
        fixture = undiscovered_save()
        o.load_battery_save(fixture)
        probe = SceneProbe(o, symbol(symbols, "g_boot_debug"))
        extras, audio = symbol(symbols, "g_extras"), symbol(symbols, "g_audio_debug")

        def press(key):
            o.tick(key)
            o.tick(0)

        def heard():
            return max(records(o.battery_save()), key=lambda r: r["generation"])["body"][
                SYSTEM + MUSIC[0] :
            ][: MUSIC[1]]

        def tracks(*rows):
            flags = bytearray(MUSIC[1])
            for row in rows:
                flags[row // 8] |= 1 << row % 8
            return bytes(flags)

        def open_extras():
            probe.start_menu()
            for key in (64, 32, 1, 1):
                press(key)
            check(probe.boot()[1] == 9, "Title Extras opens")

        open_extras()
        press(128)
        press(1)
        check(o.read(extras + 12, 1) == b"\x01", "Music Box opens with one song heard")
        check(
            heard() == tracks(0, SINGING_MOUNTAIN_ROW),
            "Opening the Music Box unlocks Singing Mountain alone",
        )
        opened = o.battery_save()
        for _ in range(BATTLE_2_ROW):
            press(128)
        press(1)
        check(
            o.read(extras + 14, 1) == b"\x04",
            "Battle 2 is undiscovered before the Bestiary is viewed",
        )
        check(o.battery_save() == opened, "Browsing the Music Box writes nothing")
        press(2)
        press(128)
        press(128)
        press(1)
        o.tick(0, 30)
        debug = struct.unpack("<24I", o.read(audio, 96))
        check(debug[1] == BESTIARY_SONG and debug[2] & 0xFF, "Battle 2 plays in the title Bestiary")
        check(
            heard() == tracks(0, SINGING_MOUNTAIN_ROW, BATTLE_2_ROW),
            "The file gains Battle 2 and no other track",
        )
        saved = o.battery_save()
        press(2)
        o.tick(0, 4)
        check(
            not struct.unpack("<24I", o.read(audio, 96))[2] & 0xFF,
            "Leaving the title Bestiary returns to silence",
        )
        press(1)
        check(o.battery_save() == saved, "A later viewing writes nothing")
        press(2)
        press(64)
        press(64)
        press(1)
        for _ in range(BATTLE_2_ROW):
            press(128)
        press(1)
        o.tick(0, 4)
        check(o.read(extras + 14, 1) == b"\x01", "Battle 2 now plays in the Music Box")
        o.screenshot(ROOT / "build/previews/extras-battle-2.png")
        check(stack_usage(o)["canary_present"], "The file update stays within the stack")
    with GbaOracle(rom=rom, **options) as o:
        o.load_battery_save(saved)
        probe = SceneProbe(o, symbol(symbols, "g_boot_debug"))
        open_extras()
        row = o.read(extras + 19 + BATTLE_2_ROW // 8, 1)[0]
        check(row >> BATTLE_2_ROW % 8 & 1, "Battle 2 stays unlocked after a restart")


def run(rom=None, symbols=None, isolated=False):
    if isolated and (not rom or not symbols):
        raise ValueError("Isolated replay requires explicit immutable cartridge and symbols")
    rom = Path(rom) if rom else GAME
    symbols = Path(symbols) if symbols else GAME_SYMBOLS
    # Prepared collection state, never a write to a running game or user's file.
    fixture = prepared_save()
    checks = []

    def check(value, label):
        if not value:
            raise AssertionError(label)
        checks.append(label)

    options = dict(
        directory=ROOT / "build/oracle/extras-title" if isolated else ROOT / "build/oracle/gba"
    )
    with nullcontext() if isolated else emulator_lock(wait_seconds=60):
        first_viewing(rom, symbols, check, options)
    with (
        nullcontext() if isolated else emulator_lock(wait_seconds=60),
        GbaOracle(rom=rom, **options) as o,
    ):
        captured = bytearray()
        recording = False

        def capture_audio(data, count):
            if recording:
                captured.extend(C.string_at(data, count * 4))
            return count

        callback = AUDIO_BATCH(capture_audio)
        o.lib.retro_set_audio_sample_batch(callback)
        o.load_battery_save(bytes(fixture))
        probe = SceneProbe(o, symbol(symbols, "g_boot_debug"))
        extras = symbol(symbols, "g_extras")
        audio = symbol(symbols, "g_audio_debug")

        def press(key):
            try:
                o.tick(key)
                o.tick(0)
            except TimeoutError:
                print("Audio debug at stall", struct.unpack("<24I", o.read(audio, 96)), flush=True)
                state = symbol(symbols, "track_storage")
                print("DS state tail", o.read(state + 1060, 28).hex(), flush=True)
                raise

        probe.start_menu()
        press(64)
        press(32)
        check(probe.boot()[15] == 5, "Title Extras is selectable after a saved file")
        press(1)
        check(probe.boot()[15] == 1, "Extras opens occupied-file selection")
        press(1)
        check(probe.boot()[1] == 9, "Save selection opens title Extras modal")
        o.screenshot(ROOT / "build/previews/extras-home.png")
        press(128)
        press(1)
        # Stable layout prefix: revision u32, cursor/scroll/slot/playing u16, page u8.
        check(o.read(extras + 12, 1) == b"\x01", "Music Box page opens")
        press(1)
        o.tick(0, 4)
        check(struct.unpack("<H", o.read(extras + 10, 2))[0] == 0, "First source track starts")
        o.screenshot(ROOT / "build/previews/extras-music-box.png")
        press(1)
        check(o.read(extras + 10, 2) == b"\xff\xff", "A stops the playing track")
        for _ in range(8):
            press(256)
        press(128)
        for row, song in [(65, 93), (66, 94), (67, 95), (68, 92)]:
            captured.clear()
            recording = True
            press(1)
            o.run(240)
            recording = False
            o.run(3360)
            debug = struct.unpack("<24I", o.read(audio, 96))
            check(
                debug[1] == song and debug[6] == 0 and debug[19] > 0,
                f"DS track {song} plays native notes without faults",
            )
            check(any(captured), f"DS track {song} outputs PCM")
            check(
                debug[5] < 280896,
                f"DS track {song} audio completes within a VBlank ({debug[4]} cycles, peak {debug[5]}, voices {debug[7]})",
            )
            with wave.open(str(ROOT / f"build/previews/ds-track-{song}.wav"), "wb") as output:
                output.setnchannels(2)
                output.setsampwidth(2)
                output.setframerate(32768)
                output.writeframes(captured)
            o.screenshot(ROOT / f"build/previews/extras-ds-track-{song}.png")
            if row < 68:
                press(128)
        press(2)
        press(128)
        press(128)
        press(1)
        press(64)
        press(1)
        check(o.read(extras + 12, 1) == b"\x04", "Bestiary details open")
        o.screenshot(ROOT / "build/previews/extras-bestiary-details.png")
        press(R)
        check(o.read(extras + TAB, 1) == b"\x01", "R turns to the next tab")
        press(L)
        press(L)
        check(o.read(extras + TAB, 1) == b"\x02", "L wraps to the last tab")
        press(2)
        for _ in range(IDLE_ROWS_UP):
            press(64)
        press(1)
        o.tick(0, 2)
        poses = set()
        for _ in range(IDLE_SAMPLES):
            o.tick(0, 8)
            poses.add(enemy_picture(o))
        o.screenshot(ROOT / "build/previews/extras-bestiary-idle.png")
        check(len(poses) > 1, "An enemy moves on its page")
        row = o.read(extras + 4, 2)
        press(64)
        check(
            o.read(extras + 4, 2) != row and o.read(extras + 12, 1) == b"\x04",
            "Up opens the enemy before",
        )
        press(128)
        check(
            o.read(extras + 4, 2) == row and o.read(extras + 12, 1) == b"\x04",
            "Down returns to the enemy after",
        )
        press(2)
        press(2)
        press(128)
        press(1)
        press(1)
        check(o.read(extras + 12, 1) == b"\x04", "Item Encyclopedia details open")
        o.screenshot(ROOT / "build/previews/extras-item-details.png")
        press(2)
        press(2)
        press(128)
        press(1)
        press(64)
        press(1)
        check(o.read(extras + 12, 1) == b"\x04", "DS extra ending guide opens")
        o.screenshot(ROOT / "build/previews/extras-ending-13.png")
        press(2)
        press(2)
        # Ending Log returns to home row5; Dojo is row2.
        press(64)
        press(64)
        press(64)
        press(1)
        o.screenshot(ROOT / "build/previews/extras-dojo-list.png")
        press(R)
        check(o.read(extras + 4, 2) == b"\x38\x00", "R turns the Dojo to its dual techs")
        press(L)
        check(o.read(extras + 4, 2) == b"\x00\x00", "L returns to its single techs")
        press(1)
        check(o.read(extras + 12, 1) == b"\x04", "Learned Dojo tech details open")
        o.screenshot(ROOT / "build/previews/extras-dojo-details.png")
        press(2)
        press(2)
        # Home row2 -> row6 Treasure Atlas.
        for _ in range(4):
            press(128)
        press(1)
        check(o.read(extras + 12, 1) == b"\x03", "Treasure Atlas era list opens")
        o.screenshot(ROOT / "build/previews/extras-atlas-eras.png")
        press(1)
        check(o.read(extras + 12, 1) == b"\x05", "Unlocked era field-map list opens")
        press(128)  # The second Reptite Lair room holds three treasures.
        press(1)
        check(o.read(extras + 12, 1) == b"\x06", "Source map and treasure markers open")
        o.screenshot(ROOT / "build/previews/extras-atlas-map.png")
        press(R)
        check(o.read(extras + 12, 1) == b"\x06", "Treasure selection stays in Atlas map")
        check(o.read(extras + 122, 2) == b"\x01\x00", "Atlas advances to the next source treasure")
        o.screenshot(ROOT / "build/previews/extras-atlas-next-treasure.png")
        press(2)
        press(2)
        press(2)
        press(2)
        check(probe.boot()[1] == 7 and probe.boot()[15] == 5, "B returns to title Extras button")
        check(
            o.battery_save() == bytes(fixture),
            "Previewing collections does not write the selected save",
        )
        stack = stack_usage(o)
        check(
            stack["canary_present"],
            "Title Extras stays within its reserved application/audio stack",
        )
    result = dict(
        checks=checks,
        passed=True,
        fixture="Prepared saved collection; controller input only after boot",
        rom=str(rom.resolve()),
        rom_sha256=hashlib.sha256(rom.read_bytes()).hexdigest(),
        stack_usage=stack,
    )
    (ROOT / "build/re/extras-menu-verified.json").write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path)
    parser.add_argument("--symbols", type=Path)
    parser.add_argument("--isolated", action="store_true")
    args = parser.parse_args()
    run(args.rom, args.symbols, args.isolated)
