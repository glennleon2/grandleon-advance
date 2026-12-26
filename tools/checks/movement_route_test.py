"""Check held diagonal movement on the actual GBA cartridge.

Each case cold-boots a native FRAM scene-entry fixture and uses ordinary GBA
buttons. Only serialized scene/story/pose metadata and journal checksums change;
game WRAM, actor positions, event PCs and video memory are never written. The
source-clear Castle floor isolates movement cadence from walls and encounters.
This is a movement fixture, not an uninterrupted story traversal.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import struct

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
import extract_opening_assets as opening
from early_scene_test import SceneFixture, SceneProbe, make_real_seed, prepare_save
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle, gba_mask

UP, DOWN, LEFT, RIGHT, RUN = 64, 128, 32, 16, 2
SCENE = 120
FLOOR = (528, 464, 624, 560)  # Original map pixels, exclusive right/bottom.
UPDATES = 32
FRAME_CYCLES = 280896


@dataclass(frozen=True)
class MovementCase:
    label: str
    dx: int
    dy: int
    run: bool
    facing: int  # Original raw U,D,L,R =0,1,2,3.

    @property
    def keys(self):
        return (
            (RIGHT if self.dx > 0 else LEFT)
            | (DOWN if self.dy > 0 else UP)
            | (RUN if self.run else 0)
        )

    @property
    def expected_facing(self):
        horizontal = 3 if self.dx > 0 else 2
        vertical = 1 if self.dy > 0 else 0
        return self.facing if self.facing in (horizontal, vertical) else horizontal

    @property
    def fixture(self):
        return SceneFixture(
            "diagonal-" + self.label,
            SCENE,
            544 if self.dx > 0 else 608,
            480 if self.dy > 0 else 544,
            facing=self.facing,
            story=18,
            previous_scene=497,
            era=1,
        )


CASES = tuple(
    MovementCase(("run-" if run else "walk-") + label, dx, dy, run, facing)
    for run in (False, True)
    for label, dx, dy, facing in (
        ("up-right", 1, -1, 0),
        ("up-left", -1, -1, 2),
        ("down-right", 1, 1, 3),
        ("down-left", -1, 1, 1),
    )
) + (MovementCase("walk-down-left-turn-from-up", -1, 1, False, 0),)


def source_floor_proof():
    """Require genuinely open original tiles, without duplicating slope math."""
    rom = opening.read_rom()
    width, height, shape, plane, flags, _ = opening.maps.scene_props(rom, SCENE)
    left, top, right, bottom = FLOOR
    tiles = []
    for y in range(top // 16, bottom // 16):
        for x in range(left // 16, right // 16):
            index = y * width + x
            if not (shape[index] == 0 and plane[index] == 1 and not flags[index] & 9):
                raise AssertionError(f"Original Castle tile {(x, y)} is not ordinary plane1 floor")
            tiles.append((x, y, shape[index], plane[index], flags[index]))
    for case in CASES:
        fixture = case.fixture
        speed = 2 if case.run else 1
        for step in range(UPDATES + 1):
            x, y = fixture.x + step * case.dx * speed, fixture.y + step * case.dy * speed
            if not (left <= x - 7 and x + 7 < right and top <= y - 8 and y < bottom):
                raise AssertionError(f"{case.label} leaves its source-clear foot-probe rectangle")
    for exit in opening.maps.scene_exits(rom, SCENE):
        x, y = exit["pos"]
        w, h = exit["size"]
        if x < right and x + w > left and y < bottom and y + h > top:
            raise AssertionError("Source movement rectangle overlaps an original exit")
    return dict(
        rom_sha256=hashlib.sha256(rom).hexdigest(),
        scene=SCENE,
        rectangle=list(FLOOR),
        map_tiles=[width, height],
        source_tiles=tiles,
        property_requirement="shape0, plane1, no ignore-plane or door flag",
        scope="Original map floor only; live control/NPC interference is checked during execution",
    )


def prepare_cases(battery):
    cases = []
    directory = ROOT / "build/test-fixtures"
    directory.mkdir(parents=True, exist_ok=True)
    for case in CASES:
        prepared, provenance = prepare_save(battery, case.fixture)
        path = directory / (case.fixture.label + ".fram")
        path.write_bytes(prepared)
        cases.append((case, prepared, dict(**provenance, path=str(path))))
    return cases


def frame_sample(
    oracle,
    probe,
    state,
    previous_frame,
    previous_snapshot,
    previous_position,
    boot_address,
    audio_address,
):
    view = oracle.opening(state)
    if state[25] != SCENE or state[5] != 0 or state[28] or view[30]:
        raise AssertionError(f"Movement fixture lost free field control: {oracle.status()}")
    # face() mirrors the actor's original raw facing to this source-addressed
    # system byte. This avoids relying on a host EventActor struct stride.
    facing = oracle.read(view[31] + 0x1600 + view[12] * 2, 1)[0] & 3
    boot = struct.unpack("<16I", oracle.read(boot_address, 64))
    audio = struct.unpack("<24I", oracle.read(audio_address, 96))
    return dict(
        ppu_frame=oracle.frame,
        snapshot=state[11],
        ppu_delta=oracle.frame - previous_frame,
        snapshot_delta=(state[11] - previous_snapshot) & 0xFFFFFFFF,
        position=list(state[6:8]),
        delta=[state[6] - previous_position[0], state[7] - previous_position[1]],
        facing=facing,
        movement_steps=state[10],
        update_cycles=state[17],
        tick_cycles=boot[10],
        audio_irq_cycles=audio[4],
        audio_vblanks=audio[11],
        audio_song=audio[1],
        audio_active=audio[2],
        control=state[28],
    )


def exercise_case(case, prepared, provenance, boot_address, audio_address):
    result = dict(
        label=case.label,
        fixture=provenance,
        held_keys=case.keys,
        expected_per_axis=2 if case.run else 1,
        expected_facing=case.expected_facing,
        pipeline_warmup=[],
        trace=[],
    )
    with GbaOracle() as oracle:
        oracle.load_battery_save(prepared)
        probe = SceneProbe(oracle, boot_address)
        probe.start_menu()
        if probe.boot()[14:16] != (1, 1):
            raise AssertionError("Cold boot did not validate and select prepared FRAM file1")
        oracle.tick(1)
        oracle.tick(0, 8)
        state = probe.clean()
        if state[25] != SCENE or state[6:8] != (case.fixture.x, case.fixture.y):
            raise AssertionError(
                f"Cold-boot Continue did not restore fixture pose: {oracle.status()}"
            )
        facing = (
            oracle.read(oracle.opening(state)[31] + 0x1600 + oracle.opening(state)[12] * 2, 1)[0]
            & 3
        )
        if facing != case.facing:
            raise AssertionError("Continue did not preserve the saved initial facing")
        previous_frame, previous_snapshot = oracle.frame, state[11]
        previous_position = state[6:8]
        result["initial"] = dict(
            ppu_frame=oracle.frame,
            snapshot=state[11],
            position=list(previous_position),
            facing=facing,
        )
        # Deliberately do not use tick(nonzero): it adds a neutral flush. Keep
        # physical input held across every video frame and inspect each newly
        # completed cartridge snapshot. Only leading pipeline latency is exempt.
        oracle.keys = gba_mask(case.keys)
        try:
            for _ in range((UPDATES + 8) * 8):
                oracle._run_one()
                state = probe.clean()
                if state[11] == previous_snapshot:
                    continue
                row = frame_sample(
                    oracle,
                    probe,
                    state,
                    previous_frame,
                    previous_snapshot,
                    previous_position,
                    boot_address,
                    audio_address,
                )
                previous_frame, previous_snapshot = oracle.frame, state[11]
                previous_position = state[6:8]
                if not result["trace"] and row["delta"] == [0, 0]:
                    result["pipeline_warmup"].append(row)
                    if len(result["pipeline_warmup"]) > 4:
                        raise AssertionError(
                            "Held diagonal input did not reach movement after four warmup snapshots"
                        )
                    continue
                result["trace"].append(row)
                expected = [
                    case.dx * result["expected_per_axis"],
                    case.dy * result["expected_per_axis"],
                ]
                if row["delta"] != expected:
                    raise AssertionError(
                        f"{case.label}: diagonal displacement {row['delta']}, expected {expected}"
                    )
                if row["facing"] != case.expected_facing:
                    raise AssertionError(
                        f"{case.label}: diagonal facing changed to {row['facing']}"
                    )
                if row["snapshot_delta"] != 1 or row["ppu_delta"] != 1:
                    raise AssertionError(
                        f"{case.label}: missed VBlank or unobserved game update: {row}"
                    )
                if len(result["trace"]) == UPDATES:
                    break
            else:
                raise AssertionError("Held movement did not complete its bounded update trace")
            result["passed"] = True
        except AssertionError as error:
            result["passed"], result["error"] = False, str(error)
        finally:
            oracle.keys = 0
        result["rom_sha256"] = oracle.system["rom_sha256"]
        result["emulator"] = oracle.system["name"]
        result["neutral_flushes_during_held_input"] = 0
        if result["trace"]:
            trace = result["trace"]
            result["metrics"] = dict(
                updates=len(trace),
                zero_movement_updates=sum(r["delta"] == [0, 0] for r in trace),
                max_ppu_delta=max(r["ppu_delta"] for r in trace),
                max_update_cycles=max(r["update_cycles"] for r in trace),
                max_tick_cycles=max(r["tick_cycles"] for r in trace),
                max_audio_irq_cycles=max(r["audio_irq_cycles"] for r in trace),
                frame_cycle_budget=FRAME_CYCLES,
            )
        return result


def run(base_save=None, prepare_only=False):
    proof = source_floor_proof()
    if prepare_only:
        if not base_save:
            raise ValueError("--prepare-only requires an existing genuine --base-save")
        cases = prepare_cases(Path(base_save).read_bytes())
        report = dict(source_floor=proof, fixtures=[p for _, _, p in cases], emulator_started=False)
        path = ROOT / "build/movement-route-fixtures.json"
    else:
        report = dict(
            source_floor=proof,
            cases=[],
            input="Continuously held ordinary GBA input; one read-only sample per completed game snapshot",
            writes="FRAM frontend mount before boot only; no live game-state or input-mailbox writes",
            scope="Nine isolated Castle open-floor movement fixtures; no wall, slope, NPC or story traversal claim",
        )
        path = ROOT / "build/movement-route-test-report.json"
        with emulator_lock(wait_seconds=60):
            symbols = GAME_SYMBOLS
            boot_address = symbol(symbols, "g_boot_debug")
            audio_address = symbol(symbols, "g_audio_debug")
            battery = Path(base_save).read_bytes() if base_save else make_real_seed(boot_address)[0]
            for case, prepared, provenance in prepare_cases(battery):
                result = exercise_case(case, prepared, provenance, boot_address, audio_address)
                report["cases"].append(result)
                path.write_text(json.dumps(report, indent=2) + "\n")
                if not result["passed"]:
                    raise AssertionError(result["error"] + "; partial trace: " + str(path))
    path.write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(
            dict(
                report=str(path),
                fixtures=len(report.get("fixtures", report.get("cases", []))),
                completed_updates=sum(len(c["trace"]) for c in report.get("cases", [])),
                emulator_started=not prepare_only,
            ),
            indent=2,
        )
    )
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--base-save",
        type=Path,
        help="A genuine native FRAM save produced by the controller save UI",
    )
    parser.add_argument(
        "--prepare-only",
        action="store_true",
        help="Validate source floor and prepare FRAM fixtures without an emulator",
    )
    args = parser.parse_args()
    run(args.base_save, args.prepare_only)
