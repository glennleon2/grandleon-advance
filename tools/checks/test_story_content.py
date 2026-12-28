"""Original-ROM content and native scene contracts.

These checks establish source identity/dependency coverage, not an earned
playthrough of the added story. Controller routes are separate evidence.
"""

from __future__ import annotations

import hashlib
import json
import unittest

import toolpath  # noqa: F401
import extract_events as events
import extract_opening_assets as opening
import opening_content as content
import rom_scene_inventory as inventory


class StoryContent(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = opening.read_rom()
        cls.manifest = json.loads(
            (opening.ROOT / "build/generated/opening-assets-manifest.json").read_text()
        )
        cls.events = json.loads((opening.ROOT / "build/generated/events-manifest.json").read_text())
        cls.scenes = {row["id"]: row for row in cls.manifest["scenes"]}

    def test_catalog_preserves_every_previous_scene_index_and_event_only_handoffs(self):
        before = (
            content.LEGACY_SCENE_ORDER
            + (497,)
            + content.EARLY_FIELD_SCENES
            + content.CATHEDRAL_FIELD_SCENES
        )
        self.assertEqual(content.SCENE_ORDER[:42], before)
        self.assertEqual(len(content.SCENE_ORDER), 480)
        self.assertEqual(len(set(content.SCENE_ORDER)), 480)
        self.assertEqual(
            content.SCENE_ORDER[-11:],
            content.COLOR_MATH_FIELD_SCENES
            + content.WRAPPED_FIELD_SCENES
            + content.COMPOSED_SCENES,
        )
        previous = json.loads((opening.ROOT / "data/content-expansion.json").read_text())[
            "previous_scene_order"
        ]
        self.assertEqual(list(content.SCENE_ORDER[:97]), previous)
        self.assertEqual(content.EVENT_ONLY_SCENES[:2], (271, 433))
        self.assertNotIn(433, content.FIELD_SCENES)
        self.assertEqual(
            set(events.SCENES), set(content.FIELD_SCENES) | set(content.EVENT_ONLY_SCENES)
        )
        self.assertEqual(set(self.scenes), set(content.SCENE_ORDER))

    def test_every_new_original_program_and_actor_entry_survives_extraction(self):
        programs = {row["scene"]: row for row in self.events["scenes"]}
        self.assertEqual(len(programs), 489)
        for sid in (*content.STORY_FIELD_SCENES, 433):
            with self.subTest(scene=sid):
                header = self.rom[0x360000 + sid * 14 : 0x360000 + sid * 14 + 14]
                objects, body = opening.script.load_script(
                    self.rom, int.from_bytes(header[8:10], "little")
                )
                row = programs[sid]
                self.assertEqual(
                    (row["actor_count"], row["bytecode_size"]), (len(objects), len(body))
                )
                self.assertEqual(row["sha256"], hashlib.sha256(body).hexdigest())
                self.assertLessEqual(len(objects), 64)
        # These are the source multipart Tank formation's three sprites.
        have = {row["id"] for row in self.manifest["sprites"]}
        self.assertTrue({256 + 147, 256 + 148, 256 + 173} <= have)
        self.assertTrue(set(range(7)) <= have)
        for sid in content.STORY_FIELD_SCENES:
            self.assertFalse(opening.scene_sprite_ids(self.rom, sid) - have, sid)

    def test_source_room_graphs_keep_walking_paths_and_return_links(self):
        expected = {
            27: {441},
            28: {489, 29, 72, 71},
            29: {28, 72},
            30: {72},
            71: {28, 71, 72, 75},
            72: {28, 29, 30, 71, 72},
            75: {71},
            208: {209},
            209: {208},
            212: {213},
            213: {212},
            214: {216},
            215: {216, 217},
            216: {214, 215, 221},
            217: {215, 218, 220},
            218: {217},
            219: {221, 344},
            220: {217},
            221: {216, 219},
            344: {219},
            223: set(),
            224: {223, 225},
            225: {224},
            226: {227},
            227: {226},
            228: set(),
            229: {230},
            230: {229, 235},
            231: {232, 233, 234, 259},
            232: {231},
            233: {231},
            234: {231},
            235: {230},
            259: {231},
            464: {465},
            465: {464},
        }
        for sid, destinations in expected.items():
            self.assertEqual(
                {
                    item["dest"]
                    for item in opening.maps.scene_exits(self.rom, sid)
                    if item["kind"] == "scene"
                },
                destinations,
                sid,
            )

    def test_new_native_assets_fit_existing_buffers_and_keep_original_treasures(self):
        for sid in content.STORY_FIELD_SCENES:
            row = self.scenes[sid]
            with self.subTest(scene=sid):
                self.assertFalse(row["software_reference"])
                self.assertLessEqual(row["map_size"][0] * row["map_size"][1], 4096)
                self.assertLessEqual(row["gba"]["tiles"], 1024)
                self.assertLessEqual(len(row["gba"]["layers"]), 4)
                self.assertEqual(row["treasures"], opening.scene_treasures(self.rom, sid))
                self.assertEqual(row["pixel_array"], "0")
        self.assertEqual(self.scenes[498]["bounds"], [0, 0, 1536, 1024])


class InventoryHelper(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = opening.read_rom()

    def test_inline_blobs_are_not_mistaken_for_commands_and_truncation_is_explicit(self):
        body = bytes.fromhex("4e 00 20 7e 05 00 83 93 01 00")
        self.assertEqual(
            [(at, op, len(data)) for at, op, data in inventory.instructions(body)],
            [(0, 0x4E, 9), (9, 0, 1)],
        )
        for broken in (bytes.fromhex("4e 00"), bytes.fromhex("4e 00 20 7e 05 00 83")):
            with self.assertRaises(ValueError):
                list(inventory.instructions(broken))

    def test_original_pointer_anchors_and_body_identity_are_reported(self):
        data = inventory.inventory(self.rom, [28, 433, 498], True)
        rows = {row["id"]: row for row in data["scenes"]}
        row = rows[28]
        self.assertEqual(row["header"]["file_offset"], 0x360000 + 28 * 14)
        self.assertEqual(row["map"]["bg3_tileset"], 255)
        self.assertEqual(row["enemy_ids"], [49, 147, 148, 173])
        self.assertEqual(rows[433]["kind"], "event-only")
        _, body = opening.script.load_script(self.rom, row["script"]["index"])
        self.assertEqual(row["script"]["body_sha256"], hashlib.sha256(body).hexdigest())
        self.assertEqual(sum(item["size"] for item in row["instructions"]), len(body))
        self.assertTrue(any(edge["destination"] == 208 for edge in rows[498]["graph"]))
        self.assertTrue(any(edge["destination"] == 228 for edge in rows[498]["graph"]))

    def test_graph_normalizes_world_exits_without_claiming_executed_reachability(self):
        data = inventory.inventory(self.rom, [208])
        row = data["scenes"][0]
        self.assertEqual(
            {edge["destination"] for edge in row["graph"] if edge["kind"] == "exit"}, {498, 209}
        )
        self.assertIn("not playable reachability", data["limitations"][0])
        self.assertIn("| 208 Bangor Dome |", inventory.markdown(data))


if __name__ == "__main__":
    unittest.main(verbosity=2)
