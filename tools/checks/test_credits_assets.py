"""Original-ROM comparisons for all five native FF01/61 staff-credit pages."""

import ctypes as C
import hashlib
import json
import unittest

import toolpath  # noqa: F401
from roms import snes_rom
from extract_assets import ROOT, ROM_SHA256, read_rom
from snes_oracle import TESTED_CORE_SHA256
from extract_credits_assets import (
    NAME_LETTER_GAP,
    NAME_LINE_PITCH,
    NAME_WORD_GAP,
    OVERLAY_OFFSET,
    ROLE_LETTER_GAP,
    ROLE_WORD_GAP,
    compose_page,
    native_text,
    page_lines,
    pages,
    staff_letters,
)
from lz import lz_decompress
from snes_oracle import SnesOracle
from snes_state import SnesState


class CreditsTests(unittest.TestCase):
    def test_generated_identity_and_complete_source_streams(self):
        directory = ROOT / "build/generated"
        manifest = json.loads((directory / "credits-assets-manifest.json").read_text())
        self.assertEqual(manifest["rom_sha256"], ROM_SHA256)
        self.assertEqual(manifest["core_sha256"], TESTED_CORE_SHA256)
        for name, digest in manifest["files"].items():
            self.assertEqual(hashlib.sha256((directory / name).read_bytes()).hexdigest(), digest)
        original = pages(lz_decompress(read_rom(), OVERLAY_OFFSET))
        self.assertEqual(len(original), 5)
        for row, source in zip(manifest["pages"], original):
            self.assertEqual(row["names"], source["names"])
            self.assertEqual(row["roles"], source["roles"])
        # The source stream keeps its misspelling; the native page corrects it.
        self.assertEqual(original[0]["roles"][1]["text"], "DIRECTER")
        self.assertEqual(native_text(original[0]["roles"][1]), "DIRECTOR")
        self.assertEqual(native_text(original[4]["roles"][0]), "GRAPHICS")
        self.assertEqual(original[4]["names"][2]["text"], "TETSUYA TAKAHASHI")

    def test_letters_and_lines_are_evenly_spaced(self):
        rom = snes_rom()
        decoded = pages(lz_decompress(read_rom(rom), OVERLAY_OFFSET))
        letters = staff_letters()
        for page in decoded:
            compose_page(page, *letters)  # raises when letters overlap or leave the screen
            lines = list(page_lines(page, *letters))
            records = page["names"] + page["roles"]
            self.assertEqual(len(lines), len(records))
            for index, (record, (_, placed)) in enumerate(zip(records, lines)):
                is_name = index < len(page["names"])
                letter_gap = NAME_LETTER_GAP if is_name else ROLE_LETTER_GAP
                word_gap = NAME_WORD_GAP if is_name else ROLE_WORD_GAP
                expected = [
                    word_gap if gap == " " else letter_gap
                    for gap in self.separators(native_text(record))
                ]
                actual = [
                    right[0] - left[0] - len(left[1][0]) for left, right in zip(placed, placed[1:])
                ]
                self.assertEqual(actual, expected, record["text"])
            tops = sorted(y for y, _ in lines[: len(page["names"])])
            self.assertTrue(all(b - a >= NAME_LINE_PITCH for a, b in zip(tops, tops[1:])))

    @staticmethod
    def separators(text):
        """For each letter after the first, a space when a new word starts there."""
        return [" " if text[at - 1] == " " else "" for at in range(1, len(text)) if text[at] != " "]

    def test_all_five_pages_match_original_static_ppu_and_timing(self):
        decoded = pages(lz_decompress(read_rom(), OVERLAY_OFFSET))
        oracle = SnesOracle(snes_rom())
        self.assertEqual(oracle.system["core_sha256"], TESTED_CORE_SHA256)
        seen = set()
        active = 0
        last_count = 0
        font = None
        try:
            oracle.run(2700)
            # The ordinary idle attract reaches all five original pages.
            # No ROM, live WRAM or save writes prepare these source entries.
            for _ in range(11000):
                oracle.run(1)
                ram = oracle.wram()
                count = int.from_bytes(ram[8:10], "little")
                page = ram[0x382]
                if ram[0x384] != 0x61 or not 1 <= page <= 5:
                    continue
                if count == 1 and page not in seen:
                    active = page
                    last_count = 0
                    raw = C.string_at(oracle.lib.retro_get_memory_data(3), 65536)
                    expected = decoded[page - 1]
                    self.assertEqual(
                        raw[0x800:0x1000],
                        bytes(v for w in expected["map"] for v in (w & 255, w >> 8)),
                    )
                    snapshot = C.create_string_buffer(oracle.lib.retro_serialize_size())
                    self.assertTrue(oracle.lib.retro_serialize(snapshot, len(snapshot)))
                    self.assertEqual(SnesState(snapshot.raw).oam, expected["snes_oam"])
                    if font is None:
                        font = raw[:2048]
                    self.assertEqual(raw[:2048], font)
                if active == page and count == last_count + 1 and count <= 105:
                    self.assertEqual(
                        ram[0x38D], count if count < 15 else 15 if count <= 90 else 105 - count
                    )
                    self.assertEqual(bool(ram[0]), count == 105)
                    last_count = count
                    if count == 105:
                        seen.add(page)
                        active = 0
                        if len(seen) == 5:
                            break
            self.assertEqual(seen, set(range(1, 6)))
        finally:
            oracle.lib.retro_unload_game()
            oracle.lib.retro_deinit()


if __name__ == "__main__":
    unittest.main(verbosity=2)
