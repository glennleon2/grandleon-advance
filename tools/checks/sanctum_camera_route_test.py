"""Capture the village meeting through a prepared save and ordinary buttons.

The source reference is a static DS-map reconstruction with the camera corner
from overlay 4:02136B40. It is not a live DS capture. GBA images are completed
emulator video frames; no live event, actor, camera or video state is patched.
"""

from __future__ import annotations

import toolpath  # noqa: F401

import argparse
import hashlib
import json
from pathlib import Path
import struct
from unittest.mock import patch

from PIL import Image

from checkpoints import SceneFixture, prepare_named_save
from dream_field_assets import Sources
from early_scene_test import HEADER, SceneProbe, checksum, prepare_save, records
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from gba_video import compose_preview
from cartridge import GAME
from arm_program import constants
from field_frame_audit import luminance


SCENE, MEETING_OBJECT, RELOAD_PC = 583, 16, 0x0D94


def prepared_meeting(revisit=False):
    seed, provenance = prepare_named_save("sanctum-village")
    prepared, metadata = prepare_save(
        seed,
        SceneFixture(
            "sanctum-village-meeting",
            SCENE,
            520,
            399,
            facing=0,
            story=213,
            previous_scene=576,
            previous_x=36,
            previous_y=32,
            era=3,
        ),
    )
    battery = bytearray(prepared)
    body = memoryview(battery)[HEADER : HEADER + len(records(prepared)[0]["body"])]
    system = 608
    body[system + 0xE11] &= ~8
    body[system + 0xE12] |= 8
    body[system + 0xE14] &= ~3
    if revisit:
        body[system + 0xE14] |= 1
    struct.pack_into("<I", battery, 12, checksum((battery[:12], body)))
    if len(records(battery)) != 1:
        raise AssertionError("Meeting fixture did not retain a valid save")
    return bytes(battery), dict(
        checkpoint=provenance,
        entry=metadata,
        service_changes={
            "11": "clear 08",
            "12": "set 08",
            "14": "clear 03, set 01" if revisit else "clear 03",
        },
    )


def layout():
    values = constants(
        "offsetof(EventVm, threads)",
        "sizeof(EventThread)",
        "offsetof(WorldState, camera_x)",
        "offsetof(WorldState, camera_y)",
    )
    return dict(zip(("threads", "thread_size", "camera_x", "camera_y"), values))


def capture_meeting(rom, battery, out, reload_pc=RELOAD_PC):
    symbols = rom.with_suffix(".sym")
    offsets = layout()
    world = symbol(symbols, "g_world")
    boot = symbol(symbols, "g_boot_debug")
    thread = world + offsets["threads"] + MEETING_OBJECT * offsets["thread_size"]
    profile = symbol(symbols, "g_scene_load_profile")
    rows, reload_seen, capture = [], False, None
    load_cycles = None
    with GbaOracle(rom=rom, directory=out / "emulator") as oracle:
        oracle.load_battery_save(battery)
        probe = SceneProbe(oracle, boot)
        probe.start_menu()
        oracle.tick(1)
        oracle.tick(0, 2)
        for frame in range(15000):
            state = probe.clean()
            if state[25] != SCENE:
                raise AssertionError("Meeting left scene 583")
            if load_cycles is None:
                load_cycles = list(struct.unpack("<6I", oracle.read(profile, 24)))
            pc = int.from_bytes(oracle.read(thread, 2), "little")
            brightness = oracle.read(world + 0x119, 1)[0]
            x = int.from_bytes(oracle.read(world + offsets["camera_x"], 2), "little", signed=True)
            y = int.from_bytes(oracle.read(world + offsets["camera_y"], 2), "little", signed=True)
            mean, black = luminance(oracle.video, oracle.pixel_format)
            rows.append(
                dict(
                    frame=oracle.frame,
                    pc=pc,
                    brightness=brightness,
                    camera=[x, y],
                    mean_rgb=mean,
                    black_fraction=black,
                )
            )
            reload_seen |= pc == reload_pc
            if reload_seen and pc != reload_pc and brightness >= 14:
                oracle.keys = 0
                for _ in range(3):
                    oracle._run_one()
                path = out / "meeting.png"
                oracle.screenshot(path)
                capture = str(path)
                break
            oracle.keys = 1 if probe.dialogue() and frame % 8 == 0 else 0
            oracle._run_one()
        if not capture:
            raise AssertionError("Ordinary meeting script never reached the reloaded bright view")
    report = dict(
        rom=str(rom),
        rom_sha256=hashlib.sha256(rom.read_bytes()).hexdigest(),
        reload_seen=reload_seen,
        reload_pc=reload_pc,
        scene_load_cycles=load_cycles,
        capture=capture,
        frames=rows,
        spike_candidates=[
            peak
            for before, peak, after in zip(rows, rows[1:], rows[2:])
            if peak["mean_rgb"] > max(before["mean_rgb"], after["mean_rgb"]) + 5
            and peak["mean_rgb"] > max(before["mean_rgb"], after["mean_rgb"]) * 1.5
        ],
    )
    (out / "trace.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


def source_reference(out):
    # Preserve the supplied DS palette rather than applying the port's room tones.
    with patch("dream_field_assets.room_recolour.palette", side_effect=lambda _, colors: colors):
        scene = Sources().scene(SCENE)
    video = scene["video"]
    if video["composite_error"]:
        raise AssertionError("Source reference requires lossless map composition")
    x, y = (26 - 8) * 16, (24 - 7) * 16
    pixels = compose_preview(video, scene["layers"], scene["sizes"], x, y, 256, 192)
    rgb = bytes(((color >> shift) & 31) * 255 // 31 for color in pixels for shift in (0, 5, 10))
    image = Image.frombytes("RGB", (256, 192), rgb)
    image.save(out / "ds-map-reference.png")
    image.crop((8, 20, 248, 180)).save(out / "ds-map-gba-crop.png")
    return dict(
        scene=SCENE,
        source_corner=[x, y],
        gba_corner=[x + 8, y + 20],
        source="Static supplied DS map and palette, verified DS camera placement; no actors",
        view=[256, 192],
        gba_crop=[8, 20, 240, 160],
    )


def run(before, after, out, revisit=False):
    out.mkdir(parents=True, exist_ok=True)
    battery, provenance = prepared_meeting(revisit)
    (out / "meeting.fram").write_bytes(battery)
    reference = source_reference(out)
    captures = {}
    with emulator_lock(wait_seconds=60):
        for label, rom in (("before", before), ("after", after)):
            directory = out / label
            directory.mkdir(parents=True, exist_ok=True)
            captures[label] = capture_meeting(
                rom.resolve(), battery, directory, 0x0E81 if revisit else RELOAD_PC
            )
    report = dict(
        scope=__doc__,
        fixture=provenance,
        reference=reference,
        captures={
            label: {k: v for k, v in record.items() if k != "frames"}
            for label, record in captures.items()
        },
    )
    (out / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report["captures"], indent=2))
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before", type=Path, required=True)
    parser.add_argument("--after", type=Path, default=GAME)
    parser.add_argument(
        "--out", type=Path, default=ROOT / "build/field-control-audit/sanctum-camera"
    )
    parser.add_argument("--revisit", action="store_true", help="Use the second meeting branch")
    args = parser.parse_args()
    run(args.before, args.after, args.out, args.revisit)
