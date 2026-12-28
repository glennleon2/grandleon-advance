"""Checks the DS name changes and the names the player can change."""

import json
import re
import unittest

import toolpath  # noqa: F401
import ds_names
from dialogue_restoration import NAMES, name_letters
from extract_assets import ROOT


class DsNames(unittest.TestCase):
    def test_characters_and_swords_are_renamed_in_running_text(self):
        for original, shown in (
            ("Ozzie, Flea and Slash fled.", "Vynega, Mayon\u00e9 and Soizo fled."),
            ("Slasher II", "Soyabane II"),
            ("Flea's favorite", "Mayon\u00e9's favorite"),
            ("\x03AGSlash!", "\x03AGSoizo!"),
        ):
            with self.subTest(text=original):
                self.assertEqual(ds_names.rename_characters(original), shown)

    def test_the_word_and_the_techs_keep_slash(self):
        for text in ("Slash 'em!", "Slash attack", "Wind Slash", "Slurp Slash", "Slashed prices"):
            with self.subTest(text=text):
                self.assertEqual(ds_names.rename_characters(text), text)

    def test_names_become_letters_and_fixed_terms_stay(self):
        self.assertEqual(name_letters("Crono's house"), "\x13's house")
        self.assertEqual(name_letters("Marle and Epoch"), "\x14 and \x1a")
        for text in ("Frog Squash", "Robo Tackle", "Chrono Trigger"):
            with self.subTest(text=text):
                self.assertEqual(name_letters(text), text)

    def test_no_dialogue_shows_a_former_name(self):
        messages = json.loads(
            (ROOT / "build/generated/event-dialogue.json").read_text(encoding="utf-8")
        )
        former = re.compile(r"\b(?:Ozzie|Flea|Slasher|" + "|".join(NAMES[:3]) + r")\b")
        for key, text in messages.items():
            with self.subTest(key=key):
                self.assertIsNone(former.search(text))


if __name__ == "__main__":
    unittest.main()
