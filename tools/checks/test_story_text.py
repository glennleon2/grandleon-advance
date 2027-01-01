"""Check DS story bindings, branch-safe choices and dialogue restorations."""

import json
from pathlib import Path
import re
import struct
import unittest

import toolpath  # noqa: F401
import visit_rooms
from cartridge import GAME, GAME_SYMBOLS
from emulator_test import symbol
from extract_events import display_string
from dialogue_restoration import NAMES, catalog, character_names, restore
from dialogue_layout import flow_text, page_windows, windows
from dream_text import decode, message_buttons, message_characters
from extras_text import clean
from story_text import StoryText, choice_layout

ROOT = Path(__file__).resolve().parents[2]

# The 1999 A.D. rooms' own dialogue has no original record.
VISIT_TABLE = visit_rooms.TEXT_TABLE


class StoryTextTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = ROOT / "build/generated/nds"
        cls.scenes = json.loads((ROOT / "build/generated/events-manifest.json").read_text())[
            "scenes"
        ]
        cls.story = StoryText(cls.scenes)
        cls.messages = json.loads((ROOT / "build/generated/event-dialogue.json").read_text())

    def test_complete_original_catalog_has_verified_bank_bindings(self):
        original = [key for key in self.messages if not key.startswith(f"{VISIT_TABLE:06X}:")]
        self.assertEqual(len(original), 4341)
        self.assertEqual(len(self.messages), len(original) + len(visit_rooms.text_records()))
        self.assertEqual(len(self.story.bindings), 26)
        for key in self.messages:
            table, index = (int(part, 16) for part in key.split(":"))
            if table != VISIT_TABLE:
                self.assertEqual(len(self.story.bindings[table]), 1)
            self.assertLess(index, 256)

    def test_both_scripts_round_trip_on_cartridge(self):
        snes = json.loads((self.root.parent / "event-dialogue-snes.json").read_text())
        self.assertEqual(
            set(snes), {k for k in self.messages if not k.startswith(f"{VISIT_TABLE:06X}:")}
        )
        self.assertNotRegex("\n".join(snes.values()), r"(?i)\b(?:Gran|Leon|Grandleon)\b")
        self.assertIn("OZZIE:", snes["384650:56"])
        self.assertIn("Masamune", snes["384650:81"])
        rom = GAME.read_bytes()

        def address(name):
            return symbol(GAME_SYMBOLS, name) - 0x08000000

        roots = struct.unpack_from("<256H", rom, address("event_text_roots"))
        lookup = address("event_text_lookup")
        data = address("event_text_data")
        records = address("event_texts")
        for i, (key, ds) in enumerate(sorted(self.messages.items())):
            table, index = (int(part, 16) for part in key.split(":"))
            actual, first, second = struct.unpack_from("<III", rom, records + 12 * i)
            self.assertEqual(actual, table << 8 | index)
            for offset, text in ((first, ds), (second, snes.get(key, ds))):
                expected = display_string(text).encode("latin1") + b"\0"
                self.assertEqual(offset >> 31, bool(re.match(rb"\r|  [^ ]", expected)), key)
                bit = (data + (offset & 0x7FFFFFFF)) * 8
                base = roots[0]
                for byte in expected:
                    for _ in range(4):
                        bits = int.from_bytes(rom[bit // 8 : bit // 8 + 2], "little") >> (bit % 8)
                        (entry,) = struct.unpack_from(
                            "<H", rom, lookup + 2 * (16 * base + (bits & 15))
                        )
                        if entry >> 12:
                            break
                        base = entry
                        bit += 4
                    else:
                        self.fail(f"Invalid dialogue code at {key}")
                    self.assertEqual(entry & 255, byte, key)
                    bit += entry >> 12
                    base = roots[byte]

    def test_restorations_match_source_and_preserve_names(self):
        characters = message_characters((self.root / "nitrofs/msg/big/msgcmn.fnt").read_bytes())
        keys = {(patch["table"], patch["index"]) for patch in catalog()["patches"]}
        for table, index in keys:
            rows = json.loads((self.root / "messages" / f"{table}.json").read_text())["rows"]
            value, unknown = decode(
                bytes.fromhex(rows[index]["raw_hex"]),
                characters,
                button_labels=message_buttons(table, index),
            )
            self.assertIsNone(unknown)
            value = restore(table, index, value)
            for name in NAMES:
                self.assertNotRegex(value, r"\b" + name + r"\b")

    def test_magus_speeches_keep_time_with_his_theme(self):
        self.assertEqual(
            {(edit["table"], edit["index"]) for edit in catalog()["timing"]},
            {("mest1", 90), ("mest1", 91), ("mest1", 92)},
        )
        # The SNES holds, with one unit more on the last two, whose DS lines are shorter.
        for index, holds in (("5A", ["AG", "AI"]), ("5B", ["AG", "AH"]), ("5C", ["AH"])):
            value = self.messages[f"374AE0:{index}"]
            self.assertEqual(re.findall("\x03([A-P]{2})", value), holds)
            self.assertNotIn("\x05", value)
            self.assertTrue(value.endswith("\x04"))
        self.assertTrue(self.messages["374AE0:5B"].endswith("howl.\x03AG Very well.\x03AH\x04"))

    def test_tier_question_leaves_room_for_its_answers(self):
        edits = [edit for edit in catalog()["wording"] if edit["table"] == "comu0"]
        self.assertEqual([edit["index"] for edit in edits], list(range(43, 49)))
        for tier, edit in enumerate(edits, 1):
            line = restore(
                "comu0", edit["index"], f"Pit Boss: You want to enter a Tier {tier} battle?"
            )
            self.assertEqual(line, f"Pit Boss: You want to enter in Tier {tier}?")
            self.assertEqual(windows(line + "\n  Enter.\n  Cancel."), 1)

    def test_shop_note_is_signed(self):
        self.assertTrue(self.messages["384650:6C"].endswith(" -Melchior"))

    def test_choice_reflow_keeps_original_result_lines(self):
        value = "One prompt line\n  Yes.\n  No."
        self.assertEqual(choice_layout(value, 6, 11), "One prompt line\n\r  Yes.\n  No.")
        value = "First line\nSecond line\n  Yes.\n  No."
        self.assertEqual(
            choice_layout(value, 11, 6).splitlines(), ["First line Second line", "  Yes.", "  No."]
        )
        with self.assertRaises(ValueError):
            choice_layout("  A\n  B\n  C", 2, 1)
        # A long question keeps its answers, however they fit; a longer one gives them a page.
        question = "Do you want to hear how the old bridge was built? "
        value = question * 2 + "\nWell?\n  Yes.\n  No."
        self.assertNotIn("\f", choice_layout(value, 11, 11))
        value = question * 5 + "\nWell?\n  Yes.\n  No."
        self.assertEqual(choice_layout(value, 11, 11).split("\f")[-1], "\r\r  Yes.\n  No.")

    def test_renamed_party_and_vehicle_use_runtime_markers(self):
        self.assertEqual(
            character_names("{Crono} and Ayla board Epoch."),
            "\x01\x13 and \x01\x18 board \x01\x20.",
        )
        for value in self.messages.values():
            self.assertIsNone(re.search(r"\{(?:" + "|".join(NAMES) + r")\}", value))
            self.assertNotRegex(value.replace("Frog King", ""), r"\b(?:" + "|".join(NAMES) + r")\b")
        self.assertEqual(character_names("Frog and the Frog King"), "\x01\x17 and the Frog King")

    def test_prose_flows_without_changing_pages_names_or_structured_lines(self):
        self.assertEqual(
            flow_text("Short old line\nwith room for more."), "Short old line with room for more."
        )
        self.assertEqual(
            flow_text("Short old line\nwith room for more.\n"), "Short old line with room for more."
        )
        self.assertEqual(
            flow_text("Board \x01\x20\nright now.\fNext\npage.\vLast\npage."),
            "Board \x01\x20 right now.\fNext page.\vLast page.",
        )
        for value in (
            "Question:\n  Yes\n  No",
            "One\n\nTwo",
            "\x01\x13: Hello\n\x01\x14: Hi!",
            "`Song\nlyrics`",
        ):
            self.assertEqual(flow_text(value), value)

    def test_paragraphs_flow_beside_structured_lines(self):
        self.assertEqual(
            flow_text("\x01\x13: Hello there,\nmy friend.\n\x01\x14: Hi!"),
            "\x01\x13: Hello there, my friend.\n\x01\x14: Hi!",
        )
        self.assertEqual(flow_text("A well-\nknown road."), "A well-known road.")
        self.assertEqual(flow_text("Where were--\nOh, it is you."), "Where were-- Oh, it is you.")
        # The options stay on the rows the event script counts.
        self.assertEqual(
            flow_text("Will you\ncome along?\n  Yes.\n  No."),
            "Will you come along?\n\r  Yes.\n  No.",
        )

    def test_a_page_opens_only_the_windows_it_needs(self):
        sentence = "The road to the castle runs through the old forest. "
        self.assertEqual(windows(sentence), 1)
        self.assertEqual(windows(sentence * 4), 2)
        self.assertEqual([page.count(".") for page in page_windows(sentence * 5)], [2, 2, 1])
        # The last words of a full page share their window with the next page.
        self.assertEqual(flow_text(sentence * 4 + "\fTake care.").count("\f"), 0)
        self.assertEqual(flow_text("Hello.\fTake care."), "Hello.\fTake care.")

    def test_no_page_ends_with_blank_rows_before_its_wait(self):
        self.assertEqual(
            flow_text("\x01\x13...\n\n\n\x05AK\v\x01\x13!\n\n\x05AK\x04"),
            "\x01\x13...\x05AK\v\x01\x13!\x05AK\x04",
        )
        self.assertEqual(flow_text("Sign:\n\nEast"), "Sign:\n\nEast")
        for key, text in self.messages.items():
            self.assertNotRegex(text, r"\n(?:[\x03\x05][A-P]{2})*(?:[\f\v\x04]|$)", key)

    def test_rank_spacing_and_source_y_button_are_decoded(self):
        characters = self.story.characters
        self.assertEqual(decode(b"\xc2\x8d\x02", characters), (" ", None))
        with self.assertRaises(ValueError):
            decode(b"\xc2\x02", characters)
        self.assertEqual(message_buttons("cmes0", 94)[0x9C], "Y")

    def test_accented_sake_survives_shared_catalog_cleaning(self):
        self.assertEqual(clean("Toma's Spirits"), "Toma's Saké")
        self.assertIn("saké", self.messages["384A50:5D"])

    def test_story_item_notices_use_original_inventory_selector(self):
        for value in self.messages.values():
            self.assertNotIn("\x01\x21", value)


if __name__ == "__main__":
    unittest.main()
