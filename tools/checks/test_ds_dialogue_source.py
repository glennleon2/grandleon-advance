"""Check the native bindings used by the remaining DS dialogue controls."""

import json
import struct
import unicodedata
import unittest

import toolpath  # noqa: F401
from dream_text import message_characters
from extract_nds_assets import ROOT, sha256
from nds_program import ARM9_DECODED_SHA256


class DsDialogueSourceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.arm9 = (ROOT / "build/re/nds/arm9-decoded.bin").read_bytes()
        if sha256(cls.arm9) != ARM9_DECODED_SHA256:
            raise ValueError("Changed DS dialogue interpreter")
        cls.programs = json.loads((ROOT / "build/re/nds/decoded-programs.json").read_text())
        cls.overlay12 = (ROOT / "build/re/nds/overlay_12-decoded.bin").read_bytes()
        cls.overlay0 = (ROOT / "build/re/nds/overlay_00-decoded.bin").read_bytes()

    def test_arm9_uses_ram_base_instead_of_rom_file_offset(self):
        source = self.programs[0]["source"]
        self.assertEqual(source["rom_offset"], 0x4000)
        self.assertEqual(source["load_address"], 0x02000000)

    def test_english_crono_alias_has_the_same_default(self):
        names = []
        for slot in (0, 8):
            raw = self.arm9[0x552B8 + slot * 16 : 0x552B8 + (slot + 1) * 16]
            names.append(unicodedata.normalize("NFKC", raw.split(b"\0", 1)[0].decode("shift_jis")))
        self.assertEqual(names, ["Crono", "Crono"])
        self.assertEqual(struct.unpack_from("<I", self.arm9, 0x38C50)[0], 0xE5985064)
        self.assertEqual(struct.unpack_from("<I", self.overlay12, 0x48AC)[0], 0xE3A01008)
        self.assertEqual(struct.unpack_from("<I", self.overlay12, 0x48E8)[0], 0xE1C23FBA)
        self.assertEqual(struct.unpack_from("<I", self.overlay12, 0x48FC)[0], 0xE3A0200C)

    def test_number_parameter_preserves_all_three_bytes(self):
        words = struct.unpack_from("<11I", self.overlay0, 0x9794)
        self.assertEqual(words[1], 0xE0800080)  # index * 3
        self.assertEqual(words[5:8], (0xE7D12000, 0xE5D31001, 0xE5D30002))
        self.assertEqual(words[8:10], (0xE1821401, 0xE1810800))

    def test_delay_shifts_retain_32_frame_units(self):
        words = struct.unpack_from("<2I", self.arm9, 0x38588)
        self.assertEqual(words, (0xE1A01A81, 0xE1A01821))
        for count in (4, 6, 8, 10, 12, 14):
            self.assertEqual(((count << 21) & 0xFFFFFFFF) >> 16, count * 32)

    def test_font_spacing_and_note_bindings_are_checked(self):
        font = (ROOT / "build/generated/nds/nitrofs/msg/big/msgcmn.fnt").read_bytes()
        characters = message_characters(font)
        self.assertEqual(characters[0x62], "`")
        self.assertEqual(characters[0x75], " ")
        self.assertEqual(characters[0x7F], " ")
        damaged = bytearray(font)
        offset = struct.unpack_from("<I", damaged, 0x10C + 0x75 * 4)[0]
        damaged[offset + 2] = 1
        with self.assertRaises(ValueError):
            message_characters(damaged)


if __name__ == "__main__":
    unittest.main()
