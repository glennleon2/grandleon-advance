"""Exercise source treasure records and check rendered message alignment."""

import struct
import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS
from checkpoints import SceneFixture, prepare_named_save
from early_scene_test import SceneProbe, prepare_save
from emulator_test import emulator_lock, symbol
from gba_oracle import GbaOracle

CASES = (
    ("Power Glove", "blue-imps", 112, 280, 272, 12, 113, 1, b"Got 1 \x89Power Glove!"),
    ("Athenian Water", "cathedral-dungeon", 130, 600, 704, 21, 129, 1, b"Got 1 Athenian Water!"),
    ("100 gold", "fair", 14, 664, 160, 3, 13, 0, b"Found 100G!"),
)


def main():
    symbols = GAME_SYMBOLS
    boot = symbol(symbols, "g_boot_debug")
    box_width = symbol(symbols, "hud_second_w")
    box_x = symbol(symbols, "hud_second_x")
    with emulator_lock(wait_seconds=60):
        for name, checkpoint, scene, x, y, story, previous, era, wanted in CASES:
            seed, _ = prepare_named_save(checkpoint)
            battery, _ = prepare_save(
                seed,
                SceneFixture(
                    name, scene, x, y, facing=0, story=story, previous_scene=previous, era=era
                ),
            )
            with GbaOracle(GAME) as oracle:
                oracle.load_battery_save(battery)
                probe = SceneProbe(oracle, boot)
                probe.start_menu()
                oracle.tick(1)
                oracle.tick(0, 60)
                oracle.tick(64)
                oracle.tick(0, 2)
                oracle.tick(1)
                oracle.tick(0, 100)
                view = oracle.opening()
                message = oracle.read(view[26], view[27])
                if wanted not in message:
                    raise AssertionError((name, "message", message))
                width = oracle.read(box_width, 1)[0]
                x = struct.unpack("<h", oracle.read(box_x, 2))[0]
                if width >= 192 or abs(x - (240 - width) // 2) > 1:
                    raise AssertionError((name, "compact centered box", width, x))
                print(f"{name}: source item, spacing and compact centered box verified")


if __name__ == "__main__":
    main()
