"""Check DS message button slots against native configuration and label data."""

import struct
import unicodedata
import unittest

import toolpath  # noqa: F401
from extract_nds_assets import ROOT, sha256
from nds_program import ARM9_DECODED_SHA256


class DsButtonBindingsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.arm9 = (ROOT / "build/re/nds/arm9-decoded.bin").read_bytes()
        if sha256(cls.arm9) != ARM9_DECODED_SHA256:
            raise ValueError("Changed DS message button bindings")

    def test_button_glyph_dispatch_reads_four_configuration_pointers(self):
        # 0180..019C are decoded glyph IDs, not independent byte controls.
        branches = struct.unpack_from("<4I", self.arm9, 0x38C20)
        self.assertEqual(branches, (0xEA000026, 0xEA000046, 0xEA000066, 0xEA000086))
        for address, offset in ((0x38CC0, 0x74), (0x38D44, 0x78), (0x38DC8, 0x7C), (0x38E4C, 0x80)):
            self.assertEqual(struct.unpack_from("<I", self.arm9, address)[0], 0xE5980000 | offset)

    def test_button_pointer_bindings_use_action_configuration_offsets(self):
        # ARM9:0202E8B0 binds the renderer to the live configuration.
        for address, words in (
            (0x2E8C0, (0xE28C1004, 0xE5831074)),
            (0x2E8C8, (0xE28C1006, 0xE5831078)),
            (0x2E8D0, (0xE28C2005, 0xE3A01000, 0xE583207C)),
            (0x2E8DC, (0xE28C2008, 0xE5900000, 0xE5832080)),
        ):
            self.assertEqual(
                struct.unpack_from("<" + str(len(words)) + "I", self.arm9, address), words
            )
        # The owning configuration pointer is root state + 0880.
        self.assertEqual(struct.unpack_from("<2I", self.arm9, 0x29788), (0xE2840D22, 0xE58C0000))

    def test_defaults_and_source_labels_are_a_b_x_y(self):
        words = struct.unpack_from("<16I", self.arm9, 0x2A158)
        self.assertEqual(
            words[:8],
            (
                0xE3A01080,
                0xE5C01884,
                0xE3A02008,
                0xE5C02886,
                0xE3A01040,
                0xE5C01885,
                0xE5C02886,
                0xE3A01002,
            ),
        )
        self.assertEqual(words[9:11], (0xE3A01004, 0xE5C01888))
        for pointer, label in zip(
            struct.unpack_from("<4I", self.arm9, 0x38F08), "ABXY", strict=True
        ):
            offset = pointer - 0x02000000
            raw = self.arm9[offset : self.arm9.index(0, offset)]
            self.assertEqual(unicodedata.normalize("NFKC", raw.decode("shift_jis")), label)


if __name__ == "__main__":
    unittest.main()
