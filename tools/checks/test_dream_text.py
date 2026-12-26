"""Check recovered dialogue against the shipped English message payloads."""

import json
import unittest

import toolpath  # noqa: F401
from dream_text import adapt_instructions, decode, message_buttons, message_characters
from extract_nds_assets import ROOT


class DreamTextTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = ROOT / "build/generated/nds"
        font = (cls.root / "nitrofs/msg/big/msgcmn.fnt").read_bytes()
        cls.characters = message_characters(font)

    def source_message(self, table, index, arena_index=None):
        rows = json.loads((self.root / "messages" / f"{table}.json").read_text())["rows"]
        text, unknown = decode(
            bytes.fromhex(rows[index]["raw_hex"]),
            self.characters,
            arena_index,
            message_buttons(table, index),
        )
        return (adapt_instructions(text, table, index) if text is not None else None), unknown

    def test_shade_reward_notice_keeps_character_and_stats(self):
        text, unknown = self.source_message("exms3", 156)
        self.assertIsNone(unknown)
        self.assertEqual(
            text, "    \x01\x14's latent powers awakened.\nSpeed, Accuracy, and Stamina improved!"
        )

    def test_four_way_race_prompt_retains_all_choices(self):
        text, unknown = self.source_message("ques0", 44)
        self.assertIsNone(unknown)
        self.assertEqual(
            text.splitlines(), ["  Steel Runner", "  Green Ambler", "  Catapult", "  G.I. Jogger"]
        )

    def test_race_labels_retain_number_and_name(self):
        text, unknown = self.source_message("mesk0", 16)
        self.assertIsNone(unknown)
        self.assertEqual(
            text.splitlines(),
            [
                "  No. 1 Steel Runner",
                "  No. 2 Green Ambler",
                "  No. 3 Catalack",
                "  No. 4 G.I. Jogger",
            ],
        )

    def test_arena_stats_heading_keeps_compact_layout(self):
        text, unknown = self.source_message("comu0", 38, 38)
        self.assertIsNone(unknown)
        self.assertFalse(text.startswith((" ", "\n")))

    def test_item_notice_uses_separate_packed_item_substitution(self):
        self.assertEqual(self.source_message("comu0", 19, 19), ("    Obtained \x01\x21!", None))

    def test_dynamic_name_uses_current_six_character_crono_name(self):
        text, unknown = self.source_message("cmes3", 0)
        self.assertIsNone(unknown)
        self.assertEqual(text, "\x01\x18: \x01\x13!")

    def test_number_retains_full_source_parameter(self):
        text, unknown = self.source_message("mesk0", 33)
        self.assertIsNone(unknown)
        self.assertTrue(text.startswith("\x01\x0f?"))

    def test_timed_auto_close_preserves_source_delay_count(self):
        self.assertEqual(self.source_message("kmes1", 144), ("A tidal wave!\x05AI\x04", None))

    def test_repeated_calls_keep_every_automatic_page(self):
        text, unknown = self.source_message("kmes2", 5)
        self.assertIsNone(unknown)
        self.assertEqual(text.count("\v"), 3)
        self.assertEqual(text.count("\x05AI"), 3)
        self.assertTrue(text.endswith("    Glenn!"))

    def test_factory_codes_name_the_buttons_that_enter_them(self):
        for index, code in (
            (0x3E, "A, B, L, or R"),
            (0x3F, "CODE: L A B R"),
            (0x40, "Pattern 00: L A\nPattern 01: B B"),
        ):
            text, unknown = self.source_message("mesk3", index)
            self.assertIsNone(unknown)
            self.assertIn(code, text)
            self.assertNotRegex(text, r"\b[XY]\b")

    def test_current_epoch_instructions_name_existing_controls(self):
        for index in (36, 41):
            text, unknown = self.source_message("mesi0", index)
            self.assertIsNone(unknown)
            self.assertIn("R Button", text)
            self.assertIn("+Control Pad", text)
            self.assertNotIn("L Button and R Button", text)
        text, unknown = self.source_message("mesi0", 4)
        self.assertIsNone(unknown)
        self.assertIn("L Button and R Button", text)
        self.assertIn("A Button", text)

    def test_note_and_spacing_use_existing_font_glyphs(self):
        text, unknown = self.source_message("mess0", 3)
        self.assertIsNone(unknown)
        self.assertEqual(text.count("`"), 4)
        self.assertIsNone(self.source_message("kmes0", 44)[1])
        self.assertIsNone(self.source_message("mesi0", 0)[1])

    def test_unknown_and_truncated_controls_remain_rejected(self):
        self.assertEqual(decode(bytes.fromhex("c6fe02"), self.characters), (None, "C6FE"))
        self.assertEqual(decode(bytes.fromhex("c69c02"), self.characters), (None, "C69C"))
        with self.assertRaises(ValueError):
            decode(bytes.fromhex("c6953902"), self.characters)
        with self.assertRaises(ValueError):
            decode(bytes.fromhex("c695c69602"), self.characters)

    def test_every_compiled_message_is_converted(self):
        manifest = json.loads((self.root / "dream-text.json").read_text())
        self.assertEqual(manifest["converted_messages"], 4278)
        self.assertEqual(manifest["unconverted_messages"], [])


if __name__ == "__main__":
    unittest.main()
