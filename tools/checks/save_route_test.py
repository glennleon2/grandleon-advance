"""Power-cycle the native cartridge and Continue using its actual FRAM save.

Only controller buttons drive the game. Between independent emulator instances
the libretro battery-save API mounts cartridge save RAM, as a frontend would.
The one value written is the save point's flag, which lets the menu's Save open
in a room; no coordinates, story progress or event PCs are written.
"""

from __future__ import annotations
import hashlib
import json
import struct

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS, TITLE
from early_scene_test import stand_on_save_point
from emulator_test import ROOT, emulator_lock, skip_startup, symbol
from gba_oracle import GbaOracle


SAVED_WORLD_SONG = 0x29AE  # src/core/story_state.h


def stored_sheets(memory):
    """$7E:2600 on without the totals at +36..+40 of the seven character sheets.

    A new game leaves those blank, and loading a file works them out. The held field song
    at $29AE is left out too: a load sets it to the room's own song (C0/1B53).
    """
    sheets = bytearray(memory)
    sheets[SAVED_WORLD_SONG - 0x2600] = 0
    for start in range(0x36, 7 * 0x50, 0x50):
        sheets[start : start + 11] = bytes(11)
    return bytes(sheets)


def run():
    checks = []

    def check(value, message):
        if not value:
            raise AssertionError(message)
        checks.append(message)

    with emulator_lock(wait_seconds=60):
        boot_address = symbol(GAME_SYMBOLS, "g_boot_debug")

        def boot(o):
            return struct.unpack("<16I", o.read(boot_address, 64))

        def initialized(o):
            for _ in range(128):
                try:
                    o.state()
                    return
                except RuntimeError:
                    o._run_one()
            raise AssertionError("Cartridge did not initialize")

        def start_menu(o):
            initialized(o)
            for _ in range(180):
                if boot(o)[1] == 7:
                    o.tick(0)
                    return
                # One held press leaves the title without re-pressing Start
                # after its transition, where Start confirms Continue.
                o.tick(8, 8)
            raise AssertionError("Title did not reach the start menu")

        def save_file(o, slot):
            stand_on_save_point(o)
            o.tick(8)
            o.tick(0)
            o.tick(1)
            o.tick(0)
            for _ in range(3):
                if o.opening()[20] == slot:
                    break
                o.tick(128)
                o.tick(0)
            check(o.opening()[20] == slot, "The save selector reaches file%d" % (slot + 1))
            o.tick(1)
            o.tick(0)
            o.screenshot(ROOT / "build/previews" / ("emulator-save-file%d.png" % (slot + 1)))
            o.tick(2)
            o.tick(0)
            o.tick(2)
            o.tick(0)

        with GbaOracle() as o:
            initialized(o)
            skip_startup(o, TITLE)
            for _ in range(200):
                state = o.state()
                opening = o.opening(state)
                if state[25] == 2 and opening[2] == 3 and not state[28] & 257:
                    break
                o.pulse(1, 16)
            else:
                raise AssertionError("Opening did not reach the awake bedroom")
            o.tick(0, 16)
            before, opening = o.state(), o.opening()
            vm = opening[31]
            persistent = o.read(vm + 0x2600, 0x680)
            stand_on_save_point(o)
            o.tick(8)
            o.tick(0)
            o.tick(1)
            o.tick(0)
            o.tick(1)
            o.tick(0)  # Select empty file1 in the save-file menu.
            check(boot(o)[14] == 1, "A in the field menu commits a valid FRAM save")
            o.screenshot(ROOT / "build/previews/emulator-progress-saved.png")
            battery = o.battery_save()
            check(len(battery) == 32768, "The cartridge uses the 32 KiB FRAM-compatible save bus")
            o.tick(2)
            o.tick(0)
            o.tick(2)
            o.tick(16, 8)
            check(o.state()[6:8] != before[6:8], "Movement after saving changes live position")
            second = o.state()[6:8]
            save_file(o, 1)
            o.tick(128, 4)
            o.tick(0)
            third = o.state()[6:8]
            save_file(o, 2)
            check(
                boot(o)[14] == 7,
                "Three independent FRAM files can be saved through ordinary controls",
            )
            battery = o.battery_save()
            fixture = ROOT / "build/test-fixtures/three-files.fram"
            fixture.parent.mkdir(parents=True, exist_ok=True)
            fixture.write_bytes(battery)
            rom_hash = o.system["rom_sha256"]

        with GbaOracle() as o:
            o.load_battery_save(battery)
            start_menu(o)
            check(boot(o)[14:16] == (7, 1), "A cold boot detects all three files and selects file1")
            o.screenshot(ROOT / "build/previews/emulator-continue-select.png")
            o.tick(1)
            o.tick(0, 16)
            after, restored = o.state(), o.opening()
            check(boot(o)[1] == 5 and after[25] == before[25], "Continue restores the saved scene")
            check(after[6:8] == before[6:8], "Continue restores the saved position")
            check(
                restored[2] == opening[2] and restored[7] == opening[7],
                "Story and gold survive a power cycle",
            )
            check(
                stored_sheets(o.read(restored[31] + 0x2600, 0x680)) == stored_sheets(persistent),
                "Character sheets, inventory, party and configuration survive a power cycle",
            )
            check(
                not after[26] and not after[28] & 257,
                "Restored original events release field control without a fault",
            )
            o.screenshot(ROOT / "build/previews/emulator-continued-bedroom.png")

        # Damage file1's only committed bank. The other two files remain
        # independent and the bad file cannot send invalid state into the VM.
        damaged = bytearray(battery)
        damaged[24 + 100] ^= 1
        with GbaOracle() as o:
            o.load_battery_save(bytes(damaged))
            start_menu(o)
            check(boot(o)[14:16] == (6, 2), "Checksum failure disables only the damaged file")
            o.tick(64)
            o.tick(0)
            check(
                boot(o)[1] == 7 and boot(o)[15] == 0,
                "Up skips the damaged file1 and settles on New Game, as on the SNES",
            )
            o.tick(128)
            o.tick(0)
            o.tick(1)
            o.tick(0, 16)
            check(
                boot(o)[1] == 5 and o.state()[6:8] == second,
                "File2 continues independently after file1 corruption",
            )

        with GbaOracle() as o:
            o.load_battery_save(battery)
            start_menu(o)
            o.tick(128)
            o.tick(0)
            o.tick(128)
            o.tick(0)
            o.tick(1)
            o.tick(0, 16)
            check(
                boot(o)[1] == 5 and o.state()[6:8] == third, "File3 restores its own saved position"
            )

        # Work on a separate mounted copy. Keep the original three-file image
        # intact for the corruption checks above and other scene fixtures.
        def generations(image, slot):
            result = []
            for bank in range(2):
                offset = slot * 10240 + bank * 5120
                if image[offset : offset + 4] == b"CTAS" and image[offset + 20] == 0xA5:
                    result.append(struct.unpack_from("<I", image, offset + 8)[0])
            return result

        original_generation = max(generations(battery, 0))
        with GbaOracle() as o:
            o.load_battery_save(battery)
            start_menu(o)
            o.tick(1)
            o.tick(0, 16)
            o.tick(16, 4)
            o.tick(0)
            overwrite_position = o.state()[6:8]
            check(
                overwrite_position != before[6:8],
                "The overwrite test moves file1 to a different live position",
            )
            o.tick(8)
            o.tick(0)
            o.tick(1)
            o.tick(0)
            check(o.opening()[20] == 0, "Continue file1 opens its occupied save-file row")
            o.tick(1)
            o.tick(0)
            check(
                o.battery_save() == battery,
                "A on an occupied file waits for overwrite confirmation without committing",
            )
            o.screenshot(ROOT / "build/previews/emulator-save-overwrite-prompt.png")
            o.tick(2)
            o.tick(0)
            check(
                o.battery_save() == battery and o.opening()[20] == 0,
                "B cancels overwrite without changing any of the three files",
            )
            o.screenshot(ROOT / "build/previews/emulator-save-overwrite-cancel.png")
            o.tick(1)
            o.tick(0)
            check(
                o.battery_save() == battery,
                "A after cancellation opens a fresh confirmation without committing",
            )
            o.tick(1)
            o.tick(0)
            overwritten = o.battery_save()
            check(
                max(generations(overwritten, 0)) == original_generation + 1,
                "A confirming overwrite commits the next file1 journal generation",
            )
            check(
                overwritten[10240:] == battery[10240:],
                "Overwriting file1 preserves files2 and3 and the completion journal",
            )
            o.screenshot(ROOT / "build/previews/emulator-save-overwrite-confirmed.png")

        with GbaOracle() as o:
            o.load_battery_save(overwritten)
            start_menu(o)
            o.tick(1)
            o.tick(0, 16)
            check(
                boot(o)[1] == 5 and o.state()[6:8] == overwrite_position,
                "A cold boot continues the newly overwritten file1 position",
            )

        report = dict(
            checks=checks,
            rom_sha256=rom_hash,
            battery_sha256=hashlib.sha256(battery).hexdigest(),
            saved_scene=before[25],
            saved_positions=[before[6:8], second, third],
            overwritten_battery_sha256=hashlib.sha256(overwritten).hexdigest(),
            overwritten_position=overwrite_position,
            overwritten_generation=max(generations(overwritten, 0)),
            video_source="actual mGBA video callback",
            input="ordinary buttons; FRAM image mounted through the libretro battery-save API between cold boots",
        )
        (ROOT / "build/save-route-test-report.json").write_text(json.dumps(report, indent=2) + "\n")
        print(json.dumps(report, indent=2))
        return report


if __name__ == "__main__":
    run()
