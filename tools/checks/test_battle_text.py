"""Checks that the battle's top window spells its words out on one line."""

import json
import re
import unittest

import toolpath  # noqa: F401
import dream_content
import extract_battle_assets
from battle_text import DATA, DESCRIPTION_PIXELS, MESSAGE_PIXELS, full_words, letter_case, spoken
from dialogue_restoration import widest_names
from extract_assets import ROOT, read_rom
from item_details import pixel_width

ABBREVIATIONS = re.compile(
    r"\b(?:Mg|Mag|mag|M def|[Dd]ef|[Pp]wr|[Pp]hys|Att|Ult|Exp|Pts|Dbl)\b|\bw/|\bMax HP\b|\btech\."
)


class BattleText(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        rom = read_rom()
        cls.descriptions = extract_battle_assets.descriptions(rom)
        cls.messages = extract_battle_assets.battle_messages(rom)

    def check_lines(self, lines, limit):
        for index, line in enumerate(lines):
            with self.subTest(index=index, line=line):
                self.assertIsNone(ABBREVIATIONS.search(line))
                self.assertLessEqual(pixel_width(widest_names(line)), limit)

    def test_every_line_is_spelled_out_and_fits(self):
        for lines in self.descriptions.values():
            self.check_lines(lines, DESCRIPTION_PIXELS)
        self.check_lines(self.messages, MESSAGE_PIXELS)

    def test_known_lines(self):
        self.assertEqual(self.descriptions["item"][187], "Ups attack power to the max")
        self.assertEqual(self.descriptions["tech"][21], "Ups ally's physical defense")
        self.assertEqual(self.descriptions["tech"][32], "Damage all enemies with Max Shock")
        self.assertEqual(self.messages[46], "Grandleon decreases \x19's magic defense.")
        self.assertEqual(self.messages[103], "The Mother Brain left without the display...")

    def test_words_are_spaced(self):
        for line in [*self.descriptions["item"], *self.descriptions["tech"], *self.messages]:
            with self.subTest(line=line):
                self.assertNotRegex(line.replace("AmpliFire", ""), "[a-z][A-Z]")
        self.assertEqual(self.messages[12], "Breakdown")
        self.assertEqual(self.messages[13], "AmpliFire")
        self.assertEqual(self.messages[28], "AmpliFire Counterattack")
        self.assertEqual(self.messages[117], '"Bluuurp!" / Copying Dalton...')
        self.assertEqual(self.messages[120], '"Go! Golem Overlord...???"')

    def test_sentences_are_lowercase_and_names_are_not(self):
        self.assertEqual(self.messages[53], "Barrier Change/Only lightning damages.")
        self.assertEqual(self.messages[124], '"Take this!!!!"')
        self.assertEqual(self.messages[106], "Cyclone / Water")
        self.assertEqual(self.descriptions["tech"][66], "Attack enemy with X-Strike")
        self.assertEqual(
            dream_content.announcement("Lowers Defense and begins storing power."),
            "Lowers defense and begins storing power.",
        )
        self.assertEqual(
            dream_content.announcement("Magic Guard: Weak against physical attacks"),
            "Magic Guard: Weak against physical attacks",
        )

    def test_every_case_change_is_used_and_changes_a_line(self):
        root = ROOT / "build/generated/nds/messages/mon_tec.json"
        dream = [row["text"] for row in json.loads(root.read_text(encoding="utf-8"))["rows"]]
        shown = {
            *self.messages,
            *json.loads(DATA.read_text(encoding="utf-8"))["spoken"],
            *self.descriptions["item"],
            *self.descriptions["tech"],
            *map(letter_case, dream),
        }
        lines = json.loads(DATA.read_text(encoding="utf-8"))["letter_case"]
        self.assertEqual(len({line.lower() for line in lines}), len(lines))
        self.assertEqual(set(lines) - shown, set())

    def test_spoken_lines_are_quoted_and_leave_room_for_their_speaker(self):
        # The enemies that speak the longest lines (their AI scripts at CC:8B08).
        speakers = {
            "Go ahead! Try and attack...!": "Metal Mutant",
            "Go! Golem Overlord...???": "King Dalton",
            "What are you aiming at, you fool?": "Vynega the Great",
            "Heard about it from the ancestors!": "Yakra XIII",
            "Impossible! I'm...s...scared!": "Golem Overlord",
        }
        for line, words in json.loads(DATA.read_text(encoding="utf-8"))["spoken"].items():
            with self.subTest(line=line):
                quoted = spoken(line)
                self.assertRegex(quoted, r'^"[^"]+"( / [^"]+)?$')
                self.assertEqual(quoted.replace('"', ""), words.replace('"', ""))
                shown = f"{speakers.get(words, 'W' * 10)}: {quoted}"
                self.assertLessEqual(pixel_width(shown), MESSAGE_PIXELS)
                self.assertLess(len(shown), 64)
        self.assertEqual(self.messages[221], '"Chew on this!"')
        self.assertEqual(self.messages[192], '"Active Life" decreases defense power.')
        self.assertEqual(spoken("Water Wave!!"), "Water Wave!!")

    def test_a_line_that_would_not_fit_keeps_its_wording(self):
        self.assertEqual(full_words("Def pwr up", 20), "Def pwr up")
        self.assertEqual(full_words("Def pwr up", 200), "Defense power up")


if __name__ == "__main__":
    unittest.main()
