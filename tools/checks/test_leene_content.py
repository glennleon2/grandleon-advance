"""ROM-to-cartridge integrity for every original Millennial Fair activity.

This checks data coverage and authoring provenance. Live behavior is tested by
the ARM event suite and controller routes, not inferred from this inventory.
"""

from __future__ import annotations
import hashlib
import json
import re
import unittest
import toolpath  # noqa: F401
from leene_event_inventory import ROOT, SCENES, inventory, read_rom, script
from extract_events import sprites
from extract_opening_assets import scene_sprite_ids


class LeeneContent(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = read_rom()
        cls.inventory = inventory(cls.rom)
        cls.scenes = {s["scene"]: s for s in cls.inventory["scenes"]}
        cls.events = (ROOT / "build/generated/events.c").read_text()
        cls.assets = json.loads((ROOT / "build/generated/opening-assets-manifest.json").read_text())

    def generated(self, name):
        found = re.search(r"\b" + name + r"\[\]\s*=\s*\{([^}]+)\}", self.events)
        self.assertIsNotNone(found, name)
        return [int(n) for n in re.findall(r"\d+", found[1])]

    def instructions(self, scene):
        return [i["hex"] for f in self.scenes[scene]["functions"] for i in f["instructions"]]

    def test_every_original_function_and_branch_survives_extraction(self):
        expected = {
            5: (27, 29, 1641),
            439: (74, 32, 1756),
            6: (111, 9, 240),
            7: (112, 16, 234),
            434: (71, 24, 2140),
            8: (28, 29, 2216),
        }
        for scene, (index, count, length) in expected.items():
            with self.subTest(scene=scene):
                s = self.scenes[scene]
                self.assertEqual(
                    (s["script"], s["actor_count"], s["bytecode_size"]), (index, count, length)
                )
                objects, body = script.load_script(self.rom, index)
                generated = bytes(self.generated(f"event_body_{scene}"))
                self.assertEqual(generated, body)
                self.assertEqual(
                    self.generated(f"event_functions_{scene}"), [p for o in objects for p in o]
                )
                self.assertEqual(hashlib.sha256(generated).hexdigest(), s["sha256"])
                self.assertEqual(s["unsupported_opcodes"], [])

    def test_every_fair_scene_and_conditional_sprite_load_is_available(self):
        fields = {s["id"] for s in self.assets["scenes"]}
        have = {s["id"] for s in self.assets["sprites"]}
        self.assertTrue(set(SCENES) <= fields)
        for scene in SCENES:
            with self.subTest(scene=scene):
                self.assertFalse(scene_sprite_ids(self.rom, scene) - have)

    def test_static_minigame_poses_are_real_extracted_assemblies(self):
        cache = {}
        for scene, s in self.scenes.items():
            for f in s["functions"]:
                frames = [
                    int(i["hex"].split()[1], 16) for i in f["instructions"] if i["op"] == "AC"
                ]
                for obj, _ in f["entry_uses"]:
                    sid = s["actors"][obj]["sprite"]
                    if sid is None or not frames:
                        continue
                    if sid not in cache:
                        cache[sid] = {
                            frame
                            for action in range(64)
                            for poses, _ in sprites.build_anim(self.rom, sid, action)
                            for frame in poses
                        } | {0}
                    with self.subTest(scene=scene, object=obj, sprite=sid):
                        self.assertTrue(set(frames) <= cache[sid])

    def test_original_game_costs_rewards_and_save_flags_remain_present(self):
        # These instruction signatures are independent of native host code.
        # They prevent replacing a source game with a dialogue/reward shortcut.
        signatures = {
            5: (
                "C0 10 03",
                "5B 14 1B",
                "5B 04 10",
                "5F 0A 10",  # race4choice/speed/payout
                "9D 1C 14",
                "34 03",
                "9D 1D 14",
                "71 1B",  # two-pass bell
                "C8 80",
                "C8 90",
                "C8 91",
            ),
            439: (
                "3F 03",
                "4F 50 1D",
                "6F 03 1B",
                "5B 05 21",  # drinking
                "CD 32 00",
                "5F 0A 21",
                "58 21 52 00",  # exchange
                "65 00 54",
                "65 01 54",
                "65 02 54",
                "F8",
                "CA D6",
            ),  # cat/lunch/pendant
            6: ("D8 92 20", "5B 0F 0B", "58 0B 52 00"),
            434: (
                "C0 40 03",
                "5F 0A 0D",
                "5F 28 0D",
                "5F 50 0D",
                "5B 02 1B",
                "5B 0A 1B",
                "5B 19 1B",
                "65 07 5D",
                "39 11",
                "38 11",
                "34 12",
                "37 12",
                "14 11 10 00 03",
            ),
            8: ("FF 90 87 37 20", "FF 91", "FF 80", "FF 81"),
        }
        for scene, expected in signatures.items():
            actual = self.instructions(scene)
            for signature in expected:
                with self.subTest(scene=scene, instruction=signature):
                    self.assertIn(signature, actual)

    def test_gba_button_adaptation_has_no_conflicting_source_actions(self):
        dance = {i["op"] for f in self.scenes[7]["functions"] for i in f["instructions"]}
        tent = {i["op"] for f in self.scenes[434]["functions"] for i in f["instructions"]}
        self.assertEqual(dance & {f"{n:02X}" for n in range(0x34, 0x45)}, {"41", "42", "43", "44"})
        self.assertFalse(tent & {"35", "36", "40", "41"})
        self.assertTrue({"34", "37", "38", "39"} <= tent)
        self.assertIn("X, Y, L, and R", self.scenes[7]["dialogues"]["1EE300:3F"])
        self.assertIn("Y", self.scenes[434]["dialogues"]["3CBB96:4C"])


if __name__ == "__main__":
    unittest.main()
