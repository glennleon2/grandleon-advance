"""Cold-boot ordinary-controller NG+ route with explicit prepared donors.

Only frontend-mounted FRAM prepares the fixture. Subsequent inputs are normal
controller buttons; live game state, event PCs, positions and graphics are read
only. Completion is fixture provenance, not an earned ending in this route.
"""

from __future__ import annotations

import hashlib
import json
import struct

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from checkpoints import prepare_named_save
from early_scene_test import A, B, START, UP, DOWN, SceneProbe, checksum, records
from emulator_test import START_PAGE_FADE, ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from extract_assets import read_rom
from stack_probe import stack_usage

RIGHT = 16
SYSTEM = 32 + 512 + 64


def prepare_donors():
    seed, provenance = prepare_named_save("bedroom")
    source = records(seed)[0]
    battery = bytearray(b"\xff" * 32768)
    for slot, level, gold, name in ((0, 55, 12345, "FIRST"), (2, 77, 987654, "THIRD")):
        header, body = bytearray(source["header"]), bytearray(source["body"])
        header[21] = slot
        body[32] = 0xE0
        body[32 + 0x1E0] = 0x47
        body[32 + 0x1CF] = 0x80
        struct.pack_into("<I", body, 8, 1234567 + slot)
        body[SYSTEM + 0x980 : SYSTEM + 0x989] = bytes((6, 4, 5, 0, 1, 2, 3, 128, 128))
        body[SYSTEM + 0x990 : SYSTEM + 0x993] = bytes((255, 255, 255))
        body[SYSTEM + 0xC53 : SYSTEM + 0xC56] = gold.to_bytes(3, "little")
        body[32 + 512 : 32 + 512 + 8] = name.encode().ljust(8, b"\0")
        body[SYSTEM + 0x400 : SYSTEM + 0x600] = bytes(512)
        body[SYSTEM + 0x400 : SYSTEM + 0x402] = bytes((0xD0, 0xD6))
        body[SYSTEM + 0x500 : SYSTEM + 0x502] = bytes((3, 1))
        for pc in range(7):
            at = SYSTEM + 0x600 + pc * 80
            struct.pack_into("<HHHH", body, at + 3, 1, 456 + pc, 1, 40 + pc)
            body[at + 18] = level
            body[at + 19 : at + 22] = bytes((0x12, 0x34, 5))
            body[at + 0x29] = 0x46 if pc == 5 else 0x3D if pc == 4 else 0x3C
            body[at + 0x27] = 0x90 if pc == 0 else 0x8F
            body[at + 0x28] = 0x70
            body[at + 0x2A] = 0xB0
            body[SYSTEM + 0x830 + pc] = 5
            body[SYSTEM + 0x837 + pc] = 0xF8
        struct.pack_into("<I", header, 12, checksum((header[:12], body)))
        at = slot * 10240
        battery[at : at + 24] = header
        battery[at + 24 : at + 24 + 4704] = body
    marker = bytearray(24)
    marker[:6] = b"CTCP\x01\x01"
    struct.pack_into("<I", marker, 8, 1)
    struct.pack_into("<I", marker, 12, checksum((marker[:12],)))
    struct.pack_into("<I", marker, 16, 0xFFFFFFFE)
    marker[20] = 0xA5
    battery[30720:30744] = marker
    assert [(r["slot"], r["body"][SYSTEM + 0x612]) for r in records(battery)] == [(0, 55), (2, 77)]
    provenance.update(
        fixture_battery_sha256=hashlib.sha256(battery).hexdigest(),
        completion="Explicit committed completion fixture; no earned ending is claimed",
        donor_files=[
            dict(slot=1, level=55, gold=12345, name="FIRST"),
            dict(slot=3, level=77, gold=987654, name="THIRD"),
        ],
        changed_spans=[
            "file identities/checksums",
            "cart completion journal",
            "late story/roster/config/time",
            "donor stats, equipment, techs, inventory, name and gold",
        ],
    )
    return bytes(battery), provenance


def run():
    prepared, provenance = prepare_donors()
    source_rom = read_rom()
    checks, captures = [], []

    def check(value, label):
        if not value:
            raise AssertionError(label)
        checks.append(label)

    with emulator_lock(wait_seconds=60), GbaOracle(directory=ROOT / "build/oracle/ngplus") as o:
        o.load_battery_save(prepared)
        probe = SceneProbe(o, symbol(GAME_SYMBOLS, "g_boot_debug"))
        report = dict(
            passed=False,
            provenance=provenance,
            identity=o.system,
            input="Prepared FRAM mounted before boot; ordinary controller buttons afterwards",
            scope="NG+ file picker, cancel/reopen, selected donor carryover, prompts and original opening",
        )

        def capture(label):
            o.tick(0, 2)
            path = ROOT / "build/previews" / f"new-game-plus-{label}.png"
            o.screenshot(path)
            captures.append(dict(label=label, path=str(path), frame=o.state()[2]))

        def press(key):
            o.tick(key)
            o.tick(0)

        def check_donor(stage):
            vm = o.opening()[31]
            data = o.read(vm + 0x2400, 0x980)
            for pc in range(7):
                sheet = data[0x200 + pc * 80 : 0x200 + (pc + 1) * 80]
                check(
                    sheet[18] == 77 and sheet[19:22] == bytes((0x12, 0x34, 5)),
                    f"{stage}: character{pc} keeps file3 level and XP",
                )
                check(
                    struct.unpack_from("<H", sheet, 3)[0] == 456 + pc and sheet[7] == 40 + pc,
                    f"{stage}: character{pc} recovers donor HP and MP",
                )
                expected = source_rom[0xC0000 + pc * 80 : 0xC0000 + (pc + 1) * 80]
                check(
                    all(
                        sheet[offset] == (0x46 if pc == 5 and offset == 0x29 else expected[offset])
                        for offset in (0x27, 0x28, 0x29, 0x2A)
                    ),
                    f"{stage}: character{pc} receives template gear with Ayla fist retained",
                )
                check(
                    data[0x430 + pc] == 5 and data[0x437 + pc] == 0xF8,
                    f"{stage}: character{pc} retains donor tech progress",
                )
            inventory = {
                data[i]: data[0x100 + i] for i in range(256) if data[i] and data[0x100 + i]
            }
            check(
                inventory.get(0xD0) == 3 and 0xD6 not in inventory,
                f"{stage}: ordinary items carry over and source key items are removed",
            )
            check(
                inventory.get(0x3C) == 5
                and 0x3D not in inventory
                and inventory.get(0x8F) == 6
                and 0x90 not in inventory,
                f"{stage}: returned normal gear is retained and source story equipment is removed",
            )
            check(
                inventory.get(0x70) == 7 and inventory.get(0xB0) == 7 and 0x46 not in inventory,
                f"{stage}: all prior armor/accessories return and Ayla weapon stays equipped",
            )
            check(
                int.from_bytes(o.read(vm + 0x2C53, 3), "little") == 987654,
                f"{stage}: file3 gold carries over instead of first-file gold",
            )
            check(
                o.read(vm + 0x2980, 3) == bytes((0, 128, 128)),
                f"{stage}: active roster restarts with Crono alone",
            )
            check(
                o.read(vm + 0x41E0, 1) == b"\x47",
                f"{stage}: selected donor magic unlock bits carry over",
            )
            check(o.read(vm + 0x41CF, 1) == b"\x10", f"{stage}: New Game+ source flag is set")
            check(
                o.battery_save() == prepared,
                f"{stage}: all donor files and completion FRAM remain unchanged",
            )

        try:
            probe.start_menu()
            check(probe.boot()[14:16] == (5, 1), "Cold boot sees files1 and3 and skips empty file2")
            press(UP)
            check(probe.boot()[15] == 0, "Up selects New Game above file1")
            press(RIGHT)
            check(probe.boot()[15] == 4, "Right selects unlocked New Game+")
            press(A)
            check(
                probe.boot()[1] == 7 and probe.boot()[15] == 1,
                "NG+ opens a second donor-file picker",
            )
            capture("donor-picker")
            press(DOWN)
            check(probe.boot()[15] == 3, "Donor Down skips empty file2 and selects file3")
            press(DOWN)
            check(
                probe.boot()[15] == 1, "Donor navigation wraps to file1 without selecting New Game"
            )
            press(UP)
            check(probe.boot()[15] == 3, "Donor Up wraps to file3")
            press(B)
            check(
                probe.boot()[1] == 7 and probe.boot()[15] == 4,
                "B cancels donor picker back to New Game+",
            )
            check(o.battery_save() == prepared, "Cancel changes no FRAM byte")
            press(A)
            press(DOWN)
            press(A)
            check(probe.boot()[1] == 3, "Choosing donor file3 opens the battle-mode prompt")
            check_donor("battle-mode")
            check(
                o.read(o.opening()[31] + 0x4000, 1) == b"\0",
                "Donor late-story chapter resets before opening",
            )
            capture("battle-mode")
            press(DOWN)
            press(A)
            for _ in range(START_PAGE_FADE):
                if probe.boot()[1] == 4:
                    break
                o.tick(0)
            check(
                probe.boot()[1] == 4 and probe.boot()[9] == 0x84,
                "Wait mode resets source configuration before name entry",
            )
            capture("name-prompt")
            for _ in range(START_PAGE_FADE):  # the page takes a button once it is bright
                if probe.boot()[1] == 5:
                    break
                press(START)
            check(
                probe.boot()[1] == 5 and o.state()[25] == 496,
                "Confirming donor name starts the original world-map opening",
            )
            check_donor("world-opening")
            capture("world-opening")
            for frame in range(5000):
                state = probe.clean()
                if state[25] == 2 and o.opening()[2] == 3 and not state[28] & 257:
                    break
                o.tick(A if frame % 24 == 0 and state[28] & 256 and not state[28] & 512 else 0)
            else:
                raise AssertionError(
                    "NG+ original opening did not release control in Crono bedroom"
                )
            check_donor("awake-bedroom")
            check(
                o.opening()[2] == 3,
                "Original opening earns early story3 instead of inheriting donor late-story flags",
            )
            stack = stack_usage(o)
            check(
                stack["canary_present"] and stack["remaining_bytes"] > 0,
                "New Game+ and nested audio IRQ preserve the reserved application stack",
            )
            report["stack"] = stack
            capture("awake-bedroom")
            report["passed"] = True
        finally:
            report.update(
                checks=checks,
                captures=captures,
                final_boot=list(probe.boot()),
                final_state=list(o.state()),
                final_opening=list(o.opening()),
            )
            path = ROOT / "build/new-game-plus-route-report.json"
            path.write_text(json.dumps(report, indent=2) + "\n")
        print(
            json.dumps(
                dict(
                    passed=True,
                    checks=len(checks),
                    report=str(path),
                    rom_sha256=o.system["rom_sha256"],
                ),
                indent=2,
            )
        )
        return report


if __name__ == "__main__":
    run()
