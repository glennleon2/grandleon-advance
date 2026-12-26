"""One original Cathedral treasure through actual developer UI and controls.

The tested cartridge supplies its own checkpoint table. After an empty battery
is mounted before boot, only ordinary controller buttons prepare or change
game state. The original USA ROM supplies the chest identity independently.
"""

from __future__ import annotations

import hashlib
import json
import struct

import toolpath  # noqa: F401
from cathedral_dungeon_route_test import QuestRunner
from debug_menu_route_test import compiled_catalog
from early_scene_test import records
from emulator_test import ROOT, emulator_lock, symbol
from extract_assets import read_rom
from gba_oracle import GbaOracle

A, B, SELECT, START, RIGHT, LEFT, UP, DOWN = (1 << i for i in range(8))
OUTPUT = ROOT / "build/cathedral-treasure-test-report.json"


class TreasureRunner(QuestRunner):
    def capture(self, label):
        # Automatic battle captures also belong to this smoke test; never
        # overwrite the full-rescue replay's similarly numbered screenshots.
        return super().capture("treasure-smoke-" + label.removeprefix("treasure-"))


def visible_chest(q, label):
    # Followers can cover the chest lid when standing directly below it.
    # Ordinary movement to its right leaves the target tile visible.
    q.nav.goto(680, 704, tolerance=2)
    q.settle()
    q.capture(label)


def source_chest():
    rom = read_rom()

    def word(at):
        return int.from_bytes(rom[at : at + 2], "little")

    base = word(0x35F000)
    for offset in range(word(0x35F000 + 130 * 2), word(0x35F000 + 131 * 2), 4):
        tile, payload = word(0x350000 + offset), word(0x350000 + offset + 2)
        if (tile & 255, tile >> 8) == (37, 42):
            return dict(
                scene=130,
                x=37,
                y=42,
                payload=payload,
                flag_index=(offset - base) // 4,
                table_offset=hex(0x350000 + offset),
                rom_sha256=hashlib.sha256(rom).hexdigest(),
            )
    raise AssertionError("The original scene130 Revive treasure record is missing")


def debug_entry(q):
    raw, identity = compiled_catalog()
    rows = raw["checkpoints"]
    index = next(i for i, row in enumerate(rows) if row["id"] == "cathedral-dungeon")
    row = rows[index]
    address = symbol(q.symbols, "g_developer_debug")

    def ui():
        return struct.unpack("<8I", q.o.read(address, 32))

    q.probe.initialize()
    q.press(START | SELECT)
    if not ui()[1]:
        raise AssertionError("Ordinary Start+Select did not open checkpoints")
    for _ in range(len(rows) + 1):
        current = ui()[2]
        if current == index:
            break
        q.press(DOWN if current < index else UP)
    else:
        raise AssertionError("D-pad did not select the compiled Cathedral dungeon checkpoint")
    q.press(A)
    for _ in range(row["timeout"] + 100):
        state = q.probe.clean()
        menu = ui()
        if menu[4] == 3:
            raise AssertionError("Compiled dungeon checkpoint reported failure")
        if not menu[1] and menu[4] == 2:
            if state[25] != 130:
                raise AssertionError("Dungeon checkpoint did not enter original scene130")
            q.settle()
            return dict(index=index, record=row, compiled=identity)
        q.o.tick(0)
    raise AssertionError("Dungeon checkpoint did not become ready")


def quantity(q, item):
    bag = q.o.read(q.o.opening()[31] + 0x2400, 512)
    return sum(count for ident, count in zip(bag[:256], bag[256:]) if ident == item)


def flag(q, chest):
    index = chest["flag_index"]
    return q.o.read(q.o.opening()[31] + 0x4000 + 1 + (index >> 3), 1)[0] & (1 << (index & 7))


def approach(q, chest):
    q.nav.goto(chest["x"] * 16 + 8, (chest["y"] + 2) * 16, tolerance=2)
    q.press(UP)
    q.settle()


def open_chest(q, chest, empty):
    before = quantity(q, chest["payload"])
    q.press(A)
    for _ in range(40):
        if q.probe.clean()[28] & 256:
            break
        q.o.tick(0)
    else:
        raise AssertionError("Ordinary A did not open the source treasure message")
    message = q.probe.dialogue()
    expected = "Empty!" if empty else "Got 1"
    if expected not in message:
        raise AssertionError(f"Unexpected source treasure message: {message!r}")
    after = quantity(q, chest["payload"])
    if after != before + (0 if empty else 1):
        raise AssertionError("Treasure quantity changed by the wrong amount")
    if not flag(q, chest):
        raise AssertionError("Source treasure opened-bit was not set")
    return dict(message=message, before=before, after=after, opened_bit=flag(q, chest))


def cross(q, key, destination, limit=80):
    start = q.o.state()[25]
    for _ in range(limit):
        if q.o.state()[25] != start:
            if q.o.state()[25] != destination:
                raise AssertionError("Original room exit reached an unexpected scene")
            q.settle()
            return
        if not q.interrupt():
            q.o.tick(key)
    raise AssertionError("Ordinary movement did not cross the original room exit")


def run():
    chest = source_chest()
    if (chest["payload"], chest["flag_index"]) != (199, 35):
        raise AssertionError("The original expected Revive item/global bit identity changed")
    report = dict(
        passed=False,
        source_chest=chest,
        scope="One actual compiled dungeon checkpoint and original treasure; isolated controller integration, not earned story travel",
        writes="Empty battery mounted before boot; all later preparation and changes use actual controller UI; live reads only",
    )
    with emulator_lock(wait_seconds=240):
        with GbaOracle() as o:
            o.load_battery_save(bytes([255]) * 32768)
            q = TreasureRunner(o)
            try:
                report["checkpoint"] = debug_entry(q)
                report["identity"] = o.system
                if flag(q, chest):
                    raise AssertionError("Fresh compiled checkpoint unexpectedly opens this chest")
                visible_chest(q, "treasure-closed")
                approach(q, chest)
                report["first_award"] = open_chest(q, chest, False)
                q.capture("treasure-award")
                q.settle()
                visible_chest(q, "treasure-open")
                approach(q, chest)
                report["repeat"] = open_chest(q, chest, True)
                q.settle()
                # Leave through130's original south door and re-enter through
                # the sanctuary's hidden passage, preserving all live state.
                q.nav.goto(864, 720, tolerance=3)
                cross(q, DOWN, 129)
                q.nav.goto(208, 144, tolerance=3)
                cross(q, UP, 130)
                visible_chest(q, "treasure-room-reentry")
                approach(q, chest)
                report["room_reentry"] = open_chest(q, chest, True)
                q.settle()
                path = q.save("treasure-open")
                saved = path.read_bytes()
                latest = max(records(saved), key=lambda r: r["generation"])
                index = chest["flag_index"]
                saved_global = latest["body"][32 + 1 + (index >> 3)]
                if not saved_global & (1 << (index & 7)):
                    raise AssertionError("Committed FRAM lost the source treasure flag")
                report["earned_save"] = dict(
                    path=str(path),
                    sha256=hashlib.sha256(saved).hexdigest(),
                    generation=latest["generation"],
                )
            except Exception as error:
                report["error"] = str(error)
                q.capture("treasure-failure")
                raise
            finally:
                report.update(
                    identity=o.system,
                    final=o.status(),
                    checkpoints=q.checkpoints,
                    navigation=q.nav.trace,
                )
                OUTPUT.write_text(json.dumps(report, indent=2) + "\n")
        with GbaOracle() as o:
            o.load_battery_save(saved)
            q = TreasureRunner(o)
            try:
                q.probe.start_menu()
                q.press(A)
                q.settle()
                if o.state()[25] != 130 or not flag(q, chest):
                    raise AssertionError("Cold Continue lost the earned scene/chest state")
                visible_chest(q, "treasure-cold-continue")
                approach(q, chest)
                report["cold_reload"] = open_chest(q, chest, True)
                q.settle()
                if report["cold_reload"]["after"] != report["first_award"]["after"]:
                    raise AssertionError(
                        "Room/repeat/save/cold Continue changed the earned Revive quantity"
                    )
                report["passed"] = True
            except Exception as error:
                report["error"] = str(error)
                q.capture("treasure-cold-failure")
                raise
            finally:
                report["cold_final"] = o.status()
                report["cold_checkpoints"] = q.checkpoints
                OUTPUT.write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(
            dict(passed=True, report=str(OUTPUT), rom_sha256=report["identity"]["rom_sha256"])
        ),
        flush=True,
    )
    return report


if __name__ == "__main__":
    run()
