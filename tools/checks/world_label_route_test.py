"""Verify world labels using real GBA video and explicit FRAM scene fixtures.

Scene metadata is prepared from an ordinary controller-created save, using the
same checksummed codec as early_scene_test. The year reveal is earned through
the original residence conversation and saved through ordinary controls. Only
the frontend save chip is mounted before cold boot; live game/video memory is
read-only. This does not claim an uninterrupted route between the fixtures.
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
    A,
    START,
    SceneFixture,
    SceneProbe,
    prepare_save,
    records,
    stand_on_save_point,
)
from emulator_test import ROOT, emulator_lock, symbol
from extract_assets import read_rom
from extract_world_labels import decode_label_font
from make_small_font import GLYPHS
from gba_oracle import GbaOracle

RIGHT, LEFT, DOWN = 16, 32, 128


LABEL_ROWS = 12  # CT_WORLD_LABEL_ROWS in src/world/world_labels.h


def name_width(text):
    """Width of a name in the overworld's own font (C2:60E6)."""
    advances = decode_label_font(read_rom())["advances"]
    return sum(advances[ord(c) - 32] for c in text)


def placard_width(text):
    """Width of the year placard around text in the window font."""
    return sum(len(GLYPHS[c][0]) + 1 for c in text) - 1 + 14


def enabled_objects(o, palette):
    result = []
    for index, (a0, a1, a2, _) in enumerate(struct.iter_unpack("<4H", o.read(0x07000000, 1024))):
        if not a0 & 0x100 and a0 & 0x200:
            continue
        if a2 >> 12 != palette:
            continue
        x, y = a1 & 511, a0 & 255
        result.append(
            dict(
                index=index,
                x=x - 512 if x >= 256 else x,
                y=y - 256 if y >= 160 else y,
                tile=a2 & 1023,
                shape=a0 >> 14,
                size=a1 >> 14,
            )
        )
    return result


def object_pixels(o, obj):
    """Decode the native 64x32/4bpp/1D OBJ without changing video state."""
    if (obj["shape"], obj["size"]) != (1, 3):
        raise AssertionError(f"Unexpected label OBJ shape: {obj}")
    data = o.read(0x06010000 + obj["tile"] * 32, 32 * 32)
    return [
        ((data[(y // 8 * 8 + x // 8) * 32 + (y & 7) * 4 + (x & 7) // 2] >> ((x & 1) * 4)) & 15)
        for y in range(32)
        for x in range(64)
    ]


def global_year_flag(o):
    return o.read(o.opening()[31] + 0x4000 + 0x1F6, 1)[0]


def run(base_save):
    checks, captures, fixtures = [], [], []

    def check(value, message):
        if not value:
            raise AssertionError(message)
        checks.append(message)

    with emulator_lock(wait_seconds=60):
        boot_address = symbol(GAME_SYMBOLS, "g_boot_debug")
        seed = Path(base_save).read_bytes()

        def open_fixture(battery, fixture):
            prepared, provenance = prepare_save(battery, fixture)
            fixtures.append(provenance)
            o = GbaOracle()
            try:
                o.load_battery_save(prepared)
                p = SceneProbe(o, boot_address)
                p.start_menu()
                check(
                    p.boot()[14:16] == (1, 1),
                    fixture.label + ": cold boot selects the prepared file1",
                )
                o.tick(A)
                o.tick(0, 2)
                check(
                    p.clean()[25] == fixture.scene,
                    fixture.label + ": Continue restores the intended scene",
                )
                return o, p
            except BaseException:
                o.close()
                raise

        def capture(o, p, label, **extra):
            o.tick(0, 2)
            state, opening = p.clean(), o.opening()
            path = ROOT / "build/previews" / ("emulator-world-label-" + label + ".png")
            o.screenshot(path)
            result = dict(
                label=label,
                path=str(path),
                scene=state[25],
                position=list(state[6:8]),
                camera=list(opening[10:12]),
                name_objects=enabled_objects(o, 14),
                date_objects=enabled_objects(o, 15),
                year_flag=global_year_flag(o),
                frame=o.frame,
                **extra,
            )
            captures.append(result)
            return result

        def check_name(o, name, label):
            o.tick(0, 2)
            state, opening = o.state(), o.opening()
            objects = enabled_objects(o, 14)
            width = name_width(name)
            expected_x = state[6] - opening[10] - width // 2
            expected_y = state[7] - opening[11] - 48
            check(
                len(objects) == (width + 63) // 64,
                label + ": the name's width selects the expected OBJ pieces",
            )
            for i, obj in enumerate(objects):
                check(
                    (obj["x"], obj["y"]) == (expected_x + i * 64, expected_y),
                    label
                    + f": piece{i} follows the centered player anchor 48 pixels above the feet",
                )
                pixels = object_pixels(o, obj)
                check(any(pixels), label + f": piece{i} contains rendered text")
                check(
                    set(pixels) <= {0, 1, 2, 3},
                    label + f": piece{i} contains only transparent, shadow, edge and text pixels",
                )
                check(
                    not any(pixels[LABEL_ROWS * 64 :]),
                    label + f": piece{i} has no frame or background below the text",
                )
            return objects

        def idle_date(o, p, label):
            # Restart the source idle timer by actual movement before timing.
            before = o.state()[6:8]
            o.tick(DOWN, 8)
            o.tick(0, 2)
            check(o.state()[6:8] != before, label + ": controller movement changes world position")
            check(not enabled_objects(o, 15), label + ": movement hides the idle year placard")
            elapsed = 0
            while not enabled_objects(o, 15) and elapsed < 140:
                o.tick(0)
                elapsed += 1
                if elapsed == 100:
                    check(
                        not enabled_objects(o, 15),
                        label + ": the date remains hidden before the 120-update idle threshold",
                    )
            check(
                110 <= elapsed <= 125, label + ": date appears after approximately 120 idle updates"
            )
            objects = enabled_objects(o, 15)
            check(bool(objects), label + ": idle date produces native palette15 objects")
            check(
                (objects[0]["x"], objects[0]["y"]) == (8, 128),
                label + ": date is at the source bottom-left inset",
            )
            check(
                any(v >= 3 for v in object_pixels(o, objects[0])),
                label + ": date uses the extracted beveled placard frame",
            )
            capture(o, p, label, idle_updates_after_movement=elapsed)
            return objects

        # These are source entrance cells. A short step remains inside the
        # same 16px cell, so the name must move with the miniature.
        present = SceneFixture("present-world", 496, 440, 272, story=3, previous_scene=1, era=0)
        o, p = open_fixture(seed, present)
        try:
            initial = check_name(o, "Crono's house", "Present entrance")
            old_world_x = initial[0]["x"] + o.opening()[10]
            capture(o, p, "present-name")
            o.tick(RIGHT, 4)
            moved = check_name(o, "Crono's house", "Present moving entrance")
            check(
                old_world_x != moved[0]["x"] + o.opening()[10],
                "The location label follows movement in map space while the camera tracks the miniature",
            )
            capture(o, p, "present-name-moved")
            date = idle_date(o, p, "present-idle-date")
            date_width = placard_width("1000 A.D.")
            check(
                len(date) == (date_width + 63) // 64,
                "1000 A.D. uses its window-font framed placard",
            )
            o.tick(LEFT, 8)
            o.tick(0, 2)
            check(not enabled_objects(o, 15), "Present date disappears when walking resumes")
            capture(o, p, "present-date-hidden")
            identity = o.system
        finally:
            o.close()

        unknown = SceneFixture("unknown-600ad-world", 497, 280, 272, previous_scene=114, era=1)
        o, p = open_fixture(seed, unknown)
        try:
            check(
                not global_year_flag(o) & 1,
                "The unlearned 600 A.D. fixture has no year-knowledge flag",
            )
            check_name(o, "Guardia Forest", "Middle Ages entrance")
            capture(o, p, "unknown-600ad-name")
            date = idle_date(o, p, "unknown-600ad-date")
            check(len(date) == 1, "Unknown year fits one native OBJ")
            # The centered question-mark placard has a32px minimum frame.
            pixels = object_pixels(o, date[0])
            check(
                not any(pixels[y * 64 + x] for y in range(32) for x in range(32, 64)),
                "Unknown 600 A.D. displays the narrow question-mark placard",
            )
        finally:
            o.close()

        residence = SceneFixture("year-reveal-residence", 114, 88, 160, era=1)
        o, p = open_fixture(seed, residence)
        try:
            check(
                not global_year_flag(o) & 1,
                "Year knowledge starts clear before the original conversation",
            )
            o.tick(A)
            o.tick(0)
            p.wait_for(lambda _: "600" in p.dialogue(), 500)
            check(o.opening()[14] == 8, "Ordinary A activates original residence object8")
            capture(o, p, "residence-year-conversation", dialogue=p.dialogue())
            for _ in range(24):
                if not p.dialogue() and global_year_flag(o) & 1:
                    break
                p.confirm_page()
                o.tick(0, 15)
            check(
                global_year_flag(o) & 1,
                "Finishing the source dialogue sets the year-knowledge flag",
            )
            check(
                not p.dialogue(),
                "The source conversation finishes and releases its dialogue window",
            )
            # Occupied file1 requires the game's ordinary overwrite prompt.
            stand_on_save_point(o)
            o.tick(START)
            o.tick(0)
            o.tick(A)
            o.tick(0)
            o.tick(A)
            o.tick(0)
            o.tick(A)
            o.tick(0)
            learned = o.battery_save()
            saved = max(records(learned), key=lambda r: r["generation"])
            check(
                saved["body"][32 + 0x1F6] & 1,
                "An ordinary field save persists the newly learned year",
            )
            path = ROOT / "build/test-fixtures/world-year-learned.fram"
            path.write_bytes(learned)
        finally:
            o.close()

        o, p = open_fixture(
            learned, SceneFixture("known-600ad-world", 497, 280, 272, previous_scene=114, era=1)
        )
        try:
            check(
                global_year_flag(o) & 1,
                "Cold-boot Continue retains year knowledge from the real conversation",
            )
            check_name(o, "Guardia Forest", "Known Middle Ages entrance")
            date = idle_date(o, p, "known-600ad-date")
            pixels = object_pixels(o, date[0])
            check(
                any(pixels[y * 64 + x] for y in range(16) for x in range(18, 60)),
                "Learned 600 A.D. displays the full year placard instead of a question mark",
            )
        finally:
            o.close()

        report = dict(
            checks=checks,
            passed=len(checks),
            captures=captures,
            fixtures=fixtures,
            rom_sha256=identity["rom_sha256"],
            emulator=identity["name"],
            video_source=identity["capture_source"],
            seed=str(Path(base_save).resolve()),
            seed_sha256=hashlib.sha256(seed).hexdigest(),
            writes="Frontend FRAM mounts before boot and ordinary controller buttons only; no live game/video memory writes",
            scope="Prepared scene-entry fixtures, actual GBA video/OAM/VRAM reads, original conversation and ordinary save; not uninterrupted travel",
        )
        path = ROOT / "build/world-label-test-report.json"
        path.write_text(json.dumps(report, indent=2) + "\n")
        print(json.dumps(report, indent=2))
        return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--base-save", type=Path, default=ROOT / "build/test-fixtures/three-files.fram"
    )
    run(parser.parse_args().base_save)
