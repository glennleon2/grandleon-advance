"""Check Marle's real join/candy path during the complete controller replay."""

import json
from pathlib import Path
import struct
import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
import gba_route_test as replay
from gba_oracle import GbaOracle
from field_animation_route_test import party_pose
from emulator_test import symbol
from cutscene_animation_probe import CutsceneAnimationProbe

ROOT = Path(__file__).resolve().parents[2]
observations = []
choice_observations = []
choice_checks = 0
choice_seen = {stage: set() for stage in ("prelude", "options-typing", "options")}
cutscene_animation = None


def video_pixel(oracle, x, y):
    """Read one RGB pixel from the actual core callback, without running it."""
    width, height, pitch, raw = oracle.video
    assert 0 <= x < width and 0 <= y < height
    if oracle.pixel_format == 1:
        b, g, r = raw[y * pitch + x * 4 : y * pitch + x * 4 + 3]
        return r, g, b
    at = y * pitch + x * 2
    value = int.from_bytes(raw[at : at + 2], "little")
    if oracle.pixel_format == 2:
        return (value >> 11) * 255 // 31, ((value >> 5) & 63) * 255 // 63, (value & 31) * 255 // 31
    return (
        ((value >> 10) & 31) * 255 // 31,
        ((value >> 5) & 31) * 255 // 31,
        (value & 31) * 255 // 31,
    )


def cursor_pixels(oracle, y):
    """The native 4x5 arrow's body/shadow pattern, not a screenshot match."""
    body, shadow = [], []
    for row, width in enumerate((1, 2, 3, 2, 1)):
        body.extend(video_pixel(oracle, 33 + col, y + row) for col in range(width))
        shadow.append(video_pixel(oracle, 33 + width, y + row))
    present = (
        len(set(body)) == len(set(shadow)) == 1
        and body[0] != shadow[0]
        and sum(body[0]) > sum(shadow[0])
    )
    return dict(
        present=present, body=list(body[0]), shadow=list(shadow[0]), bounds=[33, y, 37, y + 5]
    )


class ObservedOracle(GbaOracle):
    def __init__(self, *args, **kwargs):
        global cutscene_animation
        super().__init__(*args, **kwargs)
        symbols = GAME_SYMBOLS
        self.cutscene_probe = CutsceneAnimationProbe(symbols)
        cutscene_animation = self.cutscene_probe
        self.choice_debug = symbol(symbols, "g_dialogue_debug")
        self.choice_text = symbol(symbols, "last_dialogue")
        self.choice_closing = symbol(symbols, "dialogue_closing")
        self.choice_band = symbol(symbols, "dialogue_band")
        self.choice_stable = None
        self.choice_stable_frames = 0
        self.choice_captured = set()

    def _run_one(self):
        super()._run_one()
        self.observe_choices()
        probe = getattr(self, "cutscene_probe", None)
        if probe is not None:
            try:
                state = self.state()
            except RuntimeError:
                return
            probe.observe(self, state)

    def observe_choices(self):
        global choice_checks
        # Opening snapshots and the cached text guard the interval in which
        # the previous message closes while a new source page already exists.
        # No live pointers, event state, or graphics memory are changed.
        try:
            state = self.state()
        except RuntimeError:
            return
        if state[25] != 439 or not state[28] & 256:
            self.choice_stable = None
            self.choice_stable_frames = 0
            return
        opening = self.opening(state)
        index = opening[13]
        if index not in (41, 43):
            return
        debug = struct.unpack("<9I", self.read(self.choice_debug, 36))
        if debug[0] != 0x474C4443:
            return
        if self.read(self.choice_closing, 1)[0] or not self.read(self.choice_band, 1)[0]:
            self.choice_stable = None
            self.choice_stable_frames = 0
            return
        text = self.read(opening[26], opening[27]).decode("ascii", "replace")
        cached = (
            self.read(self.choice_text, opening[27] + 1)
            .split(b"\0", 1)[0]
            .decode("ascii", "replace")
        )
        if text != cached:
            self.choice_stable = None
            self.choice_stable_frames = 0
            return
        options = "Yes." in text or "Sure." in text
        # These counters describe the prepared render, which can lead the
        # completed mailbox snapshot's typing bit by one VBlank.
        complete = debug[6] == debug[7]
        stage = "options" if options and complete else "options-typing" if options else "prelude"
        check = dict(
            index=index,
            frame=self.frame,
            stage=stage,
            text=text,
            original_end=debug[1],
            view_offset=debug[4],
            next_offset=debug[5],
            typed_count=debug[6],
            typed_done=debug[7],
            choice_page=bool(debug[8]),
            cursor_y=None if debug[2] == 0xFFFFFFFF else debug[2],
            shown=bool(debug[3]),
        )
        assert bool(debug[8]) == options, check
        if not options or not complete:
            assert not debug[3], check
            if not options:
                assert debug[2] == 0xFFFFFFFF, check
        else:
            assert debug[2] != 0xFFFFFFFF and debug[3], check
        choice_checks += 1
        if options and not complete:
            choice_seen["options-typing"].add(index)
        # The prepared page can lead displayed video by one frame. Require
        # two subsequent stable complete snapshots before testing its pixels.
        stable = (index, debug[1], debug[4], text, complete, debug[3])
        if stable == self.choice_stable:
            self.choice_stable_frames += 1
        else:
            self.choice_stable = stable
            self.choice_stable_frames = 1
        if not complete or self.choice_stable_frames < 3:
            return
        if options:
            check["pixels"] = cursor_pixels(self, debug[2] + 1)
            assert check["pixels"]["present"], check
            choice_seen["options"].add(index)
        else:
            # Narrative continuation lines are indented past x33, leaving
            # this exact cursor area empty even after their text is complete.
            check["pixels"] = [cursor_pixels(self, 126 + line * 8) for line in (1, 2)]
            assert not any(p["present"] for p in check["pixels"]), check
            choice_seen["prelude"].add(index)
        key = (index, stage, debug[1], debug[4])
        if key in self.choice_captured:
            return
        self.choice_captured.add(key)
        path = ROOT / "build/previews" / f"emulator-marle-choice-{index}-{stage}-{debug[4]}.png"
        super().screenshot(path)
        check["image"] = str(path)
        choice_observations.append(check)

    def screenshot(self, path):
        result = super().screenshot(path)
        label = Path(path).stem.removeprefix("emulator-")
        if label in ("marle-joins", "candy-wait", "candy-finished", "telepod-introduction"):
            pose = party_pose(self)
            pose["label"] = label
            observations.append(pose)
            if label == "candy-finished":
                assert len(pose["actors"]) == 2, "Candy return lost Marle"
                lead, marle = pose["actors"]
                assert max(abs(a - b) for a, b in zip(lead["foot"], marle["foot"])) < 32, pose
                # Original route-candy-finished WRAM: Marle0C00/01=30/20.
                assert marle["priority"] == [0x30, 0x20], pose
        return result


if __name__ == "__main__":
    replay.GbaOracle = ObservedOracle
    captures = {
        "marle-joins",
        "candy-wait",
        "candy-finished",
        "telepod-introduction",
        "sleeping",
        "curtain-closed",
        "curtain-open",
        "time-tunnel-opening",
        "time-tunnel-full",
        "time-tunnel-closing",
        "canyon-arrival",
        "blue-imp-battle",
        "blue-imp-hit",
        "blue-imp-party-approach",
        "blue-imp-party-windup",
        "blue-imp-party-strike",
        "blue-imp-party-hit-reaction",
        "blue-imp-party-return",
        "blue-imp-enemy-strike",
        "blue-imp-enemy-dissolve",
        "blue-imp-victory",
    }
    result = replay.run(False, captures)
    assert any(p["label"] == "candy-finished" for p in observations)
    assert all(ids == {41, 43} for ids in choice_seen.values()), choice_seen
    cutscene_report = cutscene_animation.finish()
    report = dict(
        rom_sha256=result["rom_sha256"],
        route_checks=len(result["checks"]),
        party=observations,
        choice_checks=choice_checks,
        choice_pages=choice_observations,
        choice_seen={stage: sorted(ids) for stage, ids in choice_seen.items()},
        cutscene_animation=cutscene_report,
        input="Uninterrupted ordinary New Game/controller replay; live state read only",
        scope="Join, actual candy sequence and Telepod/first battle route; Gato start uses a separate prepared-FRAM fixture",
    )
    (ROOT / "build/animation-story-test-report.json").write_text(
        json.dumps(report, indent=2) + "\n"
    )
    print(json.dumps(report, indent=2))
