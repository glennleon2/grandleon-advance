"""Combat data checks anchored on the original cartridge and live SNES WRAM."""

from __future__ import annotations
import hashlib
import json
import re
import tempfile
import unittest

import toolpath  # noqa: F401
from extract_assets import ROOT, read_rom
from extract_battle_assets import decode, extract, u16
from restored_items import rebalanced


class BattleAssets(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = read_rom()
        cls.data = decode(cls.rom)
        cls.bank = cls.data["bank_cc"]

    def test_bank_identity_and_no_work_ram(self):
        self.assertEqual(len(self.bank), 65536)
        original = self.rom[0x0C0000:0x0D0000]
        self.assertEqual(self.bank, rebalanced(original))
        self.assertEqual(
            hashlib.sha256(original).hexdigest(),
            "2810fc1c041a5f918066cda8a821bbbbadb031605cb264bcd1136f7fd2243828",
        )
        self.assertEqual(len(self.data["bank_e4"]), 65536)
        self.assertEqual(self.data["manifest"]["work_ram_bytes"], 0)

    def test_enemy_records_and_source_rewards(self):
        # Independently recorded cartridge bytes, including Blue Imp's actual
        # 127 defence. The six XP/36G victory is summed from these three rows.
        self.assertEqual(
            self.bank[0x4700 + 12 * 23 : 0x4700 + 13 * 23],
            bytes.fromhex("0d 00 01 00 00 00 00 00 0a 08 01 08 06 32 04 7f 04 04 04 04 00 00 00"),
        )
        self.assertEqual(
            self.bank[0x5E00 + 12 * 7 : 0x5E00 + 13 * 7], bytes.fromhex("02 00 0c 00 00 00 01")
        )
        self.assertEqual(
            self.bank[0x5E00 + 146 * 7 : 0x5E00 + 147 * 7], bytes.fromhex("0a 00 00 00 00 c9 01")
        )
        imp = self.data["manifest"]["intro_enemies"]["12"]
        self.assertEqual((imp["hp"], imp["speed"], imp["attack"], imp["defense"]), (13, 8, 4, 127))
        self.assertEqual((imp["xp"] * 3, imp["gold"] * 3, imp["tp"] * 3), (6, 36, 3))

    def test_starter_pc_sheet_and_later_pc_learned_flags(self):
        sheet = self.bank[:80]
        self.assertEqual([u16(sheet, off) for off in (3, 5, 7, 9, 43, 45)], [70, 70, 8, 8, 20, 5])
        self.assertEqual(list(sheet[11:19]), [5, 8, 12, 5, 8, 8, 2, 1])
        self.assertEqual(sheet[39:43], bytes.fromhex("7c 5b 01 95"))
        # This is the tail of C2:956E's 0x280-byte template, not an eighth PC.
        self.assertEqual(self.bank[0x230:0x237], bytes([0, 0, 0, 2, 1, 0, 3]))
        self.assertEqual(self.bank[0x237:0x23E], bytes.fromhex("00 00 00 c0 80 00 e0"))

    def test_equipment_and_stat_bonus_sources(self):
        self.assertEqual(self.bank[0x267:0x26C], bytes.fromhex("03 00 0a 00 00"))
        self.assertEqual(self.bank[0x481:0x484], bytes.fromhex("05 00 00"))
        self.assertEqual(self.bank[0x4E4:0x4E7], bytes.fromhex("03 00 00"))
        accessory = self.bank[0x530:0x534]  # Bandana: accessory95, index1.
        self.assertTrue(accessory[1] & 0x40)
        pair = self.bank[0x29D7 + accessory[2] * 2 : 0x29D9 + accessory[2] * 2]
        self.assertEqual(pair, bytes.fromhex("40 01"))

    def test_resolved_pc_attack_types_and_powers(self):
        expected = [
            (0x3A, 1, 8),
            (0x3B, 2, 6),
            (0x3B, 2, 6),
            (0x3A, 1, 8),
            (0x3A, 1, 8),
            (0x39, 5, 9),
            (0x3A, 1, 8),
        ]
        for pc, wanted in enumerate(expected):
            action = self.bank[0x2583 + pc]
            index = self.bank[0x1BEB + action * 11 + 5]
            self.assertEqual(
                (index, self.bank[0x213F + index * 12 + 5], self.bank[0x213F + index * 12 + 9]),
                wanted,
            )

    def test_intro_ai_instruction_fixtures(self):
        self.assertEqual(
            self.data["ai_action_lengths"],
            bytes.fromhex("04 04 06 00 ff ff 04 04 04 02 03 05 04 03 02 02 04 0a 10 03 0a 10 0c"),
        )
        imp = self.data["manifest"]["intro_enemies"]["12"]
        self.assertEqual(imp["ai_pointer"], 0x8F91)
        self.assertEqual(
            imp["ai_hex"],
            "00 00 00 00 fe 01 00 06 01 00 00 06 06 02 07 06 00 00 00 fe ff "
            "00 00 00 00 fe 01 01 06 00 fe ff",
        )
        self.assertEqual(self.data["manifest"]["intro_enemies"]["146"]["ai_pointer"], 0xA77B)

    def test_item_amounts_targets_and_readable_multword_names(self):
        self.assertEqual(self.bank[0x0ABF:0x0AC2], bytes.fromhex("82 0a 00"))
        self.assertEqual(self.bank[0x05D0:0x05D4], bytes.fromhex("80 80 01 32"))
        self.assertEqual(self.bank[0x1BB6], 0x80)
        self.assertEqual(self.data["names"]["enemy"][12], "Blue Imp")
        self.assertEqual(self.data["names"]["enemy"][146], "Gato")
        self.assertEqual(self.data["names"]["item"][0xBE], "Mid-Potion")
        self.assertEqual(self.data["names"]["tech"][1], "Cyclone")
        self.assertEqual(self.data["names"]["tech"][56], "Dark Matter")
        self.assertEqual(self.data["names"]["tech"][67], "Sword Stream")
        self.assertEqual(self.data["names"]["tech"][116], "Grand Dream")
        names = self.data["snes_names"]
        self.assertEqual(names["tech"][5], "Lightning 2")
        self.assertEqual(names["tech"][116], "Mastermune")
        self.assertEqual(names["enemy"][151:154], ["Masa", "Mune", "Masa & Mune"])
        self.assertEqual(names["item"][61], "Masamune")
        self.assertIn("Silver Earring", names["item"])

    def test_original_growth_and_pose_windows(self):
        self.assertEqual(
            [u16(self.bank, 0x2632 + level * 2) for level in range(1, 6)], [20, 40, 70, 110, 160]
        )
        self.assertEqual(self.bank[0x258A:0x2592], bytes.fromhex("0a 0d 15 0f 30 15 63 0a"))
        self.assertEqual([u16(self.bank, 0x26FA + i * 2) for i in range(4)], [5, 90, 0, 200])
        bank = self.data["bank_e4"]
        pa = u16(bank, 0x2600)
        pb = u16(bank, 0x2800)
        self.assertEqual((pa, pb), (0x3000, 0xA800))
        self.assertEqual(bank[pa + 12 : pa + 16], bytes.fromhex("c6 4f c7 4f"))
        self.assertEqual(bank[pb + 12 : pb + 17], bytes([5, 5, 5, 5, 0]))
        self.assertEqual(bank[pb + 0xC4 : pb + 0xC8], bytes([15, 10, 10, 0]))

    def test_original_live_combatant_transfer(self):
        path = ROOT / "build/oracle/canyon-battle-32184.wram"
        if not path.exists():
            self.skipTest("Independent original battle capture not installed")
        wram = path.read_bytes()
        self.assertEqual(
            hashlib.sha256(wram).hexdigest(),
            "145098425e8f457769a116187a1fdb94ce8e97409adf2abb17fa5f5ce9a934af",
        )
        self.assertEqual(wram[0xAF02:0xAF0A], bytes.fromhex("0c 0c 0c ff ff ff ff ff"))
        for seat in range(3):
            at = 0x5FAD + seat * 0x80
            rec = self.bank[0x4700 + 12 * 23 : 0x4700 + 13 * 23]
            self.assertEqual(wram[at + 5 : at + 7], rec[:2])
            self.assertEqual(wram[at + 0x12], rec[2])
            self.assertEqual(wram[at + 0x37 : at + 0x43], rec[8:20])
            self.assertEqual(wram[at + 0x19 : at + 0x1C], rec[20:23])
        self.assertEqual(wram[0x2830:0x2880], self.bank[0x230:0x280])
        self.assertEqual(wram[0x5E2D + 0x36 : 0x5E2D + 0x3D], bytes([5, 8, 13, 5, 8, 8, 2]))
        self.assertEqual(
            (wram[0x5E2D + 0x3E], wram[0x5E2D + 0x43], wram[0x5E2D + 0x45]), (16, 3, 10)
        )

    def test_original_inventory_has_no_invented_consumables(self):
        path = ROOT / "build/oracle/canyon-battle-32184.wram"
        if not path.exists():
            self.skipTest("Independent original battle capture not installed")
        wram = path.read_bytes()
        inventory = [
            (wram[0x2400 + i], wram[0x2500 + i])
            for i in range(256)
            if wram[0x2400 + i] and wram[0x2500 + i]
        ]
        self.assertEqual(inventory, [(0xD6, 1)])

    def test_emitted_native_bank_bytes_match_source(self):
        folder = ROOT / "build/asset-tests/battle"
        folder.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=folder) as tmp:
            from pathlib import Path

            manifest = extract(self.rom, Path(tmp))
            source = (Path(tmp) / "battle_assets.c").read_text(encoding="ascii")
            self.assertEqual(json.loads((Path(tmp) / "battle_manifest.json").read_text()), manifest)
            e4 = self.data["bank_e4"]
            expected = {
                "bank_cc": self.data["bank_cc"],
                "rng": self.data["rng"],
                "ai_action_lengths": self.data["ai_action_lengths"],
                "e4_animation": e4[0x2600:0xD060],
                "e4_records": e4[0xF600:],
            }
            for name, data in expected.items():
                block = re.search(r"ct_battle_" + name + r"\[\d+\].*?=\s*\{(.*?)\};", source, re.S)
                self.assertIsNotNone(block)
                self.assertEqual(bytes(map(int, re.findall(r"\d+", block.group(1)))), data)
            self.assertNotIn("static uint8_t", source)


if __name__ == "__main__":
    unittest.main()
