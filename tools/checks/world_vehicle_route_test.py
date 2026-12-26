"""Prepared vehicle entries, then ordinary GBA controller/video/save checks.

Only the libretro battery chip is mounted before cold boot. Live positions,
event state, palette, OAM and VRAM are read-only. The explicit developer
recipes do not establish earned Epoch/Dactyl access or an earned ending.
"""

from __future__ import annotations

import hashlib
import json
import struct

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from checkpoints import prepare_named_save
from early_scene_test import A, B, START, DOWN, PAYLOAD_BY_VERSION, SceneProbe, records
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from stack_probe import stack_usage

RIGHT, LEFT, R = 16, 32, 256


def run():
    checks, captures, fixtures = [], [], []

    def check(value, label):
        if not value:
            raise AssertionError(label)
        checks.append(label)

    report = dict(
        passed=False,
        checks=checks,
        captures=captures,
        fixtures=fixtures,
        input="Prepared original vehicle records mounted in FRAM before boot; ordinary controller buttons afterwards",
        scope="Boarding, native vehicle/shadow video, flight, landing, Epoch time selection/travel, save and cold Continue",
        limitations=[
            "Prepared entries are not earned story routes",
            "No physical GBA validation",
            "Time selection uses the native handheld window",
        ],
    )
    path = ROOT / "build/world-vehicle-route-report.json"
    boot_address = symbol(GAME_SYMBOLS, "g_boot_debug")

    def read_low(o, address, size=1):
        return o.read(o.opening()[31] + address, size)

    def word(o, address):
        return int.from_bytes(read_low(o, address, 2), "little")

    def mode(o):
        return read_low(o, 0x27E)[0]

    def press(o, key):
        o.tick(key)
        o.tick(0)

    def capture(o, p, label):
        o.tick(0, 2)
        state = p.clean()
        image = ROOT / "build/previews" / ("world-vehicle-" + label + ".png")
        o.screenshot(image)
        oam = o.read(0x07000000, 1024)
        enabled = sum(
            not (not a0 & 0x100 and a0 & 0x200) for a0, _, _, _ in struct.iter_unpack("<4H", oam)
        )
        display = int.from_bytes(o.read(0x04000000, 2), "little") & 7
        if display < 3:
            check(enabled > 0, label + ": real enabled hardware OBJ records")
        else:
            check(any(o.video[3]), label + ": native bitmap window reaches real video")
        captures.append(
            dict(
                label=label,
                path=str(image),
                scene=state[25],
                position=list(state[6:8]),
                source_mode=mode(o),
                epoch=list(read_low(o, 0x290, 17)),
                oam_sha256=hashlib.sha256(oam).hexdigest(),
                enabled_objects=enabled,
                display_mode=display,
                frame=o.frame,
            )
        )

    def wait(o, p, predicate, label, frames=1200):
        for i in range(frames):
            p.clean()
            if predicate():
                return i
            o.tick(0)
        arena = int.from_bytes(o.read(symbol(GAME_SYMBOLS, "A"), 4), "little")
        objects = []
        for at in range(0xB30, 0x1B30, 0x40):
            data = o.read(arena + at - 0x600, 64)
            if int.from_bytes(data[:2], "little") in (0x42DD, 0x4CC5):
                objects.append((hex(at), data.hex()))
        raise AssertionError(
            label
            + ": "
            + str(o.status())
            + " low="
            + read_low(o, 0x27C, 0x35).hex()
            + " vehicles="
            + str(objects)
        )

    def open_fixture(name, battery=None):
        if battery is None:
            battery, provenance = prepare_named_save(name)
            fixtures.append(provenance)
        o = GbaOracle(directory=ROOT / "build/oracle/world-vehicle" / name)
        try:
            o.load_battery_save(battery)
            p = SceneProbe(o, boot_address)
            p.start_menu()
            check(
                p.boot()[14:16] == (1, 1), name + ": cold boot validates and selects fixture file1"
            )
            press(o, A)
            o.tick(0, 60)
            p.clean()
            return o, p, battery
        except BaseException:
            o.close()
            raise

    def save_vehicle(o, p, name, expected_mode):
        before = o.battery_save()
        generation = max(r["generation"] for r in records(before))
        press(o, START)
        o.tick(0, 4)
        capture(o, p, name + "-save-menu")
        # Save, file1, overwrite confirmation. Stop as soon as the journal
        # commits instead of sending an A into the resumed world.
        for i in range(4):
            press(o, A)
            o.tick(0, 4)
            candidates = records(o.battery_save())
            if candidates and max(r["generation"] for r in candidates) > generation:
                break
        else:
            raise AssertionError(name + ": controller Save did not commit a new journal generation")
        battery = o.battery_save()
        newest = max(records(battery), key=lambda r: r["generation"])
        check(
            len(newest["body"]) == PAYLOAD_BY_VERSION[newest["version"]] and newest["version"] >= 3,
            name + ": save commits a version with the 19 vehicle bytes",
        )
        check(
            newest["body"][4704] == expected_mode,
            name + ": original source027E riding module is serialized",
        )
        check(
            newest["body"][4706:4723] == read_low(o, 0x290, 17),
            name + ": original source0290:17 records match the journal",
        )
        return battery

    try:
        with emulator_lock(wait_seconds=60):
            for name, kind, scene in (("epoch-world", 2, 496), ("dactyl-world", 3, 499)):
                o, p, prepared = open_fixture(name)
                try:
                    report["identity"] = o.system
                    check(
                        p.clean()[25] == scene,
                        name + ": original world bootstrap finishes in the requested era",
                    )
                    check(mode(o) == 0, name + ": party begins on foot beside the prepared vehicle")
                    capture(o, p, name + "-parked")
                    press(o, A)
                    o.tick(0, 8)
                    capture(o, p, name + "-boarding")
                    wait(o, p, lambda: mode(o) == kind, name + ": all present party members board")
                    o.tick(0, 80)
                    capture(o, p, name + "-flying")
                    base = 0x290 if kind == 2 else 0x29A
                    start = (word(o, base), word(o, base + 2))
                    o.tick(RIGHT, 16)
                    o.tick(0, 16)
                    check(
                        word(o, base) != start[0],
                        name + ": held Right moves the actual source vehicle record",
                    )
                    o.tick(LEFT, 16)
                    o.tick(0, 16)
                    check(
                        (word(o, base), word(o, base + 2)) == start,
                        name + ": matching Left flight returns to the landing cell",
                    )
                    capture(o, p, name + "-flight-return")
                    check(
                        o.battery_save() == prepared,
                        name + ": boarding/flight perform no automatic battery writes",
                    )
                    saved = save_vehicle(o, p, name, kind)
                    stack = stack_usage(o)
                    check(
                        stack["remaining_bytes"] > 0,
                        name + ": boarding/flight/menu preserve the reserved application stack",
                    )
                    report.setdefault("stacks", {})[name] = stack
                finally:
                    o.close()
                o, p, _ = open_fixture(name + "-continue", saved)
                try:
                    check(mode(o) == kind, name + ": cold Continue restores vehicle ownership")
                    check(
                        read_low(o, base + 4)[0] & 0x40,
                        name + ": cold Continue retains the original riding flag",
                    )
                    capture(o, p, name + "-continued-flight")
                    if kind == 2:
                        press(o, R)
                        o.tick(0, 8)
                        capture(o, p, "epoch-time-gauge")
                        check(
                            read_low(o, 0x294)[0] & 0x10,
                            "Epoch time gauge retains the original time-flight flag",
                        )
                        o.tick(0, 80)  # the gauge's screen opens before it takes an answer
                        press(o, B)
                        wait(
                            o,
                            p,
                            lambda: not read_low(o, 0x294)[0] & 0x10,
                            "B cancels the gauge back to ordinary flight",
                            200,
                        )
                        o.tick(0, 80)
                    press(o, A)
                    wait(
                        o,
                        p,
                        lambda: mode(o) == 0,
                        name + ": original landing and every member disembark",
                        400,
                    )
                    check(
                        not read_low(o, base + 4)[0] & 0x43,
                        name + ": landing clears riding and aboard-count bits",
                    )
                    capture(o, p, name + "-landed")
                    if kind == 2:
                        press(o, A)
                        wait(o, p, lambda: mode(o) == 2, "Epoch reboards after landing")
                        o.tick(0, 80)
                        press(o, R)
                        o.tick(0, 80)
                        press(o, DOWN)
                        o.tick(0, 40)
                        capture(o, p, "epoch-600ad-selected")
                        press(o, A)
                        wait(
                            o,
                            p,
                            lambda: p.clean()[25] == 497,
                            "Epoch original trip program reaches600 A.D.",
                            2000,
                        )
                        o.tick(0, 160)
                        check(
                            word(o, 0x29F) == 497,
                            "Epoch trip moves its original persistent world record",
                        )
                        check(mode(o) == 2, "Epoch arrives aboard in600 A.D. with source ownership")
                        capture(o, p, "epoch-600ad-arrival")
                finally:
                    o.close()
            report["passed"] = True
    finally:
        path.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(dict(passed=True, checks=len(checks), report=str(path)), indent=2))
    return report


if __name__ == "__main__":
    run()
