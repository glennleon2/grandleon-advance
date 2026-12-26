"""Original-ROM boundaries for the complete native Cathedral content slice.

These are extraction checks, not a claim of controller-route reachability.
"""

from __future__ import annotations

import hashlib
import json
import unittest

import toolpath  # noqa: F401
import extract_events as events
import extract_opening_assets as opening
import opening_content as content
from test_canyon_assets import MemoryOutput


class CathedralContent(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = opening.read_rom()
        cls.manifest = json.loads(
            (opening.ROOT / "build/generated/opening-assets-manifest.json").read_text()
        )

    def program(self, scene):
        header = self.rom[0x360000 + scene * 14 : 0x360000 + scene * 14 + 14]
        return opening.script.load_script(self.rom, int.from_bytes(header[8:10], "little"))

    def test_source_exit_graph_contains_every_dungeon_room_and_returns_to_sanctuary(self):
        expected = {
            129: {130},
            130: {129, 131, 199, 200, 201, 202},
            131: {130, 132},
            132: {131, 198},
            198: {132},
            199: {130},
            200: {130, 203},
            201: {130},
            202: {130},
            203: {200},
        }
        graph = {
            sid: {
                e["dest"] for e in opening.maps.scene_exits(self.rom, sid) if e["kind"] == "scene"
            }
            for sid in expected
        }
        self.assertEqual(graph, expected)
        frontier, reached = [129], set()
        while frontier:
            current = frontier.pop()
            if current not in reached:
                reached.add(current)
                frontier.extend(graph[current] - reached)
        self.assertEqual(reached, {129} | set(content.CATHEDRAL_FIELD_SCENES))
        self.assertTrue(reached <= set(content.FIELD_SCENES))
        # The original post-rescue program stages castle120, not a custom exit.
        _, body = self.program(198)
        self.assertEqual(body[0x336:0x33B], bytes.fromhex("e0 78 00 1f 1e"))

    def test_original_actors_bytecode_dialogue_and_all_branch_sprites_are_preserved(self):
        output = MemoryOutput()
        extracted = events.extract(self.rom, output)
        programs = {row["scene"]: row for row in extracted["scenes"]}
        counts = {130: 36, 131: 56, 132: 19, 198: 16, 199: 11, 200: 18, 201: 12, 202: 11, 203: 17}
        for sid, count in counts.items():
            with self.subTest(scene=sid):
                actors, body = self.program(sid)
                row = programs[sid]
                self.assertEqual(len(actors), count)
                self.assertEqual(row["actor_count"], count)
                self.assertEqual(row["bytecode_size"], len(body))
                self.assertEqual(row["sha256"], hashlib.sha256(body).hexdigest())
                self.assertEqual(set(row["sprite_ids"]), opening.scene_sprite_ids(self.rom, sid))
        message_start = output.files["events.c"].index("event_treasure_messages[3]")
        messages = output.files["events.c"][message_start : message_start + 180]
        self.assertIn(r"Got 1 \001\037!", messages)
        self.assertIn(r"Found \001\016G!", messages)
        self.assertIn("Empty!", messages)

    def test_native_asset_budgets_and_sprite_inventory_include_yakra(self):
        scenes = {scene["id"]: scene for scene in self.manifest["scenes"]}
        for sid in content.CATHEDRAL_FIELD_SCENES:
            with self.subTest(scene=sid):
                row = scenes[sid]
                self.assertFalse(row["software_reference"])
                self.assertLessEqual(row["map_size"][0] * row["map_size"][1], 4096)
                self.assertLessEqual(row["gba"]["tiles"], 1024)
                self.assertLessEqual(len(row["gba"]["layers"]), 4)
                self.assertEqual(row["gba"]["composite_max_squared_error"], 0)
        self.assertTrue(
            {284, 286, 328, 331, 336, 400} <= {sprite["id"] for sprite in self.manifest["sprites"]}
        )

    def test_treasure_records_match_source_pointers_and_global_bit_identity(self):
        table, bank = 0x35F000, 0x350000

        def read16(at):
            return int.from_bytes(self.rom[at : at + 2], "little")

        base = read16(table)
        total = 0
        scenes = {scene["id"]: scene for scene in self.manifest["scenes"]}
        # This suite owns the opening/Cathedral slice. Another development
        # milestone can append catalog entries before its assets are built;
        # its manifest parity belongs to that milestone's content tests.
        slice_scenes = (
            content.LEGACY_FIELD_SCENES
            + content.EARLY_FIELD_SCENES
            + content.CATHEDRAL_FIELD_SCENES
        )
        self.assertTrue(set(slice_scenes) <= scenes.keys())
        for sid in slice_scenes:
            begin, end = read16(table + sid * 2), read16(table + sid * 2 + 2)
            # No aliases in this slice; alias sharing is checked separately.
            expected = []
            for offset in range(begin, end, 4):
                tile, payload = read16(bank + offset), read16(bank + offset + 2)
                self.assertNotEqual(tile, 0)
                expected.append(
                    dict(
                        x=tile & 255, y=tile >> 8, payload=payload, flag_index=(offset - base) // 4
                    )
                )
            self.assertEqual(opening.scene_treasures(self.rom, sid), expected, sid)
            self.assertEqual(scenes[sid]["treasures"], expected, sid)
            if sid in content.CATHEDRAL_FIELD_SCENES:
                total += len(expected)
        self.assertEqual(total, 15)
        self.assertEqual(
            opening.scene_treasures(self.rom, 14), [dict(x=41, y=8, payload=0x8032, flag_index=3)]
        )
        for alias, source in ((109, 302), (300, 297), (303, 110), (490, 305), (495, 245)):
            self.assertEqual(
                opening.scene_treasures(self.rom, alias), opening.scene_treasures(self.rom, source)
            )
        self.assertFalse(opening.scene_treasures(self.rom, 496))


if __name__ == "__main__":
    unittest.main(verbosity=2)
