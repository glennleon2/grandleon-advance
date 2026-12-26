"""Guard complete turn-order alignment and original movie recording bounds."""

from __future__ import annotations

from types import SimpleNamespace
from contextlib import redirect_stdout
import io
import json
import hashlib
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import toolpath  # noqa: F401
from battle_trace import battle_start, fight_end, full_order, record_snes, visible_frame_boxes
from boss_snes_reference import frame_limit
from boss_opening_compare import entry_system_memory, formation_difference
from boss_checkpoints import ROUTE
from boss_solver import BOSS_SCENES, load
from checkpoints import get_checkpoint
from checkpoint_save_audit import SLOT_SIZE, valid_slot
from extract_assets import ROOT, read_rom
import maps
from r_series_source_reference import MOVIE, SAVE_SLOT, prepare_battery
from snes_movie import Movie, find_sram
import boss_checkpoints
import boss_snes_reference
import golem_boss_source_reference


def movie_seed(movie):
    """The battery file a movie starts from; skips the test when it is not downloaded."""
    if not Path(movie).is_file():
        raise unittest.SkipTest(f"{Path(movie).name} is not downloaded")
    return find_sram(Movie(movie)).read_bytes()


class BossReference(unittest.TestCase):
    def test_blackbird_resource_fixture_changes_only_original_inventory_and_sheets_before_boot(
        self,
    ):
        reference = golem_boss_source_reference
        seed = movie_seed(reference.MOVIE)
        rom = read_rom()
        baseline = reference.prepare_battery(seed, rom)
        observed = []

        def capture(directory, movie, prepare, *args):
            prepared = prepare(seed, rom)
            observed.append(prepared)
            self.assertEqual(prepared[:0x430], seed[2 * SLOT_SIZE : 2 * SLOT_SIZE + 0x430])
            self.assertEqual(prepared[0x430:0x1FF0], baseline[0x430:0x1FF0])
            self.assertEqual(prepared[0x1FF2:], baseline[0x1FF2:])
            self.assertTrue(valid_slot(prepared, 0))
            return dict(post_boot_memory_writes=False)

        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory)
            resources = output / "resources.srm"
            resources.write_bytes(seed)
            with patch.object(reference, "record_prepared", capture):
                report = reference.record(output, resources, 2)
            self.assertEqual(len(observed), 1)
            self.assertEqual(
                report["resource_fixture"]["save_sha256"], hashlib.sha256(seed).hexdigest()
            )
            self.assertEqual(report["resource_fixture"]["copied_save_bytes"], [0, 0x430])
            damaged = bytearray(seed)
            damaged[2 * SLOT_SIZE] ^= 1
            resources.write_bytes(damaged)
            with self.assertRaises(ValueError):
                reference.record(output, resources, 2)

    def test_prepared_blackbird_save_retains_equipment_and_other_files(self):
        reference = golem_boss_source_reference
        seed = movie_seed(reference.MOVIE)
        rom = read_rom()
        prepared = reference.prepare_battery(seed, rom)
        original = seed[SLOT_SIZE : SLOT_SIZE * 2]
        allowed = set(range(0x5F3, 0x5F8)) | {0x603, 0x603 + 0xD2}
        changed = {
            offset
            for offset, (before, after) in enumerate(zip(original, prepared[:SLOT_SIZE]))
            if before != after
        }
        self.assertTrue(changed <= allowed)
        self.assertEqual(prepared[SLOT_SIZE:0x1FF0], seed[SLOT_SIZE:0x1FF0])
        self.assertEqual(prepared[0x1FF2:], seed[0x1FF2:])
        self.assertEqual(prepared[0x5F5:0x5F8], bytes((14, 23, 0)))
        self.assertTrue(valid_slot(prepared, 0))

    def test_golem_boss_uses_its_own_wing_trigger_and_summoning_script(self):
        rom = read_rom()
        objects, body = load(rom, 363)
        start = objects[21][0]
        self.assertEqual(body[start : start + 9], bytes.fromhex("83 f3 03 8b 14 14 91 00 b2"))
        trigger = body[objects[22][0] : objects[23][0]]
        self.assertIn(bytes.fromhex("16 d2 00 00 73 87 01 12 0b 19 00 6a 12 0a 10 05 65"), trigger)
        self.assertIn(bytes.fromhex("04 2a 43"), trigger)
        self.assertIn(bytes.fromhex("d8 90 c0"), trigger)
        entry = get_checkpoint("boss-golem-boss")
        self.assertEqual(entry["global"][0xD2], 0)
        self.assertEqual(BOSS_SCENES["Golem Boss"], 363)
        self.assertEqual(entry["party"], [1, 2, 3])
        self.assertEqual([step["kind"] for step in entry["steps"]], ["wait", "hold", "battle"])
        self.assertEqual(entry["steps"][1]["keys"], 128)

    def test_prepared_factory_save_preserves_resources_and_other_files(self):
        seed = movie_seed(MOVIE)
        rom = read_rom()
        prepared = prepare_battery(seed, rom)
        start = SAVE_SLOT * SLOT_SIZE
        allowed = set(range(start + 0x580, start + 0x587))
        allowed.update(range(start + 0x5F3, start + 0x5F8))
        allowed.update(start + 0x603 + offset for offset in (0, 0x58, 0x1ED))
        allowed.update(range(0x1FF0 + 2 * SAVE_SLOT, 0x1FF2 + 2 * SAVE_SLOT))
        changed = {
            offset for offset, (before, after) in enumerate(zip(seed, prepared)) if before != after
        }
        self.assertTrue(changed <= allowed)
        self.assertTrue(valid_slot(prepared, SAVE_SLOT))
        corrupted = bytearray(prepared)
        corrupted[start + 0x100] ^= 1
        self.assertFalse(valid_slot(corrupted, SAVE_SLOT))
        with self.assertRaises(ValueError):
            prepare_battery(corrupted, rom)

    def test_entry_seed_preserves_robo_until_the_original_cutscene_removes_him(self):
        with tempfile.TemporaryDirectory() as directory:
            field = Path(directory) / "field.state"
            encounter = Path(directory) / "encounter.state"
            memory = bytearray(0x20000)
            memory[0x2980:0x2983] = bytes((0, 2, 3))
            field.with_suffix(".wram").write_bytes(memory)
            metadata = dict(
                scene=230,
                rom_sha256="original",
                core_sha256="pinned",
                rom_patches=[],
                wram_sha256=hashlib.sha256(memory).hexdigest(),
            )
            field.with_suffix(".json").write_text(json.dumps(metadata))
            memory[0x117] = 1
            memory[0x2982] = 128
            encounter.with_suffix(".wram").write_bytes(memory)
            encounter.with_suffix(".json").write_text(json.dumps(metadata))
            self.assertEqual(entry_system_memory(encounter, field)[0x2980:0x2983], bytes((0, 2, 3)))
            self.assertEqual(entry_system_memory(encounter)[0x2980:0x2983], bytes((0, 2, 128)))
            with self.assertRaises(ValueError):
                entry_system_memory(encounter, encounter)
            field.with_suffix(".wram").write_bytes(bytes(0x20000))
            with self.assertRaises(ValueError):
                entry_system_memory(encounter, field)

    def test_source_movie_cache_is_invalidated_when_the_boss_roster_expands(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            movie = root / "battle-reference.ctm"
            saved = root / movie.stem
            saved.mkdir()
            previous = dict(
                complete=True,
                inputs=dict(
                    schema=3,
                    movie_sha256="digest",
                    sram_sha256="digest",
                    core_sha256="digest",
                    frames=10,
                    tracked_enemy_ids=[1],
                    excluded_enemy_ids=sorted(boss_snes_reference.EXCLUDED_IDS),
                ),
            )
            (saved / "report.json").write_text(json.dumps(previous))
            with (
                patch.object(
                    boss_snes_reference,
                    "Movie",
                    return_value=SimpleNamespace(header=["frames 10"], length=10),
                ),
                patch.object(boss_snes_reference, "find_sram", return_value=root / "save.srm"),
                patch.object(boss_snes_reference, "digest", return_value="digest"),
                patch.object(
                    boss_snes_reference, "start_oracle", side_effect=RuntimeError("recapture")
                ) as start,
            ):
                with patch.object(boss_snes_reference, "BOSS_IDS", {1}):
                    self.assertEqual(boss_snes_reference.record(movie, root, 0), previous)
                start.assert_not_called()
                with patch.object(boss_snes_reference, "BOSS_IDS", {1, 0xF8}):
                    with self.assertRaisesRegex(RuntimeError, "recapture"):
                        boss_snes_reference.record(movie, root, 0)

    def test_controller_approaches_survive_checkpoint_regeneration(self):
        with tempfile.TemporaryDirectory() as directory:
            project = Path(directory)
            for name in (
                "data/checkpoints.json",
                "data/boss_solutions.json",
                "data/checkpoint-snes-flags.json",
                "build/generated/opening-assets-manifest.json",
            ):
                destination = project / name
                destination.parent.mkdir(parents=True, exist_ok=True)
                destination.write_bytes((ROOT / name).read_bytes())
            with patch.object(boss_checkpoints, "ROOT", project), redirect_stdout(io.StringIO()):
                self.assertEqual(boss_checkpoints.main(), 0)
            generated = json.loads((project / "data/checkpoints.json").read_text())["checkpoints"]
        original = json.loads((ROOT / "data/checkpoints.json").read_text())["checkpoints"]
        managed = {boss_checkpoints.slug(name) for name in boss_checkpoints.ROSTER}
        for expected in original:
            if expected["id"].startswith("boss-") and expected["id"] not in managed:
                actual = next(row for row in generated if row["id"] == expected["id"])
                self.assertEqual(actual, expected)
        for ident in (
            "boss-heckran",
            "boss-rust-tyranno",
            "boss-slash",
            "boss-r-series",
            "boss-golem-boss",
        ):
            actual = next(row for row in generated if row["id"] == ident)
            expected = next(row for row in original if row["id"] == ident)
            for key in (
                "scene",
                "x",
                "y",
                "previous_x",
                "previous_y",
                "description",
                "steps",
                "timeout",
            ):
                self.assertEqual(actual[key], expected[key], (ident, key))

    def test_camera_feasibility_preserves_pixels_visible_on_the_source_screen(self):
        frame = dict(camera=(16, 0), rect=[(210, 260, 40, 90), (-40, -20, 30, 60)])
        self.assertEqual(visible_frame_boxes(frame, [0, 1], (0, 0, 256, 239)), [(210, 240, 40, 90)])
        frame["camera"] = (0, 0)
        frame["rect"][0] = (210, 250, 40, 90)
        self.assertEqual(visible_frame_boxes(frame, [0], (0, 0, 256, 239)), [(210, 250, 40, 90)])

    def test_source_grid_waits_for_battle_initialization_with_an_empty_first_enemy_seat(self):
        class Oracle:
            def __init__(self, _):
                self.frame = 0

            def load(self, _):
                pass

            def run(self, _):
                self.frame += 1

            def wram(self):
                data = bytearray(0x20000)
                data[0x1D12] = 128
                data[0x1D29] = 72
                if self.frame >= 2:
                    data[0xB163:0xB16E] = bytes([3, 0, 1, 2, 4, 5, 6, 7, 8, 9, 10])
                if self.frame >= 27:
                    data[0x7BFD:0x7CFD] = bytes([0xC0]) * 256
                    data[0xAF02:0xAF0A] = bytes([255, 255, 255, 209, 210, 255, 211, 255])
                return data

            def close(self):
                pass

        with patch("battle_trace.SnesOracle", Oracle):
            rows, once = record_snes(dict(state="unused"), 1)
        self.assertEqual(once["grid"], [0xC0] * 256)
        self.assertEqual(once["enemies"], [255, 255, 255, 209, 210, 255, 211, 255])
        empty = dict(feet=[(0, 0)] * 11)
        self.assertEqual(fight_end([rows[0], empty], 0, 2), 1)

    def test_giga_gaia_uses_the_source_summit_and_exit(self):
        rom = read_rom()
        route = ROUTE["Giga Gaia"]
        header = rom[0x3615B6:0x3615C4]
        self.assertEqual(int.from_bytes(header[4:6], "little"), 188)
        self.assertEqual(int.from_bytes(header[8:10], "little"), 511)
        self.assertEqual(BOSS_SCENES["Giga Gaia"], 397)
        entrance = next(
            row
            for row in maps.scene_exits(rom, route["previous_scene"])
            if row["dest"] == route["scene"]
        )
        self.assertEqual((route["x"], route["y"]), entrance["dpos"])
        self.assertEqual((route["previous_x"] * 16, route["previous_y"] * 16), entrance["pos"])

    def test_slash_phases_in_the_same_room_are_different_encounters(self):
        unarmed = dict(enemies=[0x9D] + [255] * 7)
        armed = dict(enemies=[0x9E] + [255] * 7)
        self.assertIn("Encounter formation differs", formation_difference(unarmed, armed))
        self.assertIsNone(formation_difference(armed, armed))

    def test_slash_prelude_sets_visibility_and_scatters_before_the_approach(self):
        rom = read_rom()
        objects, body = load(rom, 169)
        start = objects[11][0]
        self.assertEqual(body[start : start + 3], bytes.fromhex("83 9d 83"))
        self.assertEqual(
            body[start + 6 : start + 17], bytes.fromhex("16 a3 40 06 04 b4 10 02 91 16 a3")
        )
        prelude = body[objects[9][1] : objects[9][2]]
        self.assertIn(bytes.fromhex("65 06 a3 da"), prelude)
        row = get_checkpoint("boss-slash")
        self.assertEqual(row["global"][0xA3], 0x32)
        self.assertEqual(ROUTE["Slash"]["global"]["163"], 0x32)
        self.assertEqual(
            [step["kind"] for step in row["steps"]],
            ["wait", "hold", "wait", "hold", "encounter", "hold", "hold", "battle"],
        )

    def test_r_series_entry_follows_the_original_power_return_and_robo_visibility(self):
        rom = read_rom()
        objects, body = load(rom, 235)
        elevator = body[objects[9][1] : objects[9][2]]
        self.assertIn(bytes.fromhex("65 04 58 ad 18 e0 e6 02 1a 3b"), elevator)
        power = body[objects[10][1] : objects[10][2]]
        self.assertIn(bytes.fromhex("56 01 ed 01 56 3f 00 00"), power)
        room, code = load(rom, 230)
        for actor in range(10, 16):
            self.assertEqual(code[room[actor][0] : room[actor][0] + 2], bytes.fromhex("83 f8"))
        row = get_checkpoint("boss-r-series")
        self.assertEqual((row["scene"], row["x"], row["y"], row["facing"]), (230, 424, 960, 1))
        self.assertEqual((row["story"], row["global"][0x58], row["global"][0x1ED]), (0x3F, 0x15, 1))
        self.assertEqual(row["party"], [0, 2, 3])
        self.assertLess(len(row["steps"]), 256)
        self.assertTrue(all(step["kind"] in ("wait", "hold", "battle") for step in row["steps"]))

    def test_formation_identity_preserves_duplicate_parts_and_seats(self):
        guardian = dict(enemies=[0xD4, 255, 255, 255, 0xCF, 0xCF, 255, 255])
        missing_bit = dict(enemies=[0xD4, 255, 255, 255, 0xCF, 255, 255, 255])
        self.assertIsNotNone(formation_difference(guardian, missing_bit))
        self.assertIsNotNone(formation_difference({}, guardian))

    def test_three_pc_order_has_eleven_seats_without_padding(self):
        order = [3, 0, 6, 5, 10, 4, 1, 9, 8, 2, 7]
        self.assertTrue(full_order({"order": order}))
        rows = [{"order": [0] * 11}, {"order": [255] * 11}, {"order": order}]
        self.assertEqual(battle_start(rows, True), 27)
        self.assertEqual(battle_start(rows, False), 24)

    def test_one_pc_padded_order_and_uninitialized_records(self):
        self.assertTrue(full_order({"order": [3, 5, 0, 4] + [255] * 7}))
        for order in (
            [0] * 11,
            [255] * 11,
            [0, 1, 255, 3] + [255] * 7,
            [0, 1, 11] + [255] * 8,
            [0, 1, 1] + [255] * 8,
        ):
            with self.subTest(order=order):
                self.assertFalse(full_order({"order": order}))

    def test_declared_tail_is_recorded_after_last_input(self):
        movie = SimpleNamespace(header=["frames 25751"], length=25000)
        self.assertEqual(frame_limit(movie, 600), 26351)
        movie.length = 26000
        self.assertEqual(frame_limit(movie, 600), 26600)


if __name__ == "__main__":
    unittest.main()
