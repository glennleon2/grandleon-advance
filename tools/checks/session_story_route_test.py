"""Controller route from the prepared End of Time arrival to earned magic.

Only the named checkpoint FRAM mounted before boot prepares the entry. The
source events, terrain, party menu and original three-lap ritual own every
subsequent mutation. This fixture does not establish earned travel from New Game
to the End of Time.
"""

from __future__ import annotations

import json

import toolpath  # noqa: F401
from checkpoints import prepare_named_save
from emulator_test import ROOT, emulator_lock
from gba_oracle import GbaOracle
from spekkio_route_test import SpekkioRoute, A, UP

B = 2


class EndTimeRoute(SpekkioRoute):
    def __init__(self, o):
        super().__init__(o)
        self.menus = []
        self.return_trace = []

    def settle(self, limit=12000):
        for _ in range(limit):
            s = self.p.clean()
            v = self.o.opening(s)
            if self.o.read(v[31] + 0x117, 1)[0] & 1:
                raise AssertionError("Unexpected practice battle during magic route")
            special = s[28] >> 24
            if special:
                if special != 4:
                    raise AssertionError(
                        f"Unexpected original menu service{special}: {self.o.status()}"
                    )
                self.menus.append(dict(frame=s[2], scene=s[25], special=special, party=v[8]))
                # The prepared active roster has three legal members; B
                # accepts it and returns ownership to the source event.
                self.o.tick(B)
                self.o.tick(0, 3)
            elif s[28] & 256:
                text = self.p.dialogue()
                if text and (not self.dialogues or self.dialogues[-1] != text):
                    self.dialogues.append(text)
                if v[13] in (0x98, 0x9A) and s[28] & 0x10000:
                    self.decline_practice()
                self.p.confirm_page()
            elif not s[28] & 1 and v[28] & 1:
                self.o.tick(0, 16)
                after = self.p.clean()
                if not after[28] & 257 and self.o.opening(after)[28] & 1:
                    return
            else:
                self.o.tick(0)
        raise AssertionError(f"End of Time event did not return field control: {self.o.status()}")

    def run(self):
        self.p.start_menu()
        self.o.tick(A)
        self.o.tick(0, 40)
        self.settle()
        entry = self.record("end-of-time-arrival")
        assert entry["scene"] == 464 and not entry["magic"] & 7, entry
        for x, y in ((280, 208), (344, 256), (384, 264)):
            self.nav.goto(x, y, tolerance=2)
        # Object24's original contact function copies the main-platform
        # entrance into place. The terrain planner cannot assume that future
        # edit while finding a path, so approach its source trigger with an
        # ordinary held direction and let the native contact/event run it.
        self.o.tick(16, 40)
        self.o.tick(0, 16)
        self.record("main-platform-approach")
        self.old_man()
        self.record("old-man-arrival-explanation")
        # After the first explanation the original bridge trigger calls
        # the party back (story49->4A); talking again gives the invitation
        # next door (4A->4B). Walking straight to the locked door skips that
        # earned source milestone and cannot open it.
        if self.o.opening()[2] < 0x4A:
            self.nav.goto(408, 272, tolerance=1)
            self.settle()
            self.record("old-man-calls-back")
        self.old_man()
        instructions = self.record("old-man-instructions")
        assert instructions["story"] >= 0x4B, instructions
        # The door's coordinate object likewise copies its passable tile
        # only when the party approaches Up after the invitation.
        self.nav.goto(504, 280, tolerance=1)
        for _ in range(80):
            if self.p.clean()[25] == 465:
                break
            if self.p.clean()[28] & 257:
                self.settle()
            else:
                self.o.tick(UP)
        self.settle()
        assert self.p.clean()[25] == 465, "Original End of Time doorway must enter Spekkio room"
        self.earn_magic("earned-spekkio-entry")
        self.nav.goto(88, 224, tolerance=1)
        for _ in range(80):
            s = self.p.clean()
            v = self.o.opening(s)
            self.return_trace.append(
                dict(
                    frame=s[2],
                    scene=s[25],
                    position=list(s[6:8]),
                    flags=s[28],
                    contact=self.o.read(v[31] + 0x1EB, 1)[0],
                    exit_open=self.o.read(v[31] + 0x4200 + 14, 1)[0],
                )
            )
            if s[25] == 464:
                break
            if s[28] & 257:
                self.settle()
            else:
                self.o.tick(128)
        self.settle()
        end = self.record("end-of-time-return-with-magic")
        assert end["scene"] == 464 and end["magic"] & 7 == 7, end
        self.o.screenshot(ROOT / "build/previews/end-time-earned-magic.png")

    def old_man(self):
        self.nav.goto(472, 376, tolerance=2)
        self.o.tick(UP, 2)
        self.o.tick(0)
        self.o.tick(A)
        self.o.tick(0)
        self.settle()


def run():
    prepared, provenance = prepare_named_save("end-of-time")
    with (
        emulator_lock(wait_seconds=60),
        GbaOracle(directory=ROOT / "build/oracle/end-time-story") as o,
    ):
        o.load_battery_save(prepared)
        route = EndTimeRoute(o)
        report = dict(
            passed=False,
            provenance=provenance,
            identity=o.system,
            writes="Prepared FRAM mounted before boot; ordinary controller input only afterwards",
            scope="Prepared End of Time arrival, Old Man interaction, original doorway, earned Spekkio magic and return",
        )
        try:
            route.run()
            assert o.battery_save() == prepared, "This route must never write a battery save"
            report["passed"] = True
        except Exception as error:
            report["error"] = str(error)
            try:
                route.record("failure")
                o.screenshot(ROOT / "build/previews/end-time-story-failure.png")
            except Exception as capture_error:
                report["capture_error"] = str(capture_error)
            raise
        finally:
            report.update(
                records=route.records,
                dialogues=route.dialogues,
                menus=route.menus,
                choices=route.choices,
                return_trace=route.return_trace,
                navigation=route.nav.trace,
                native_layout=route.nav.layout,
                final=o.status(),
            )
            path = ROOT / "build/end-time-story-route-report.json"
            path.write_text(json.dumps(report, indent=2) + "\n")
        print(json.dumps(dict(passed=True, rom_sha256=o.system["rom_sha256"])), flush=True)
        return report


if __name__ == "__main__":
    run()
