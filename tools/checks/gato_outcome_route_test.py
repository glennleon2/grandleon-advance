"""Win actual Gato battles, then execute his original Silver Point reward.

Entry/roster and one near-cap point-card fixture are serialized into valid
FRAM before boot. All subsequent attacks/dialogue use ordinary buttons.
Live game/video memory and the cartridge ROM are read only.
"""

from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import struct

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from early_scene_test import edit_save_body, SceneFixture, SceneProbe, A
from field_animation_route_test import fixture_save
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from extract_assets import read_rom
import script


def prepared_entry(seed, points, loss=False):
    battery, provenance = fixture_save(
        seed, SceneFixture("gato-outcome-" + str(points), 6, 128, 180, story=8, era=0), True
    )
    battery = bytearray(battery)
    with edit_save_body(battery) as body:
        struct.pack_into("<H", body, 32 + 0x52, points)
        if loss:
            for character in range(2):
                struct.pack_into("<H", body, 32 + 512 + 64 + 0x603 + character * 80, 1)
    provenance["changed_spans"].append(
        "serialized point-card balance for isolated reward/cap coverage"
    )
    if loss:
        provenance["changed_spans"].append(
            "serialized1HP for both active members to exercise the ordinary defeat branch"
        )
    provenance["fixture_battery_sha256"] = hashlib.sha256(battery).hexdigest()
    return bytes(battery), provenance


def run(base_save):
    checks, cases, captures = [], [], []
    seed = Path(base_save).read_bytes()
    source_rom = read_rom()
    header = source_rom[0x360000 + 6 * 14 : 0x360000 + 6 * 14 + 14]
    _, source_body = script.load_script(source_rom, int.from_bytes(header[8:10], "little"))
    if source_body[0x7B:0x88] != bytes.fromhex("5B 0F 0B 12 0B C8 02 06 BB 5B 4F C8 0B"):
        raise AssertionError("Unexpected source Gato15-point/cap200 bytecode")

    def check(condition, label):
        if not condition:
            raise AssertionError(label)
        checks.append(label)

    with emulator_lock(wait_seconds=60):
        symbols = GAME_SYMBOLS
        battle_address = symbol(symbols, "g_battle_debug")
        boot_address = symbol(symbols, "g_boot_debug")

        def battle(o):
            return struct.unpack("<32I", o.read(battle_address, 128))

        def points(o):
            return int.from_bytes(o.read(o.opening()[31] + 0x4000 + 0x52, 2), "little")

        for initial, fights, loss in ((0, 2, False), (190, 1, False), (0, 1, True)):
            prepared, provenance = prepared_entry(seed, initial, loss)
            label = f"Card{initial}" + ("/loss" if loss else "")
            filename = f"gato-card-{initial}" + ("-loss" if loss else "")
            with GbaOracle() as o:
                o.load_battery_save(prepared)
                probe = SceneProbe(o, boot_address)
                probe.start_menu()
                o.tick(A)
                o.tick(0, 4)
                check(
                    probe.clean()[25] == 6 and points(o) == initial,
                    f"{label}: ordinary Continue enters the prepared Gato exhibit",
                )
                trace, conversations = [], []
                for win in range(fights):
                    # Original challenge activation, using the same approach
                    # as the independently verified Marle ranged-action route.
                    if win == 0:
                        o.tick(16, 8)
                        o.tick(64, 10)
                        o.tick(A)
                    else:
                        # Source scene6 sets local0A after one challenge.
                        # Walk through its bottom exit and the adjacent
                        # square's left entrance to begin a fresh visit.
                        for _ in range(400):
                            if o.state()[25] == 439:
                                break
                            o.tick(128)
                        else:
                            raise AssertionError(
                                "Cannot walk out of Gato exhibit after the first win"
                            )
                        o.tick(0, 16)
                        for _ in range(100):
                            if o.state()[25] == 6:
                                break
                            o.tick(32)
                        else:
                            raise AssertionError(
                                "Cannot re-enter Gato exhibit through the original square exit"
                            )
                        check(
                            points(o) == 15,
                            "An ordinary exit/re-entry preserves the first Gato victory reward",
                        )
                        # The bottom entrance is a narrow path. Leave it
                        # vertically before crossing the grassy arena.
                        for axis, goal, positive, negative in (
                            (7, 180, 128, 64),
                            (6, 136, 16, 32),
                            (7, 170, 128, 64),
                        ):
                            for _ in range(160):
                                current = o.state()[axis]
                                if abs(current - goal) <= 1:
                                    break
                                o.tick(positive if current < goal else negative)
                            else:
                                o.screenshot(
                                    ROOT
                                    / "build/previews/emulator-gato-repeat-approach-blocked.png"
                                )
                                raise AssertionError(
                                    f"Cannot walk back to Gato for a repeat challenge: axis{axis} goal{goal}; {o.status()}"
                                )
                        o.tick(64)
                        o.tick(0)
                        o.tick(A)
                    for _ in range(2400):
                        if o.state()[5] == 5:
                            break
                        dialogue = probe.dialogue()
                        if dialogue:
                            if not conversations or conversations[-1] != dialogue:
                                conversations.append(dialogue)
                            probe.confirm_page()
                        else:
                            o.tick(0)
                    check(
                        o.state()[5] == 5,
                        f"{label}/fight{win + 1}: original Gato challenge enters battle",
                    )
                    victory, defeat, previous = False, False, None
                    for frame in range(16000):
                        state, debug = probe.clean(), battle(o)
                        if state[5] != 5:
                            break
                        if debug[1] == 5 or (debug[1] == 4 and not loss):
                            path = (
                                ROOT / "build/previews" / f"emulator-{filename}-runtime-failure.png"
                            )
                            o.screenshot(path)
                            animation = struct.unpack(
                                "<16I", o.read(symbol(symbols, "g_battle_anim_debug"), 64)
                            )
                            (ROOT / "build/re/gato-outcome-runtime-failure.ewram").write_bytes(
                                o.read(0x02000000, 0x40000)
                            )
                            failure = dict(
                                case=label,
                                fixture=provenance,
                                debug=list(debug),
                                animation=list(animation),
                                status=o.status(),
                                opening=list(o.opening()),
                                trace=trace,
                                earlier_successful_cases=cases,
                                captures=captures,
                                rom_sha256=o.system["rom_sha256"],
                            )
                            (ROOT / "build/re/gato-outcome-runtime-failure.json").write_text(
                                json.dumps(failure, indent=2) + "\n"
                            )
                            raise AssertionError(
                                f"Gato outcome failed: phase={debug[1]} unsupported={debug[14]:02x} state={debug}"
                            )
                        signature = (debug[1], debug[3], debug[4], debug[30])
                        if signature != previous:
                            trace.append(
                                dict(
                                    card=initial,
                                    fight=win + 1,
                                    frame=o.frame,
                                    phase=debug[1],
                                    attacks=debug[3],
                                    enemy_attacks=debug[4],
                                    hp=[value & 65535 for value in debug[16:27]],
                                    last_action=debug[30],
                                )
                            )
                            previous = signature
                        if debug[1] == 3 and not victory:
                            victory = True
                            path = (
                                ROOT / "build/previews" / f"emulator-{filename}-win-{win + 1}.png"
                            )
                            o.screenshot(path)
                            captures.append(str(path))
                        if debug[1] == 4 and not defeat:
                            defeat = True
                            path = ROOT / "build/previews" / f"emulator-{filename}-defeat.png"
                            o.screenshot(path)
                            captures.append(str(path))
                        # Three distinct A edges open Attack and confirm its
                        # target. The same normal input dismisses result rows.
                        o.tick(A if not loss and frame % 4 == 0 else 0)
                    else:
                        raise AssertionError("Gato battle did not finish within 16000 video frames")
                    check(
                        defeat and not victory if loss else victory,
                        f"{label}/fight{win + 1}: "
                        + (
                            "no action input reaches actual native defeat"
                            if loss
                            else "physical attacks earn actual native battle victory"
                        ),
                    )
                    check(
                        o.read(o.opening()[31] + 0x1C90, 1)[0] == 2,
                        f"{label}/fight{win + 1}: Gato cleanup preserves original person deflection flag02",
                    )
                    saw_win, saw_loss, saw_cap = False, False, False
                    expected = initial if loss else min(200, initial + 15 * (win + 1))
                    for _ in range(2400):
                        state = probe.clean()
                        dialogue = probe.dialogue()
                        if dialogue:
                            saw_win |= "I have lost" in dialogue
                            saw_loss |= "You are so very weak" in dialogue
                            saw_cap |= "card is full" in dialogue
                            if not conversations or conversations[-1] != dialogue:
                                conversations.append(dialogue)
                            probe.confirm_page()
                        else:
                            if (
                                (saw_loss if loss else saw_win)
                                and points(o) == expected
                                and not state[28] & 1
                            ):
                                o.tick(0, 40)
                                if not probe.dialogue() and not o.state()[28] & 1:
                                    break
                            o.tick(0)
                    else:
                        raise AssertionError(
                            "Original Gato reward/gather script did not release control"
                        )
                    check(
                        saw_loss and not saw_win if loss else saw_win,
                        f"{label}/fight{win + 1}: original "
                        + ("loss" if loss else "victory")
                        + " song runs after battle",
                    )
                    check(
                        points(o) == expected,
                        f"{label}/fight{win + 1}: "
                        + (
                            "defeat awards no Silver Points"
                            if loss
                            else "source script awards15 points and caps at200"
                        ),
                    )
                    check(
                        saw_cap == (not loss and initial + 15 * (win + 1) > 200),
                        f"{label}/fight{win + 1}: carry-limit warning follows the original cap branch",
                    )
                    check(
                        o.read(o.opening()[31] + 0x4000 + 0x1EC, 1)[0] == int(loss),
                        f"{label}/fight{win + 1}: native battle publishes the source win/loss result byte",
                    )
                    if loss:
                        vm = o.opening()[31]
                        for character in range(2):
                            sheet = o.read(vm + 0x2600 + character * 80, 80)
                            check(
                                int.from_bytes(sheet[3:5], "little") == 1 and not sheet[0x1D] & 128,
                                f"{label}: member{character} recovers1HP with KO cleared before field control resumes",
                            )
                    path = ROOT / "build/previews" / f"emulator-{filename}-reward-{win + 1}.png"
                    o.screenshot(path)
                    captures.append(str(path))
                    print(
                        json.dumps(
                            dict(
                                card=initial,
                                battle=win + 1,
                                outcome="defeat" if loss else "victory",
                                points=points(o),
                                video_frame=o.frame,
                            )
                        ),
                        flush=True,
                    )
                cases.append(
                    dict(
                        initial_points=initial,
                        victories=0 if loss else fights,
                        defeats=fights if loss else 0,
                        final_points=points(o),
                        fixture=provenance,
                        trace=trace,
                        dialogue=conversations,
                    )
                )
                identity = o.system
        report = dict(
            passed=len(checks),
            checks=checks,
            cases=cases,
            captures=captures,
            rom_sha256=identity["rom_sha256"],
            snes_rom_sha256=hashlib.sha256(source_rom).hexdigest(),
            source_event_sha256=hashlib.sha256(source_body).hexdigest(),
            input="Prepared checksummed entry/roster/point-card FRAM, ordinary buttons only; no live state writes",
            scope="Actual complete Gato fights and original postbattle event rewards; not a continuous new-game route",
        )
        (ROOT / "build/gato-outcome-test-report.json").write_text(
            json.dumps(report, indent=2) + "\n"
        )
        print(
            json.dumps(
                dict(
                    passed=len(checks),
                    fights=sum(case["victories"] + case["defeats"] for case in cases),
                    rom_sha256=identity["rom_sha256"],
                )
            )
        )
        return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--base-save", type=Path, default=ROOT / "build/test-fixtures/three-files.fram"
    )
    run(parser.parse_args().base_save)
