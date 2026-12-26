"""Check checkpoint data contracts, malformed recipes and canonical saves."""

from __future__ import annotations

import copy
import json
import struct
import unittest
from unittest.mock import patch

import toolpath  # noqa: F401
import checkpoints as cp


class CheckpointCatalog(unittest.TestCase):
    def setUp(self):
        self.raw = json.loads(cp.CATALOG_PATH.read_text(encoding="utf-8"))

    def invalid_row(self, **changes):
        data = copy.deepcopy(self.raw)
        data["checkpoints"][0].update(changes)
        with self.assertRaises(ValueError):
            cp.validate_catalog(data)

    def test_catalog_has_existing_early_entries_and_real_battle_recipes(self):
        rows = cp.load_catalog()
        ids = {row["id"]: row for row in rows}
        expected = {
            "600ad-world": (497, 440, 216),
            "600ad-residence": (114, 88, 160),
            "600ad-market": (118, 896, 152),
            "guardia-forest": (119, 280, 735),
            "guardia-castle": (120, 504, 879),
            "queens-chamber": (122, 888, 743),
            "cathedral": (129, 128, 464),
        }
        self.assertEqual({fixture.label for fixture in cp.early_fixtures()}, set(expected))
        for fixture in cp.early_fixtures():
            self.assertEqual((fixture.scene, fixture.x, fixture.y), expected[fixture.label])
            self.assertEqual(cp.scene_fixture(fixture.label), fixture)
        for ident in ("gato", "blue-imps"):
            row = ids[ident]
            self.assertEqual(row["steps"][-1]["kind"], "battle")
            self.assertGreater(row["timeout"], sum(step["frames"] for step in row["steps"]))
            self.assertTrue(any(step["keys"] for step in row["steps"]))
        with self.assertRaises(ValueError):
            cp.get_checkpoint("missing")

    def test_metadata_and_party_reject_out_of_range_or_ambiguous_values(self):
        for changes in (
            {"scene": 65535},
            {"x": -1},
            {"y": 4096},
            {"facing": 4},
            {"story": True},
            {"rng": 256},
            {"plane": 3},
            {"timeout": 0},
            {"previous_x": 256},
            {"party": []},
            {"party": [0, 0]},
            {"party": [7]},
            {"party": [0, 1, 2, 3]},
            {"label": "bad\nlabel"},
            {"id": "Bad ID"},
            {"unknown": 1},
        ):
            with self.subTest(changes=changes):
                self.invalid_row(**changes)
        repeated = copy.deepcopy(self.raw)
        repeated["checkpoints"].append(copy.deepcopy(repeated["checkpoints"][0]))
        with self.assertRaises(ValueError):
            cp.validate_catalog(repeated)

    def test_active_and_reserve_roster_has_explicit_empty_active_seats(self):
        data = copy.deepcopy(self.raw)
        row = data["checkpoints"][0]
        row["story"] = 0x40
        row["party"], row["reserve"] = [0, 2], [3, 1]
        normalized = cp.validate_catalog(data)[0]
        self.assertEqual(
            [normalized["system"][0x2980 + i] for i in range(9)],
            [0, 2, 0x80, 3, 1, 0x80, 0x80, 0x80, 0x80],
        )
        for invalid in ([0], [3, 3], [7], [True], list(range(7))):
            row["reserve"] = invalid
            with self.subTest(reserve=invalid), self.assertRaises(ValueError):
                cp.validate_catalog(data)

    def test_cast_follows_the_story(self):
        cp.check_cast("legal", 0x40, [0, 1, 3], [2], 0)
        cp.check_cast("legal", 0xD4, [1, 2, 6], [3, 4, 5], 0)
        for reason, story, party, reserve, locks in (
            ("Robo before Proto Dome", 0x30, [0, 2, 3], [1], 0),
            ("Marle left out", 0x40, [0, 2, 3], [], 0),
            ("Crono after his death", 0xD0, [0, 1, 2], [3, 4, 5], 0),
            ("Magus while he is the enemy", 0xD3, [1, 2, 6], [3, 4, 5], 0),
            ("Marle locked but in reserve", 0x40, [0, 2, 3], [1], 0x40),
        ):
            with self.subTest(reason=reason), self.assertRaises(ValueError):
                cp.check_cast("illegal", story, party, reserve, locks)

    def test_persistent_patches_reject_bad_addresses_values_and_story_conflicts(self):
        for changes in (
            {"global": {"512": 1}},
            {"global": {"-1": 0}},
            {"system": {"16384": 1}},
            {"system": {"1": 256}},
            {"global": {"no-address": 1}},
            {"global": {"1": True}},
            {"global": {"1": 0, "0x1": 1}},
            {"global": {"0": 99}},
        ):
            with self.subTest(changes=changes):
                self.invalid_row(**changes)

    def test_input_sequences_are_bounded_and_battle_wait_is_terminal(self):
        for steps in (
            [{"kind": "unknown"}],
            [{"kind": "wait", "frames": 0}],
            [{"kind": "hold", "keys": 1024}],
            [{"kind": "wait", "frames": True}],
            [{"kind": "battle"}, {"kind": "hold", "keys": 1}],
            [{"kind": "wait", "unexpected": 1}],
        ):
            with self.subTest(steps=steps):
                self.invalid_row(steps=steps)

    def test_vehicle_recipes_reject_unbounded_or_wrong_world_state(self):
        valid = dict(kind="epoch", x=440, y=280, world=496)
        for change in (
            {"kind": "airship"},
            {"x": 1536},
            {"y": 1024},
            {"world": 497},
            {"wings": 1},
            {"riding": "yes"},
            {"unknown": 1},
        ):
            self.invalid_row(scene=496, vehicle={**valid, **change})
        self.invalid_row(scene=496, vehicle=dict(kind="dactyl", x=440, y=280, world=496))
        row = cp.get_checkpoint("epoch-world")
        self.assertEqual(row["vehicle"][0x294], 0xA0)
        self.assertEqual(row["vehicle"][0x29F] | row["vehicle"][0x2A0] << 8, 496)

    def test_normalization_does_not_mutate_source_or_share_party_and_patch_objects(self):
        before = copy.deepcopy(self.raw)
        rows = cp.validate_catalog(self.raw)
        self.assertEqual(self.raw, before)
        rows[0]["party"].append(6)
        rows[0]["global"][84] = 19
        self.assertEqual(self.raw, before)
        self.assertNotEqual(rows[1]["global"][84], 19)
        self.assertEqual(cp.load_catalog()[0]["party"], [0])

    def test_c_generation_is_reproducible_across_patch_object_order(self):
        shuffled = copy.deepcopy(self.raw)
        for entry in [shuffled["baseline"], *shuffled["checkpoints"]]:
            for key in ("global", "system"):
                if key in entry:
                    entry[key] = dict(reversed(list(entry[key].items())))
        self.assertEqual(cp.generate_c(self.raw), cp.generate_c(shuffled))
        self.assertEqual(cp.generate_c(self.raw), cp.generate_c(cp.load_catalog()))

    def test_host_save_presets_reset_dirty_state_and_keep_source_character_sheets(self):
        # The test supplies a synthetic source table, so it does not require
        # a game ROM and still detects offsets or inherited-seed regressions.
        rom = bytearray(0xC0280)
        sheets = bytes((index * 13 + 7) & 255 for index in range(0x280))
        rom[0xC0000:0xC0280] = sheets
        for row in cp.load_catalog():
            with (
                self.subTest(checkpoint=row["id"]),
                patch("extract_assets.read_rom", return_value=bytes(rom)),
            ):
                blank, dirty = bytearray(cp.PAYLOAD), bytearray(b"\xa5" * cp.PAYLOAD)
                cp.apply_named_persistent(blank, row["id"])
                cp.apply_named_persistent(dirty, row["id"])
                self.assertEqual(blank, dirty)
                self.assertEqual(
                    struct.unpack_from("<HHH", blank), (row["scene"], row["x"], row["y"])
                )
                self.assertEqual(blank[6], row["facing"])
                self.assertEqual(blank[cp.GLOBAL], row["story"])
                expected = bytearray(sheets)
                for offset, value in row["system"].items():
                    if 0x2600 <= offset < 0x2880:  # scripted story equipment
                        expected[offset - 0x2600] = value
                self.assertEqual(blank[cp.SYSTEM + 0x600 : cp.SYSTEM + 0x880], expected)
                for offset, value in row["global"].items():
                    self.assertEqual(blank[cp.GLOBAL + offset], value)
                for offset, value in row["system"].items():
                    self.assertEqual(blank[cp.SYSTEM + offset - 0x2000], value)
                self.assertEqual(blank[cp.NAMES : cp.NAMES + 8], b"Crono\0\0\0")
        with self.assertRaises(ValueError):
            cp.apply_named_persistent(bytearray(17), "bedroom")

    def test_presets_follow_the_original_story_timeline(self):
        rows = {row["id"]: row for row in cp.load_catalog()}
        # Scene 493 removes Crono at story 204. He is back by story 213, which
        # the End of Time (scene 464) writes; every SNES state at 213 has him.
        for row in rows.values():
            if 204 <= row["story"] < 213:
                self.assertNotIn(0, row["party"] + row["reserve"], row["id"])
        self.assertEqual(rows["trial"]["party"], [0])
        self.assertEqual(rows["factory"]["party"], [0, 3, 2])
        self.assertEqual(rows["geno-dome"]["party"], [0, 2, 1])
        # Spekkio's bits and the Grandleon exchange arrive only after their scenes.
        self.assertFalse(rows["factory"]["global"].get(0x1E0, 0))
        self.assertEqual(rows["medina-square"]["global"][0x1E0], 0x5F)
        self.assertNotIn(0x2769, rows["denadoro-mts"]["system"])
        self.assertEqual(rows["magus-lair"]["system"][0x2769], 0x3D)

        # Scene 152 stores story 102 with op 56 and hands over the Hero Medal.
        def holds(row, item):
            return any(0x2400 <= k < 0x2500 and v == item for k, v in row["system"].items())

        # The End of Time's Leene/Truce pillars need the gate bit ($A6 bit 0)
        # that the SNES saves first hold at story 84.
        self.assertFalse(rows["heckran-cave"]["global"].get(0xA6, 0) & 1)
        self.assertTrue(rows["zenan-bridge"]["global"][0xA6] & 1)
        self.assertEqual(rows["reptite-lair"]["global"][0xA6] & 7, 1)
        self.assertFalse(holds(rows["denadoro-mts"], 0xB3))
        self.assertTrue(holds(rows["mystic-mts"], 0xB3))
        levels = [
            rows[name]["level"]
            for name in ("fair", "yakra", "factory", "magus-lair", "north-cape", "ozzies-fort")
        ]
        self.assertEqual(levels, sorted(levels))
        self.assertGreater(levels[-1], levels[0])


if __name__ == "__main__":
    unittest.main(verbosity=2)
