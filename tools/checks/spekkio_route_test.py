"""Earn Spekkio's original three-lap magic unlock with ordinary controls.

One explicit FRAM fixture prepares the room entry before boot. Afterwards,
all coordinates, flags, learned techs and event PCs are read-only observations;
the original event program owns every gameplay mutation.
"""

from __future__ import annotations
import json

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from checkpoints import SceneFixture, prepare_named_save
from early_scene_test import SceneProbe, prepare_save
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from cathedral_dungeon_route_test import FieldNavigator

A, UP, DOWN = 1, 64, 128


class SpekkioRoute:
    def __init__(self, o):
        self.o = o
        self.p = SceneProbe(o, symbol(GAME_SYMBOLS, "g_boot_debug"))
        self.records = []
        self.dialogues = []
        self.choices = []
        self.nav = FieldNavigator(o, self.p, interrupt=self.interrupt)

    def record(self, label):
        s = self.p.clean()
        v = self.o.opening(s)
        vm = v[31]
        record = dict(
            label=label,
            scene=s[25],
            position=list(s[6:8]),
            frame=s[2],
            story=v[2],
            magic=self.o.read(vm + 0x4000 + 0x1E0, 1)[0],
            learned=list(self.o.read(vm + 0x2830, 7)),
            circles=list(self.o.read(vm + 0x4200 + 18, 12)[::2]),
            control=v[28],
            dialogue=v[13] if s[28] & 256 else None,
        )
        self.records.append(record)
        print(json.dumps(record), flush=True)
        return record

    def settle(self, limit=6000):
        for _ in range(limit):
            s = self.p.clean()
            v = self.o.opening(s)
            vm = v[31]
            if self.o.read(vm + 0x117, 1)[0] & 1:
                raise AssertionError("Unexpected practice battle; the replay only earns magic")
            if s[28] & 256:
                text = self.p.dialogue()
                if text and (not self.dialogues or self.dialogues[-1] != text):
                    self.dialogues.append(text)
                # Decline optional practice after earning magic.
                if v[13] in (0x98, 0x9A) and s[28] & 0x10000:
                    self.decline_practice()
                self.p.confirm_page()
            elif not s[28] & 1 and v[28] & 1:
                # Invoking an interaction and its first lock/text visit can
                # straddle a prepared video frame. Require the neutral
                # settling interval to remain controllable as well.
                self.o.tick(0, 16)
                after = self.p.clean()
                if not after[28] & 257 and self.o.opening(after)[28] & 1:
                    return
            else:
                self.o.tick(0)
        raise AssertionError(f"Spekkio did not return field control: {self.o.status()}")

    def decline_practice(self):
        self.o.tick(0, 120)
        before = self.o.opening()[15]
        # C4's0B operand selects absolute source lines2/3;
        # No is line3, not a zero-based choice index1.
        if before != 3:
            self.o.tick(DOWN)
            self.o.tick(0)
        s = self.p.clean()
        v = self.o.opening(s)
        self.choices.append(
            dict(
                frame=s[2],
                scene=s[25],
                position=list(s[6:8]),
                dialogue=v[13],
                before=before,
                selected_line=v[15],
            )
        )

    def interrupt(self):
        if self.p.clean()[28] & 257:
            self.settle()
            return True
        return False

    def talk(self):
        self.nav.goto(120, 184, tolerance=2)
        self.o.tick(UP, 2)
        self.o.tick(0)
        self.o.tick(A)
        self.o.tick(0)
        self.settle()

    def run(self):
        self.p.start_menu()
        self.o.tick(A)
        self.o.tick(0, 40)
        self.earn_magic()

    def earn_magic(self, entry_label="prepared-entry"):
        self.settle()
        start = self.record(entry_label)
        assert start["scene"] == 465 and start["magic"] & 7 == 0
        self.talk()
        self.record("clockwise-instructions")
        # Original invisible trigger tiles: obj16(5,13),17(1,12),
        # 18(5,3),19(13,7),20(9,15). Opcode8B places their feet at
        # tile*16+(8,16). The left center lies inside a diagonal wall tile;
        # walk within the source touch box (abs(dx)<15,abs(dy)<13),
        # rather than asking the terrain navigator to enter the wall.
        # Avoid the actual exit80..95,240..255.
        self.nav.goto(112, 224, tolerance=1)
        self.nav.goto(88, 224, tolerance=1)
        self.o.tick(0, 24)
        self.record("start-marker")
        for lap in range(1, 4):
            for x, y in (
                (30, 196),
                (88, 64),
                (216, 128),
                (152, 256),
                (136, 224),
                (112, 224),
                (88, 224),
            ):
                self.nav.goto(x, y, tolerance=1, updates=6000)
                self.o.tick(0, 24)
                assert self.p.clean()[25] == 465, "Circle route must remain in Spekkio room"
            mark = self.record(f"lap-{lap}")
            expected = [lap + 1 if lap < 3 else 0] + [lap] * 4
            assert mark["circles"][:5] == expected, (
                f"Original wall-trigger sequence did not reach lap{lap}: {mark}"
            )
        self.talk()
        self.settle()
        end = self.record("magic-earned")
        assert end["magic"] & 7 == 7 and end["learned"][:3] == [3, 3, 3], end
        assert end["control"] == 1 and not self.p.clean()[28] & 257
        self.o.screenshot(ROOT / "build/previews/spekkio-magic-earned.png")


def run():
    seed, provenance = prepare_named_save("end-of-time")
    prepared, entry = prepare_save(
        seed, SceneFixture("spekkio-entry", 465, 120, 224, 0, 66, 464, 31, 16, 2)
    )
    provenance["entry"] = entry
    with emulator_lock(wait_seconds=240), GbaOracle(directory=ROOT / "build/oracle/spekkio") as o:
        o.load_battery_save(prepared)
        route = SpekkioRoute(o)
        report = dict(
            passed=False,
            provenance=provenance,
            **o.system,
            writes="Prepared FRAM mounted before boot; controller input only afterwards",
            scope="Isolated original Spekkio instructions, three clockwise laps and magic unlock",
        )
        try:
            route.run()
            report["passed"] = True
        except Exception as error:
            report["error"] = str(error)
            try:
                route.record("failure")
                o.screenshot(ROOT / "build/previews/spekkio-failure.png")
            except Exception as capture_error:
                report["capture_error"] = str(capture_error)
            raise
        finally:
            report.update(
                records=route.records,
                dialogues=route.dialogues,
                navigation=route.nav.trace,
                choices=route.choices,
                native_layout=route.nav.layout,
                final=o.status(),
            )
            (ROOT / "build/spekkio-route-test-report.json").write_text(
                json.dumps(report, indent=2) + "\n"
            )
        print(json.dumps(dict(passed=True, rom_sha256=o.system["rom_sha256"])), flush=True)
        return report


if __name__ == "__main__":
    run()
