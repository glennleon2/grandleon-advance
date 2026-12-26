"""The Lost Sanctum's edited scripts, chests, exits and tables."""

import json
import unittest

import toolpath  # noqa: F401
import dream_field_assets
import event_relink
import sanctum_quests

CHEST_TILES = (0x1E0, 0x1FE)


class SanctumQuests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = dream_field_assets.Sources()
        cls.chests = sanctum_quests.chests(cls.source.field)

    def test_every_chest_stands_on_a_closed_chest_tile(self):
        for scene, rows in self.chests.items():
            room = self.source.scene(scene)
            width = room["sizes"][0][0]
            for x, y, _, index in rows:
                with self.subTest(scene=scene, chest=index):
                    self.assertIn(room["layers"][0][y * width + x], CHEST_TILES)

    def test_chest_bits_are_unique_and_saved(self):
        bits = [row[3] for rows in self.chests.values() for row in rows]
        self.assertEqual(len(bits), len(set(bits)))
        first = sanctum_quests.FIRST_CHEST
        self.assertTrue(all(first <= bit < first + sanctum_quests.CHESTS for bit in bits))

    def test_every_vortex_chest_opens(self):
        rows = {
            row[3]: (scene, *row[:3]) for scene, chests in self.chests.items() for row in chests
        }
        self.assertEqual([index for index in range(314, 343) if index not in rows], [])
        self.assertEqual(
            {rows[index][0] for index in range(314, 343)},
            {596, 598, 602, 603, 605, 606, 612, 614, 615, 621, 648, 649, 650},
        )
        self.assertEqual(rows[331], (614, 61, 58, 0x49))
        self.assertEqual(rows[314], (596, 25, 25, sanctum_quests.ARENA_TIARA))

    def test_native_ids_are_not_shared(self):
        ids = [row["id"] for row in sanctum_quests.quests()["items"].values()]
        self.assertEqual(len(ids), len(set(ids)))

    def test_bypassed_rooms_have_no_way_in(self):
        for scene in sanctum_quests.SCENES:
            exits = sanctum_quests.change_exits(scene, self.source.bindings[scene]["exits"])
            rooms = {row["destination_word"] & 0x3FF for row in exits}
            self.assertFalse(rooms & set(sanctum_quests.BYPASSED_ROOMS), scene)

    def test_relinking_an_unedited_script_returns_its_bytes(self):
        decoding = json.loads((self.source.root / "event-decoding.json").read_text())
        instructions = {row["script_id"]: row["instructions"] for row in decoding["scripts"]}
        for scene in sanctum_quests.SCENES:
            row = self.source.bindings[scene]
            data = (self.source.root / "nitrofs" / row["script_source"]["path"]).read_bytes()
            with self.subTest(scene=scene):
                self.assertEqual(
                    event_relink.Program(data, instructions[row["script_id"]]).link(), data
                )

    def test_messages_fit_their_records(self):
        rows = sanctum_quests.message_records()
        keys = [(bank, index) for bank, index, _, _ in rows]
        self.assertEqual(len(keys), len(set(keys)))
        self.assertTrue(all(text for _, _, text, _ in rows))


if __name__ == "__main__":
    unittest.main()
