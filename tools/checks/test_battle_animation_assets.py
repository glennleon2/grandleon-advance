"""Original cartridge fixtures for equipped-weapon battle-pose colours."""

from __future__ import annotations
import json
import hashlib
import re
import tempfile
import unittest
from pathlib import Path

import toolpath  # noqa: F401
from extract_assets import ROOT, read_rom
from extract_battle_animation_assets import decode, extract, object_effect_sheet


class BattleAnimationAssets(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = read_rom()
        cls.data = decode(cls.rom)

    def test_wood_sword_original_palette(self):
        self.assertEqual(
            self.data["manifest"]["wood_sword"],
            dict(
                item_id=1, palette_id=24, palette_offset=0x114B90, colors=[0x239D, 0x0E3B, 0x09B4]
            ),
        )
        self.assertEqual(
            self.data["palettes"][1],
            list(
                int.from_bytes(self.rom[pos : pos + 2], "little")
                for pos in range(0x114B90, 0x114B96, 2)
            ),
        )

    def test_existing_strike_frames_contain_the_weapon(self):
        proof = self.data["manifest"]["strike_proof"]
        self.assertEqual([row["assembly"] for row in proof], [0x50, 0x51, 0x52, 0x53, 0x54])
        self.assertEqual(
            [row["weapon_pixels"] for row in proof],
            [[16, 17, 4], [5, 6, 0], [5, 6, 0], [18, 8, 5], [11, 8, 5]],
        )
        self.assertTrue(all(row["native_opening_frame"] for row in proof))
        self.assertEqual(
            (
                self.data["manifest"]["crono_sheet_offset"],
                self.data["manifest"]["crono_assembly_offset"],
            ),
            (0x1272C0, 0x1C27B0),
        )

    def test_every_weapon_uses_its_original_three_colours(self):
        for weapon in range(90):
            palette_id = self.rom[0x0D6CEC + weapon]
            source = 0x114B00 + palette_id * 6
            expected = [
                int.from_bytes(self.rom[p : p + 2], "little") for p in range(source, source + 6, 2)
            ]
            self.assertEqual(self.data["palettes"][weapon], expected)

    def test_rom_only_footprint(self):
        manifest = self.data["manifest"]
        self.assertEqual(
            (manifest["rom_bytes"], manifest["work_ram_bytes"], manifest["additional_obj_tiles"]),
            (18851, 0, 16),
        )
        self.assertEqual(manifest["weapon_palette_bytes"], 540)
        self.assertLessEqual(max(self.data["palette_ids"]), 31)

    def test_crossbow_effect_comes_from_original_pool_and_palette(self):
        bow = self.data["crossbow"]
        self.assertEqual(bow["tile_codes"], [0x12E, 0x108, 0x10C, 0x10E, 0x12C])
        self.assertEqual(bow["counts"], [15, 148, 132, 60, 15])
        self.assertEqual(bow["palette_ids"], [6, 0])
        self.assertEqual(bow["frame_palette"], [0, 1, 1, 1, 0])
        for palette, palette_id in zip(bow["palettes"], bow["palette_ids"]):
            expected = [
                int.from_bytes(self.rom[pos : pos + 2], "little")
                for pos in range(0x114100 + palette_id * 6, 0x114106 + palette_id * 6, 2)
            ]
            self.assertEqual(palette, [0] + expected + [0] * 12)
        for frame in bow["tiles"]:
            self.assertEqual(len(frame), 128)
            self.assertTrue(all((value & 15) < 4 and (value >> 4) < 4 for value in frame))

    def test_gato_song_original_note_packet_and_configuration(self):
        song = self.data["gato_song"]
        self.assertEqual(song["config"], bytes.fromhex("10 c8 00 0d 0f 0f 5b"))
        self.assertEqual(song["config_offset"], 0x0D5596)
        self.assertEqual(song["sheets"], [0xC8, 0xC9, 0xCA, 0xCB, 0, 1])
        self.assertEqual(song["packet_offset"], 0x111ED6)
        self.assertEqual(
            song["packet"], bytes.fromhex("11 80 e6 00 ff ff 11 80 e8 00 ff ff 11 80 ea 00 ff ff")
        )
        self.assertEqual(song["tile_codes"], [0xE6, 0xE8, 0xEA])
        self.assertEqual(song["attributes"], [0, 0, 0])
        self.assertEqual(song["counts"], [67, 38, 38])
        self.assertEqual(
            [hashlib.sha256(frame).hexdigest() for frame in song["tiles"]],
            [
                "60f0994f69be80d88104842a77bd8237b3f17613caf1b584ca22abf6cf0adff8",
                "91c9b166f04c392dd5966234f8a2acac97193083632868549ae379b2dfb38e2b",
                "a54905d5082e3c98b433c54427c94ef5d7e96ea13eba74a3aa40d38eeafd592c",
            ],
        )
        for frame in song["tiles"]:
            self.assertEqual(len(frame), 128)
            self.assertLessEqual(
                {(value >> shift) & 15 for value in frame for shift in (0, 4)}, {0, 9, 11, 12}
            )

    def test_gato_song_six_frame_loop_and_original_palette(self):
        song = self.data["gato_song"]
        self.assertEqual(song["animation_offset"], 0x0EC280)
        self.assertEqual(
            song["animations"],
            [
                bytes.fromhex("00 f8 f8 06 01 f8 f8 06 02 f8 f8 06 21 f8 f8 06"),
                bytes.fromhex("00 f8 f8 06 01 fa fc 06 02 fc 00 06 21 fa fc 06"),
            ],
        )
        self.assertEqual(
            (song["palette_record"], song["palette_id"], song["palette_flags"]), (0x0DF089, 14, 2)
        )
        self.assertEqual(song["palette"], [0] * 9 + [0x73FF, 0x39CE, 0x1CE7, 0x1C67] + [0] * 3)
        self.assertEqual(song["inherited_palette_offset"], 0x24002E)
        self.assertEqual(song["palette"][12], int.from_bytes(self.rom[0x24002E:0x240030], "little"))
        self.assertEqual(
            song["palette"][9:12],
            [
                int.from_bytes(self.rom[pos : pos + 2], "little")
                for pos in range(0x114154, 0x11415A, 2)
            ],
        )

    def test_effect_sheet_palette_quadrants_repeat_on_second_tile_row(self):
        # CD/1383's two STA instructions duplicate the source word in
        # CC9D..CCA0. A synthetic two-plane sheet with a single colour
        # pixel must therefore retain mask00FF on tiles16..31 too.
        rom = bytearray(0x100020)
        rom[0x0FE000:0x0FE002] = bytes.fromhex("55 55")
        rom[0x0D1302:0x0D1304] = bytes.fromhex("ff 00")
        for tile in range(32):
            rom[0x0FA000 + tile * 2 : 0x0FA002 + tile * 2] = bytes.fromhex("00 20")
        rom[0x100000:0x100002] = bytes.fromhex("80 00")
        actual = object_effect_sheet(bytes(rom), 0)
        expected = bytes.fromhex("80 00") + bytes(14) + bytes.fromhex("80 00") + bytes(14)
        self.assertEqual(actual, expected * 32)

    def test_dissolve_matches_independent_upstream_oracle_matrix(self):
        # Pinned upstream battle_dissolve.md measured this from original
        # VRAM frames189..221. Our extraction independently derives it from
        # CD/010A's two calls, CE/EFEA increment23 and CE/F1C2's plane masks.
        expected = [
            31,
            19,
            6,
            26,
            13,
            1,
            20,
            8,
            27,
            15,
            2,
            22,
            9,
            29,
            16,
            4,
            23,
            11,
            30,
            18,
            5,
            25,
            12,
            0,
            19,
            7,
            26,
            14,
            1,
            21,
            8,
            28,
            15,
            3,
            22,
            10,
            29,
            17,
            4,
            24,
            11,
            31,
            18,
            6,
            25,
            13,
            0,
            20,
            7,
            27,
            14,
            2,
            21,
            9,
            28,
            16,
            3,
            23,
            10,
            30,
            17,
            5,
            24,
            12,
        ]
        self.assertEqual(self.data["dissolve_order"], expected)
        self.assertEqual(
            [sum(value >= step for value in expected) for step in range(33)],
            list(range(64, -1, -2)),
        )

    def test_red_record_and_original_multiplier_quantization(self):
        self.assertEqual(
            self.data["manifest"]["dissolve"]["red_record_hex"], "40 c0 0f 10 00 01 01 00 ff"
        )
        self.assertEqual(
            self.data["manifest"]["dissolve"]["red_accumulators"], list(range(16, 256, 16)) + [255]
        )
        red = self.data["dissolve_red"]
        self.assertEqual(red[0], list(range(1, 17)) + list(range(16, 32)))
        # /256 takes the high product byte: final black-red becomes30,
        # not31. Base red31 remains31 throughout; green/blue are unchanged.
        self.assertEqual(red[-1], [30] * 31 + [31])

    def test_original_damage_and_mp_number_motion(self):
        damage, mp = self.data["popup_dy"]
        self.assertEqual(damage[:9], [-8, -16, -22, -25, -27, -28, -29, -30, -31])
        self.assertEqual(damage[9:25], list(range(-30, -14)))
        self.assertEqual(damage[25:], [-15] * 32)
        self.assertEqual(mp[:33], list(range(-1, -34, -1)))
        self.assertEqual(mp[33:], [-33] * 24)

    def test_blue_imp_repacked_tile_phase_is_never_guessed(self):
        phases = self.data["imp_dissolve_phase"]
        self.assertEqual(phases[14], [4, 5])
        self.assertEqual(phases[12], [255, 255])
        self.assertEqual(phases[13], [255, 255])
        self.assertEqual(phases[0], [0, 0])
        self.assertEqual(phases[1], [2, 0])
        self.assertEqual(phases[255], [255, 255])

    def test_frozen_mixed_poses_keep_original_cell_thresholds(self):
        masks = self.data["imp_masks"]
        self.assertEqual(self.data["manifest"]["imp_dissolve"]["valid_frames"], list(range(28)))
        self.assertEqual(self.data["manifest"]["imp_dissolve"]["mask_bytes"], 12432)
        expected = {
            12: (
                (-7, -23, 19, 23),
                "80c5071e2e76d8f4e2914b8e74fcfc9cabc3845a62723fd94b4316300dd46367",
            ),
            13: (
                (-8, -32, 19, 31),
                "282e28621325f0c1bbbe4c4424a7469cd2afc67a346e164c8ebbbc7e404c3127",
            ),
        }
        for frame, (bbox, digest) in expected.items():
            mask = masks[frame]
            self.assertEqual(tuple(mask[k] for k in ("x", "y", "width", "height")), bbox)
            self.assertEqual(hashlib.sha256(mask["levels"]).hexdigest(), digest)
        order = self.data["dissolve_order"]
        mask = masks[12]
        # Assembly12's top cells are shifted5px; its bottom cells4px.
        # Cropping/repacking those rows cannot change their original phase.
        for pixel, (ink, level) in enumerate(zip(mask["pixels"], mask["levels"])):
            if not ink:
                self.assertEqual(level, 255)
                continue
            x = mask["x"] + pixel % mask["width"]
            y = mask["y"] + pixel // mask["width"]
            phase_x = 5 if y < -15 else 4
            self.assertEqual(level, order[((y - 1) & 7) * 8 + ((x - phase_x) & 7)])
        for mask in masks.values():
            self.assertEqual(len(mask["levels"]), mask["width"] * mask["height"])
            for ink, level in zip(mask["pixels"], mask["levels"]):
                self.assertEqual(level == 255, ink == 0)
                self.assertTrue(level == 255 or 0 <= level < 32)

    def test_original_movement_trigonometry(self):
        sine = self.data["move_sine"]
        self.assertEqual(len(sine), 256)
        self.assertEqual(sine, self.rom[0xF900:0xFD00:4])
        self.assertEqual(
            hashlib.sha256(sine).hexdigest(),
            "f21fc22b94060a460ac5c250decb9af023c9cfe5dc19b33e6b13c5b02f6d3f9e",
        )

    def test_original_gauge_caps_and_palettes(self):
        self.assertEqual(
            self.data["atb_caps"],
            [
                [0xA000, 0x6800, 0x1A00, 0x0A00, 0x0A00, 0x2900, 0xA400, 0x5000],
                [0x000A, 0x0029, 0x00A4, 0x00A0, 0x00A0, 0x0068, 0x001A, 0x0005],
            ],
        )
        self.assertEqual(
            self.data["atb_palettes"], [[0, 0x1483, 0x4A51, 0x7FFF], [0, 0x2506, 0x35AB, 0x4A51]]
        )
        for left, right in zip(*self.data["atb_caps"]):
            self.assertEqual(
                [(left >> (2 * x)) & 3 for x in range(8)],
                [(right >> (2 * x)) & 3 for x in range(7, -1, -1)],
            )
        self.assertEqual(self.data["atb_fill"][0], [0xAAAA, 0x5555, 0, 0, 0, 0, 0xAAAA, 0x5555])
        self.assertEqual(
            self.data["atb_fill"][8], [0xAAAA, 0x5555, 0xFFFF, 0xFFFF, 0xAAAA, 0, 0xAAAA, 0x5555]
        )
        for fill in range(9):
            for y in range(8):
                row = self.data["atb_fill"][fill][y]
                source = 0x3F92D0 + fill * 16 + y * 2
                plane0, plane1 = self.rom[source : source + 2]
                for x in range(8):
                    self.assertEqual(
                        (row >> (2 * x)) & 3,
                        ((plane0 >> (7 - x)) & 1) | (((plane1 >> (7 - x)) & 1) << 1),
                    )

    def test_emitted_palette_bytes(self):
        folder = ROOT / "build/asset-tests/battle-animation"
        folder.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=folder) as tmp:
            extract(self.rom, Path(tmp))
            source = (Path(tmp) / "battle_animation_assets.c").read_text()
            block = re.search(
                r"ct_battle_weapon_palettes\[90\]\[3\].*?=\s*\{(.*?)\};", source, re.S
            )
            self.assertIsNotNone(block)
            self.assertEqual(
                list(map(int, re.findall(r"\d+", block.group(1)))),
                [color for row in self.data["palettes"] for color in row],
            )
            self.assertEqual(
                json.loads((Path(tmp) / "battle_animation_manifest.json").read_text()),
                self.data["manifest"],
            )
            for symbol, name in [
                ("ct_battle_dissolve_order", "dissolve_order"),
                ("ct_battle_dissolve_red", "dissolve_red"),
                ("ct_battle_popup_dy", "popup_dy"),
                ("ct_battle_imp_dissolve_phase", "imp_dissolve_phase"),
                ("ct_battle_move_sine", "move_sine"),
                ("ct_battle_atb_caps", "atb_caps"),
                ("ct_battle_atb_palettes", "atb_palettes"),
                ("ct_battle_atb_fill", "atb_fill"),
            ]:
                block = re.search(symbol + r".*?=\s*\{(.*?)\};", source, re.S)
                self.assertIsNotNone(block)
                values = self.data[name]
                expected = (
                    list(values)
                    if name.endswith("order") or name == "move_sine"
                    else [v for row in values for v in row]
                )
                self.assertEqual(list(map(int, re.findall(r"-?\d+", block.group(1)))), expected)
            for index, mask in enumerate(self.data["imp_unique_masks"]):
                block = re.search(
                    r"imp_dissolve_levels_" + str(index) + r"\[\d+\].*?=\s*\{(.*?)\};", source, re.S
                )
                self.assertIsNotNone(block)
                self.assertEqual(
                    bytes(map(int, re.findall(r"\d+", block.group(1)))), mask["levels"]
                )
            self.assertIn("const CtBattleDissolveMask ct_battle_imp_dissolve_masks[256]", source)
            for symbol, key in [
                ("ct_battle_gato_song_tiles", "tiles"),
                ("ct_battle_gato_song_palette", "palette"),
                ("ct_battle_gato_song_animations", "animations"),
            ]:
                block = re.search(symbol + r".*?=\s*\{(.*?)\};", source, re.S)
                self.assertIsNotNone(block)
                values = list(map(int, re.findall(r"\d+", block.group(1))))
                if key == "tiles":
                    expected = [
                        int.from_bytes(frame[i : i + 4], "little")
                        for frame in self.data["gato_song"][key]
                        for i in range(0, 128, 4)
                    ]
                elif key == "animations":
                    expected = [value for group in self.data["gato_song"][key] for value in group]
                else:
                    expected = self.data["gato_song"][key]
                self.assertEqual(values, expected)


if __name__ == "__main__":
    unittest.main()
