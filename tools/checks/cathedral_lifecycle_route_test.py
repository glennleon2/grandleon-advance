"""Original Cathedral save-point and ordinary game-over host lifecycle.

Named checkpoint recipes prepare a checksummed battery before boot. The defeat
case additionally starts all three members at1HP, explicitly isolated coverage.
After Continue, controller buttons alone invoke original events and the host UI.
"""

from __future__ import annotations
import argparse
import hashlib
import json
import struct

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from checkpoints import prepare_named_save
from early_scene_test import edit_save_body, SceneProbe, records
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from cathedral_dungeon_route_test import FieldNavigator
from stack_probe import stack_usage

A, B, START, UP, DOWN = 1, 2, 8, 64, 128


def run(cases=("savepoint", "gameover")):
    checks = []
    results = []

    def check(condition, label):
        if not condition:
            raise AssertionError(label)
        checks.append(label)

    with emulator_lock(wait_seconds=240):
        symbols = GAME_SYMBOLS
        boot_at = symbol(symbols, "g_boot_debug")
        battle_at = symbol(symbols, "g_battle_debug")

        def press(o, key):
            o.tick(key)
            o.tick(0, 2)

        def battle(o):
            return struct.unpack("<32I", o.read(battle_at, 128))

        def capture(o, label):
            o.tick(0, 2)
            path = ROOT / "build/previews" / ("cathedral-lifecycle-" + label + ".png")
            o.screenshot(path)
            return dict(
                path=str(path),
                sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
                status=o.status(),
            )

        for case in cases:
            prepared, provenance = prepare_named_save(
                "cathedral-save" if case == "savepoint" else "yakra"
            )
            if case == "savepoint":
                # The circle object has its original collision body. Start
                # one pixel above its tile volume, then enter with Down;
                # spawning directly at its672px foot overlaps the object.
                raw = bytearray(prepared)
                with edit_save_body(raw) as body:
                    struct.pack_into("<H", body, 4, 656)
                prepared = bytes(raw)
                provenance["explicit_approach_fixture"] = (
                    "Serialized Y656 before boot; ordinary Down enters the source save-point tile"
                )
                provenance["fixture_battery_sha256"] = hashlib.sha256(prepared).hexdigest()
            if case == "gameover":
                raw = bytearray(prepared)
                with edit_save_body(raw) as body:
                    for pc in (0, 2, 4):
                        struct.pack_into("<H", body, 608 + 0x603 + pc * 80, 1)
                prepared = bytes(raw)
                provenance["explicit_loss_fixture"] = (
                    "All three serialized active members begin at1HP; no live memory changes"
                )
                provenance["fixture_battery_sha256"] = hashlib.sha256(prepared).hexdigest()
            result = dict(case=case, provenance=provenance, captures=[])
            with GbaOracle() as o:
                o.load_battery_save(prepared)
                probe = SceneProbe(o, boot_at)
                probe.start_menu()
                press(o, A)
                check(
                    probe.clean()[25] == (131 if case == "savepoint" else 198),
                    case + ": Continue loads original named scene",
                )
                for _ in range(500):
                    s = probe.clean()
                    if case == "gameover" and battle(o)[0] == 0x4C544142 and battle(o)[1]:
                        break
                    if s[28] & 256:
                        probe.confirm_page()
                    elif not s[28] & 1:
                        break
                    else:
                        o.tick(0)
                else:
                    raise AssertionError(case + ": scene entry never releases control")
                if case == "savepoint":
                    # Source save point is centred at tile17,41 (280,672).
                    # Its background script sets7F:01CF bit7 inside the field
                    # activation volume, then reads filtered A before C8/40.
                    nav = FieldNavigator(o, probe)
                    # The initialized background threads keep their source
                    # object cadence. A free player frame can precede their
                    # first coordinate/availability update after Continue.
                    o.tick(0, 32)
                    vm = o.opening()[31]
                    if not o.read(vm + 0x4000 + 0x1CF, 1)[0] & 128:
                        nav.goto(280, 656, tolerance=4)
                    for _ in range(100):
                        vm = o.opening()[31]
                        if o.read(vm + 0x4000 + 0x1CF, 1)[0] & 128:
                            break
                        o.tick(DOWN)
                    else:
                        raise AssertionError("Cannot enter original save-point activation volume")
                    check(True, "Savepoint: source script sets original save availability flag")
                    before_generation = max(r["generation"] for r in records(o.battery_save()))
                    # Op31 reads HELD filtered A on the save object's own
                    # cadence; a one-update pulse can fall between visits.
                    o.tick(A, 8)
                    o.tick(0, 2)
                    for _ in range(100):
                        if o.state()[28] >> 24 == 3:
                            break
                        o.tick(0)
                    else:
                        raise AssertionError("Original C8/40 did not request the save UI")
                    check(True, "Savepoint: filtered A reaches original C8/40 request")
                    result["captures"].append(capture(o, "savepoint-picker"))
                    for _ in range(4):
                        press(o, A)
                        if (
                            max(r["generation"] for r in records(o.battery_save()))
                            > before_generation
                        ):
                            break
                    else:
                        raise AssertionError(
                            "Original save-point picker did not commit a new journal generation"
                        )
                    check(
                        True,
                        "Savepoint: ordinary file/overwrite controls commit FRAM while original object is parked",
                    )
                    saved = o.battery_save()
                    press(o, B)
                    o.tick(0, 8)
                    check(o.state()[28] >> 24 == 0, "Savepoint: B closes source special request")
                    check(
                        not probe.clean()[26],
                        "Savepoint: original object resumes without an event fault",
                    )
                    result["captures"].append(capture(o, "savepoint-resumed"))
                    result["position"] = list(o.state()[6:8])
                    result["party"] = o.opening()[8] & 0xFFFFFF
                    result["saved_battery_sha256"] = hashlib.sha256(saved).hexdigest()
                    result["navigation"] = nav.trace
                else:
                    # The original altar event begins on approach; dialogues
                    # are acknowledged only after their typing gate ends.
                    for tick in range(4000):
                        s = probe.clean()
                        b = battle(o)
                        if b[0] == 0x4C544142 and b[1]:
                            break
                        if s[28] & 256:
                            probe.confirm_page()
                        elif s[28] & 1:
                            o.tick(0)
                        else:
                            o.tick(UP)
                    else:
                        raise AssertionError("Yakra original approach did not begin combat")
                    check(
                        True, "Gameover: ordinary approach and original dialogue begin Yakra combat"
                    )
                    for _ in range(12000):
                        b = battle(o)
                        if b[1] == 4:
                            break
                        if b[1] == 5:
                            raise AssertionError("Gameover: unsupported source Yakra action")
                        o.tick(0)
                    else:
                        raise AssertionError("Prepared loss did not reach ordinary defeat")
                    check(
                        True,
                        "Gameover: source Yakra actions reach defeat without an unsupported instruction",
                    )
                    check(
                        not o.read(o.opening()[31] + 0x2A1F, 1)[0] & 0x20,
                        "Gameover: Yakra defeat uses ordinary loss rather than a scripted continuation",
                    )
                    result["captures"].append(capture(o, "party-fallen"))
                    # The defeat holds, fades out and starts the title on its
                    # own; no button is needed. Start on the title then opens
                    # the file selection.
                    for _ in range(600):
                        if probe.boot()[1] == 2:
                            break
                        o.tick(0)
                    check(
                        probe.boot()[1] == 2,
                        "Gameover: the defeat fades out to the title without input",
                    )
                    # One press at a time, watched every frame: a second
                    # Start on the file menu would confirm the file.
                    for _ in range(60):
                        if probe.boot()[1] == 7:
                            break
                        o.tick(START)
                        for _ in range(24):
                            if probe.boot()[1] == 7:
                                break
                            o.tick(0)
                    check(
                        probe.boot()[1] == 7,
                        "Gameover: Start on the title reaches the real file menu",
                    )
                    check(
                        records(o.battery_save()) == records(prepared),
                        "Gameover: returning to file selection preserves saved progress",
                    )
                    result["captures"].append(capture(o, "gameover-files"))
                    press(o, A)
                    o.tick(0, 12)
                    check(
                        probe.boot()[1] == 5 and probe.clean()[25] == 198,
                        "Gameover: ordinary Continue reloads the saved altar entry",
                    )
                    # g_battle_debug is a last-published combat vector and is
                    # intentionally stale between battles. Inspect the live
                    # field mode and original request latch after Continue.
                    check(
                        o.state()[5] != 5 and not o.read(o.opening()[31] + 0x117, 1)[0] & 1,
                        "Gameover: Continue enters field control without a pending combat request",
                    )
                result["identity"] = o.system
                result["final"] = o.status()
                result["stack_usage"] = stack_usage(o)
            if case == "savepoint":
                with GbaOracle() as o:
                    o.load_battery_save(saved)
                    probe = SceneProbe(o, boot_at)
                    probe.start_menu()
                    press(o, A)
                    o.tick(0, 8)
                    check(
                        probe.clean()[25] == 131 and o.opening()[8] & 0xFFFFFF == result["party"],
                        "Savepoint: cold Continue restores the saved dungeon scene and three-member order",
                    )
                    check(
                        list(o.state()[6:8]) == result["position"],
                        "Savepoint: cold Continue restores the saved activation position",
                    )
                    result["captures"].append(capture(o, "savepoint-cold-reloaded"))
                    result["cold_reload_stack_usage"] = stack_usage(o)
            results.append(result)
    report = dict(
        passed=True,
        check_count=len(checks),
        checks=checks,
        cases=results,
        scope="Isolated checked-FRAM Cathedral checkpoints; original source events and normal controller input; live RAM/video read-only",
    )
    path = ROOT / "build/cathedral-lifecycle-test-report.json"
    path.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(dict(passed=True, checks=len(checks), report=str(path))))
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--case", choices=("savepoint", "gameover", "both"), default="both")
    args = parser.parse_args()
    run(("savepoint", "gameover") if args.case == "both" else (args.case,))
