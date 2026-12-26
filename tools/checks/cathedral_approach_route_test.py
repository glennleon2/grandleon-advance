"""Controller-only lower-canyon approach from one explicit native save fixture.

The prepared entry is the original post-ambush lower-canyon arrival. After boot,
only ordinary controller buttons are supplied; live game state is read only.
This separately tests the approach; the dungeon replay owns rescue coverage.
"""

from __future__ import annotations
import argparse
import json
import struct
import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from checkpoints import prepare_named_save, SceneFixture
from early_scene_test import prepare_save, SceneProbe
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from cathedral_dungeon_route_test import FieldNavigator, QuestRunner, rescue_fixture

A, B, START, RIGHT, LEFT, UP, DOWN = 1, 2, 8, 16, 32, 64, 128
KEYS = dict(left=LEFT, right=RIGHT, up=UP, down=DOWN)


class Approach:
    def __init__(self, o):
        self.o = o
        self.p = SceneProbe(o, symbol(GAME_SYMBOLS, "g_boot_debug"))
        self.baddr = symbol(GAME_SYMBOLS, "g_battle_debug")
        self.records = []
        self.fights = 0
        self.navigation = []
        self.nav = FieldNavigator(o, self.p, interrupt=self.interrupt)

    def battle(self):
        return struct.unpack("<32I", self.o.read(self.baddr, 128))

    def record(self, label):
        s = self.p.clean()
        v = self.o.opening(s)
        vm = v[31]
        r = dict(
            label=label,
            scene=s[25],
            position=list(s[6:8]),
            story=v[2],
            party=list(self.o.read(vm + 0x2980, 3)),
            gold=v[7],
            frame=s[2],
            field_control=self.o.read(vm + 0x11F, 1)[0],
            battle_phase=self.battle()[1],
        )
        self.records.append(r)
        print(json.dumps(r), flush=True)
        self.o.screenshot(ROOT / "build/previews" / f"cathedral-approach-{label}.png")
        return s

    def interrupt(self):
        s = self.p.clean()
        v = self.o.opening(s)
        if self.o.read(v[31] + 0x117, 1)[0] & 1 or s[28] & 257 or s[28] >> 24 == 1:
            self.settle()
            return True
        return False

    def settle(self, limit=6000):
        fought = False
        for n in range(limit):
            s = self.p.clean()
            v = self.o.opening(s)
            b = self.battle()
            requested = bool(self.o.read(v[31] + 0x117, 1)[0] & 1)
            if requested:
                fought = True
                if b[1] in (4, 5):
                    raise AssertionError(f"Approach battle failed {b}")
                self.o.tick(A if n % 8 == 0 else 0)
            elif s[28] >> 24 == 1:
                self.o.tick(START)
                self.o.tick(0)
            elif s[28] & 256:
                self.p.confirm_page()
            elif not s[28] & 1:
                if fought:
                    self.fights += 1
                    self.record(f"victory-{self.fights}")
                return
            else:
                self.o.tick(0)
        v = self.o.opening()
        vm = v[31]
        (ROOT / "build/re/canyon-bridge-stall-vm.bin").write_bytes(self.o.read(vm, 0x6000))
        self.o.screenshot(ROOT / "build/previews/canyon-bridge-stall.png")
        raise AssertionError(
            f"Approach never released field control: {self.o.status()}; battle={self.battle()}"
        )

    def segment(self, direction, pixels, index):
        self.settle()
        s = self.o.state()
        scene = s[25]
        axis = 0 if direction in ("left", "right") else 1
        sign = -1 if direction in ("left", "up") else 1
        target = s[6 + axis] + sign * pixels
        stalled = 0
        for n in range(pixels * 6 + 200):
            old = self.o.state()
            if old[25] != scene or sign * (old[6 + axis] - target) >= 0:
                return
            self.o.tick(KEYS[direction])
            if self.o.state()[28] & 257 or self.battle()[1] in (1, 2, 3):
                self.settle()
            now = self.p.clean()
            stalled = stalled + 1 if now[6:8] == old[6:8] else 0
            if stalled > 24:
                # The source terrain guide has no dynamic actor model. Replan
                # through native collision using ordinary D-pad inputs only.
                goal = (target, now[7]) if axis == 0 else (now[6], target)
                self.navigation.append(
                    dict(segment=index, fallback="live native collision", goal=goal)
                )
                self.nav.goto(*goal, tolerance=2, updates=4000, stop_scene=497)
                return
        raise AssertionError(f"Segment{index} exceeded movement budget")


def run():
    source = json.loads((ROOT / "build/early-canyon-terrain-route.json").read_text())
    seed, _ = prepare_named_save("blue-imps")
    prepared, provenance = prepare_save(
        seed, SceneFixture("cathedral-approach", 112, 488, 215, 2, 12, 113, 0, 0, 1)
    )
    with emulator_lock(wait_seconds=240), GbaOracle() as o:
        o.load_battery_save(prepared)
        r = Approach(o)
        r.p.start_menu()
        o.tick(A)
        o.tick(0, 20)
        report = dict(
            passed=False,
            provenance=provenance,
            writes="One prepared battery-save mount before boot; controller buttons only after boot",
            scope="Continuous112 lower-canyon exit to497; castle and Cathedral rescue have separate coverage",
            **o.system,
        )
        try:
            r.record("lower-canyon")
            r.settle()
            for i, step in enumerate(source["segments"]):
                r.segment(step["direction"], step["pixels"], i)
                if o.state()[25] != 112:
                    break
            r.settle()
            o.tick(0, 60)
            s = r.record("world")
            assert s[25] == 497, "Lower canyon route must reach the original 600 A.D. overworld"
            assert not s[28] & 257, (
                "World must return ordinary story control after the lower-canyon exit"
            )
            report["passed"] = True
        except Exception as error:
            report["error"] = str(error)
            r.record("failure")
            raise
        finally:
            report.update(
                records=r.records,
                fights=r.fights,
                final=o.status(),
                navigation=r.navigation,
                live_collision_path=r.nav.trace,
            )
            (ROOT / "build/cathedral-approach-test-report.json").write_text(
                json.dumps(report, indent=2) + "\n"
            )
        print(json.dumps(dict(passed=True, fights=r.fights, rom_sha256=o.system["rom_sha256"])))
        return report


def run_forest_respawn():
    seed, _ = rescue_fixture()
    battery, provenance = prepare_save(
        seed, SceneFixture("forest-west", 119, 312, 736, 0, 18, 497, 35, 34, 1)
    )
    with emulator_lock(wait_seconds=240), GbaOracle() as o:
        o.load_battery_save(battery)
        q = QuestRunner(o, capture_prefix="forest-respawn")
        report = dict(passed=False, provenance=provenance, identity=o.system)

        def approach():
            q.nav.goto(113, 608, tolerance=3, actors=False)
            q.settle()

        def flags():
            vm = o.opening()[31]
            return [
                (i, o.read(vm + 0x1000 + i * 2, 1)[0], o.read(vm + 0x1A81 + i * 2, 1)[0])
                for i in (27, 28, 29)
            ]

        try:
            q.probe.start_menu()
            o.tick(A)
            o.tick(0, 40)
            q.settle()
            approach()
            # The original SNES west ambush at E7 00 1F uses these three seats.
            assert len(q.battles) == 1 and q.battles[0]["seats"][:3] == [27, 28, 29], q.battles
            report["returned"] = flags()
            assert all(pause & 128 and not shown for _, pause, shown in report["returned"]), report
            q.nav.goto(312, 752, tolerance=3, stop_scene=497, actors=False)
            for _ in range(36):
                if o.state()[25] == 497:
                    break
                o.tick(DOWN)
            assert o.state()[25] == 497, o.status()
            o.tick(0, 45)
            for _ in range(8):
                if o.state()[25] != 497:
                    break
                o.tick(UP)
                o.tick(0, 3)
                o.tick(A)
                o.tick(0, 12)
            assert o.state()[25] == 119, o.status()
            report["reentry"] = flags()
            assert all(not pause & 128 for _, pause, _ in report["reentry"]), report
            q.settle()
            approach()
            assert len(q.battles) == 2 and q.battles[1]["seats"][:3] == [27, 28, 29], q.battles
            report["passed"] = True
        finally:
            report.update(battles=q.battles, final=o.status(), route=q.nav.trace)
            (ROOT / "build/encounter-fix-forest-report.json").write_text(
                json.dumps(report, indent=2) + "\n"
            )
        print(
            json.dumps(dict(passed=True, fights=len(q.battles), rom_sha256=o.system["rom_sha256"]))
        )
        return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--forest", action="store_true", help="verify the Guardia Forest west ambush and respawn"
    )
    if parser.parse_args().forest:
        run_forest_respawn()
    else:
        run()
