"""Actual GBA tile-animation and party-entry regressions.

Cold boots checked native FRAM fixtures; only serialized entry/story/roster
metadata is prepared. All live game/graphics memory is read only. This is
isolated scene and battle-start coverage, not a claim of a complete Gato fight.
"""

from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import struct

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from early_scene_test import (
    edit_save_body,
    SceneFixture,
    SceneProbe,
    prepare_save,
    records,
    A,
)
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from test_gba_video import NativeVideo
from map_animation_route_test import patch_frame, tile_phases
from extract_assets import read_rom


def frame_at(durations, tick):
    tick %= sum(durations)
    for index, duration in enumerate(durations):
        if tick < duration:
            return index
        tick -= duration
    raise AssertionError("Invalid animation duration table")


def fixture_save(seed, fixture, party=False):
    save, provenance = prepare_save(seed, fixture)
    if party:
        save = bytearray(save)
        # Codec:32 metadata +512 globals +64 names, then source2000..2FFF.
        with edit_save_body(save) as body:
            body[32 + 0x55] = 0x92
            body[32 + 512 + 64 + 0x981] = 1
            body[32 + 512 + 64 + 0x982] = 0x80
        save = bytes(save)
        assert len(records(save)) == 1
        provenance["changed_spans"].append("serialized joined-Marle flag and active party roster")
        provenance["fixture_battery_sha256"] = hashlib.sha256(save).hexdigest()
    return save, provenance


def party_pose(o):
    state = o.state()
    view = o.opening(state)
    vm = view[31]
    slots = o.read(vm + 0x197, 6)[::2]
    actors = []
    for slot in slots:
        if slot & 128:
            continue
        actor = slot // 2
        x, y = struct.unpack("<HH", o.read(vm + 0x1800 + slot, 2) + o.read(vm + 0x1880 + slot, 2))
        actors.append(
            dict(
                actor=actor,
                foot=[x, y],
                animation=o.read(vm + 0x1680 + slot, 1)[0],
                active=o.read(vm + 0x0F00 + slot, 1)[0],
                priority=list(o.read(vm + 0x0C00 + slot, 2)),
            )
        )
    return dict(scene=state[25], mode=state[5], control=state[28], actors=actors)


def boot(o, prepared, expected):
    o.load_battery_save(prepared)
    probe = SceneProbe(o, symbol(GAME_SYMBOLS, "g_boot_debug"))
    probe.start_menu()
    o.tick(A)
    o.tick(0, 4)
    assert probe.clean()[25] == expected
    return probe


def run(base_save):
    seed = Path(base_save).read_bytes()
    checks = []
    results = []

    def check(value, label):
        if not value:
            raise AssertionError(label)
        checks.append(label)

    with emulator_lock(wait_seconds=60):
        NativeVideo.setUpClass()
        catalog = NativeVideo.data("ct_gba_scenes")
        scenes = json.loads((ROOT / "build/generated/opening-assets-manifest.json").read_text())[
            "scenes"
        ]
        anim_debug = symbol(GAME_SYMBOLS, "g_background_animation_debug")
        prepared, provenance = fixture_save(
            seed, SceneFixture("fair-flags", 439, 392, 111, story=8, era=0)
        )
        phases = tile_phases(read_rom(), 439, 512)
        with GbaOracle() as o:
            probe = boot(o, prepared, 439)
            native = catalog[next(i for i, s in enumerate(scenes) if s["id"] == 439)]
            tracks = NativeVideo.data(native[15])
            check(len(tracks) > 0, "Fair contains original animated tile tracks")
            samples = []
            changed = set()
            previous = {}
            flag_views = []
            for tick in range(100):
                o.tick(0)
                clock = struct.unpack("<4I", o.read(anim_debug, 16))[0]
                row = []
                for ti, (
                    pixels,
                    destinations,
                    durations,
                    count,
                    frames,
                    drivers,
                    first_count,
                ) in enumerate(tracks):
                    words = NativeVideo.data(pixels)
                    dest = NativeVideo.data(destinations)
                    durs = NativeVideo.data(durations)
                    # Snapshot describes the prepared frame. Video/VRAM may
                    # still be the preceding present; both phases are exact.
                    allowed = []
                    for lag in (0, 1, 2):
                        tick = max(0, clock - lag)
                        frame = (
                            patch_frame(phases[tick], drivers, first_count, frames)
                            if drivers[0]
                            else frame_at(durs, tick)
                        )
                        allowed.append(
                            b"".join(
                                struct.pack("<I", w)
                                for w in words[frame * count * 8 : (frame + 1) * count * 8]
                            )
                        )
                    actual = b"".join(o.read(0x06000000 + d * 32, 32) for d in dest)
                    check(
                        actual in allowed,
                        f"Fair update{tick}/track{ti}: actual VRAM matches original frame payload",
                    )
                    digest = hashlib.sha256(actual).hexdigest()
                    if ti in previous and previous[ti] != digest:
                        changed.add(ti)
                    previous[ti] = digest
                    row.append(digest)
                samples.append(dict(clock=clock, tracks=row))
                if tick in (0, 8, 16, 24):
                    o.screenshot(ROOT / "build/previews" / f"emulator-fair-flags-{tick}.png")
                    _, _, pitch, raw = o.video
                    bpp = 4 if o.pixel_format == 1 else 2
                    # Red/white banner above the candy counter. Actors are
                    # outside this rectangle in the stationary fixture.
                    flag_views.append(
                        b"".join(
                            raw[y * pitch + 156 * bpp : y * pitch + 192 * bpp]
                            for y in range(26, 52)
                        )
                    )
            check(
                len(changed) == len(tracks), "Every Fair tile track visibly advances in native VRAM"
            )
            flag_changes = sum(
                flag_views[0][i : i + bpp] != flag_views[1][i : i + bpp]
                for i in range(0, len(flag_views[0]), bpp)
            )
            check(
                flag_changes >= 4, "Original banner pixels visibly animate in the actual GBA frame"
            )
            # A full-screen field menu pauses the scene clock and reopening
            # rebuilds VRAM at the retained phase, rather than resetting flags.
            o.tick(8)
            o.tick(0, 4)
            before = struct.unpack("<4I", o.read(anim_debug, 16))[0]
            o.tick(0, 40)
            check(
                struct.unpack("<4I", o.read(anim_debug, 16))[0] == before,
                "Field menu pauses background animation",
            )
            o.tick(2)
            o.tick(0, 4)
            check(
                struct.unpack("<4I", o.read(anim_debug, 16))[0] > before,
                "Closing the menu resumes background animation",
            )
            results.append(
                dict(
                    scene=439,
                    fixture=provenance,
                    tracks=len(tracks),
                    samples=samples,
                    visible_flag_changed_pixels=flag_changes,
                )
            )
            identity = o.system
        for scene, x, y in ((6, 128, 180), (439, 392, 335), (5, 392, 736)):
            prepared, provenance = fixture_save(
                seed, SceneFixture(f"marle-entry-{scene}", scene, x, y, story=8, era=0), True
            )
            with GbaOracle() as o:
                probe = boot(o, prepared, scene)
                initial = party_pose(o)
                check(len(initial["actors"]) == 2, f"Scene{scene}: Marle is an active party member")
                lead, marle = initial["actors"]
                check(
                    max(abs(a - b) for a, b in zip(lead["foot"], marle["foot"])) <= 32,
                    f"Scene{scene}: follower starts at the actual arrival, not map origin",
                )
                trace = []
                for keys, frames in ((32, 20), (0, 20), (16, 20), (0, 20)):
                    o.tick(keys, frames)
                    probe.clean()
                    pose = party_pose(o)
                    trace.append(pose)
                    lead, marle = pose["actors"]
                    check(
                        max(abs(a - b) for a, b in zip(lead["foot"], marle["foot"])) <= 64 * 16,
                        f"Scene{scene}: Marle follows within the original delayed trail",
                    )
                if scene == 6:
                    # Ordinary approach to Gato, then confirm the original
                    # song/challenge dialogue once its typewriter is complete.
                    state = o.state()
                    o.tick(16 if state[6] < 136 else 32, abs(state[6] - 136))
                    state = o.state()
                    o.tick(64, max(0, state[7] - 170))
                    o.tick(A)
                    for at in range(1000):
                        if o.state()[5] == 5:
                            break
                        if probe.dialogue():
                            probe.confirm_page()
                        else:
                            o.tick(0)
                    check(
                        o.state()[5] == 5,
                        f"Gato challenge reaches native battle start without offscreen catch-up: {o.status()}",
                    )
                    battle = party_pose(o)
                    lead, marle = battle["actors"]
                    check(
                        max(abs(a - b) for a, b in zip(lead["foot"], marle["foot"])) < 100 * 16,
                        "Gato battle formation keeps Marle beside the actual party",
                    )
                    o.tick(0, 3)
                    o.screenshot(ROOT / "build/previews/emulator-gato-marle-battle-start.png")
                    trace.append(battle)
                results.append(dict(scene=scene, fixture=provenance, initial=initial, trace=trace))
        report = dict(
            checks=checks,
            check_count=len(checks),
            cases=results,
            rom_sha256=identity["rom_sha256"],
            source="Actual mGBA controller execution and read-only VRAM/source coordinate mirrors",
            scope="Fair tile updates/menu pause, three two-party arrivals and Gato battle start; no complete Gato fight claim",
        )
        path = ROOT / "build/field-animation-test-report.json"
        path.write_text(json.dumps(report, indent=2) + "\n")
        print(
            json.dumps(
                dict(
                    passed=True,
                    checks=len(checks),
                    report=str(path),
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
