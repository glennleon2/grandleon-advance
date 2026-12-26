"""The replay layout reader must reject a different cartridge's native bytes."""

import unittest

import toolpath  # noqa: F401
from cartridge import GAME, GAME_ELF, GAME_SYMBOLS
from emulator_test import symbol
from native_layout import ElfLayout


class NativeArtifactBinding(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.elf = ElfLayout(GAME_ELF)
        cls.rom = GAME.read_bytes()

    def test_actual_native_load_bytes_and_shared_symbols_match(self):
        self.assertGreater(self.elf.verify_cartridge(self.rom), 0x10000)
        original = self.elf.symbols()
        for name in ("g_world", "g_boot_debug", "ct_opening_scenes"):
            self.assertEqual(original[name], symbol(GAME_SYMBOLS, name))

    def test_one_changed_native_instruction_refuses_the_layout(self):
        changed = bytearray(self.rom)
        changed[0xC0] ^= 1
        with self.assertRaisesRegex(ValueError, "ELF/cartridge mismatch"):
            self.elf.verify_cartridge(changed)


if __name__ == "__main__":
    unittest.main(verbosity=2)
