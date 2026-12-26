"""Exact packet, ROM inclusion, dictionary and source-audio preservation checks."""

import hashlib
import json
import random
import struct
import unittest

import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS
from extract_assets import ROOT
import storage_codec as codec


class Storage(unittest.TestCase):
    def test_byte_blocks_and_truncated_references(self):
        rng = random.Random(483)
        for size in (0, 1, 4, 12, 13, 255, 256, 4097):
            for data in (bytes([7]) * size, bytes(rng.randrange(16) for _ in range(size))):
                block = codec.encode(data)
                self.assertEqual(codec.decode(block, len(data)), data)
                with self.assertRaises(ValueError):
                    codec.decode(block[:-1], len(data))
        for invalid in (b"", b"\0\0\0", b"\xf0\xff"):
            with self.assertRaises(ValueError):
                codec.decode(invalid, 16)

    def test_word_dictionary_window_and_reset(self):
        rng = random.Random(817)
        words = [rng.randrange(100) for _ in range(12000)]
        words[3000:6000] = words[:3000]
        encoder = codec.WordEncoder(words)
        history = []
        for start in range(0, len(words), 80):
            end = min(start + 80, len(words))
            block = encoder.encode(start, end)
            self.assertEqual(codec.decode_words(block, end - start, history), words[start:end])
            history = (history + words[start:end])[-4096:]
            if start == 7920:
                encoder.reset(end)
                history = []

    def test_linked_music_preserves_each_wave(self):
        from emulator_test import symbol

        directory = ROOT / "build"
        symbols = GAME_SYMBOLS
        rom = GAME.read_bytes()
        manifest = json.loads((directory / "generated/music-manifest.json").read_text())
        rom_base = 0x08000000
        table = symbol(symbols, "ct_music_waves") - rom_base
        data = symbol(symbols, "_sdata")
        data_end = symbol(symbols, "_edata")
        initial = symbol(symbols, "_sidata")
        descriptor = struct.Struct("<3I")
        for wave, row in enumerate(manifest["wave_layouts"]):
            with self.subTest(wave=wave):
                address, length, loop = descriptor.unpack_from(rom, table + wave * descriptor.size)
                self.assertEqual((length, loop), (row["length"], row["loop"]))
                if data <= address < data_end:
                    address = initial + address - data
                start = address - rom_base
                stored = rom[start : start + row["stored_bytes"]]
                samples = stored if len(stored) == length else stored[::2]
                self.assertEqual(hashlib.sha256(stored).hexdigest(), row["stored_sha256"])
                self.assertEqual(hashlib.sha256(samples).hexdigest(), row["sample_sha256"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
