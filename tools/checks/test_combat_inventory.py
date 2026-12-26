"""Source identity and boundary checks for the reusable dependency helper."""

from __future__ import annotations

import unittest

import toolpath  # noqa: F401
from combat_inventory import build_inventory, inventory_enemy, target_support
from extract_assets import read_rom


class CombatInventory(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = read_rom()

    def test_all_enemy_ids_retain_parse_limits(self):
        report = build_inventory(self.rom)
        self.assertEqual(report["summary"], {"enemies": 256, "complete_script_parses": 256})
        incomplete = [r for r in report["enemies"] if not r["parse_complete"]]
        self.assertEqual(incomplete, [])
        self.assertIn("battle_ai.c", report["native_source_sha256"])

    def test_red_beast_shared_normal_list_terminator(self):
        from snes_leaf import Leaf

        row = inventory_enemy(self.rom, 0x7F)
        self.assertTrue(row["parse_complete"])
        self.assertEqual(
            [s["snes_address"] for s in row["sections"]], ["CCA3E0", "CCA3E9", "CCA3FD", "CCA407"]
        )
        self.assertEqual(self.rom[0xCA3FC], 255)
        cpu = Leaf()
        cpu.write(0xB1D4, 0xA3FC)
        cpu.write(0xB273, 0xA3EE)
        cpu.run(0x8C9D, 0x8CE0)
        self.assertEqual(cpu.read(0xB1D2), 0xA3EE)
        self.assertEqual(cpu.a & 255, 0)

    def test_structural_records_keep_source_offsets_and_bytes(self):
        for enemy in (12, 46, 62, 84, 137, 147, 148, 173, 248):
            row = inventory_enemy(self.rom, enemy)
            self.assertTrue(row["parse_complete"])
            for section in row["sections"]:
                for record in section["conditions"] + section["actions"]:
                    raw = bytes.fromhex(record["hex"])
                    start = record["rom_offset"]
                    self.assertEqual(raw, self.rom[start : start + len(raw)])
                    self.assertEqual(record["snes_address"], f"{0xC00000 + start:06X}")

    def test_transforms_and_ally_heal_have_native_consumers(self):
        row = inventory_enemy(self.rom, 62)
        transforms = [a for s in row["sections"] for a in s["actions"] if a["op"] == 7]
        self.assertTrue(transforms)
        self.assertTrue(all(a["native"]["status"] == "implemented" for a in transforms))
        tank = inventory_enemy(self.rom, 173)
        heals = [
            a
            for s in tank["sections"]
            for a in s["actions"]
            if a["op"] == 2 and a["hex"].startswith("02 7e")
        ]
        self.assertTrue(heals)
        self.assertTrue(all(a["effect"]["target_group"]["group"] == 1 for a in heals))
        self.assertTrue(all(a["effect"]["native_math"]["status"] == "implemented" for a in heals))

    def test_list_target_boundaries_match_native_dispatch(self):
        # C1/AC46 clears both target lists before the selector; A3F6 returns.
        self.assertEqual(
            self.rom[0x1AC46:0x1AC57],
            bytes.fromhex("7b aa a9 ff 9d cc ae 9d 8e ad e8 e0 0b 00 90 f4 60"),
        )
        self.assertEqual(self.rom[0x1A3F6], 0x60)
        self.assertEqual(target_support(0)["status"], "implemented")
        for selector in (1, 2, 0x15, 0x16):
            item = target_support(selector)
            self.assertEqual(item["status"], "partial")
            self.assertIn("first seat", item["reason"])
            self.assertNotIn("nearest PC", item["reason"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
