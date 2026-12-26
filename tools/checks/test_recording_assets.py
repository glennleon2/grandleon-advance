"""Direct-ROM checks for the original Arris recording resources."""

import json
import os
from pathlib import Path
import re
import unittest

import toolpath  # noqa: F401
import extract_opening_assets as opening
import extract_world_ambient as ambient
import opening_content as content


class RecordingAssets(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = opening.read_rom()
        cls.generated = Path(os.environ.get("CTA_GENERATED", opening.ROOT / "build/generated"))
        cls.source = (cls.generated / "world_ambient_assets.c").read_text()

    def array(self, name):
        match = re.search(
            r"const uint(?:8|16|32)_t " + name + r"\[[^\n]*?=\s*\{(.*?)\n\};", self.source, re.S
        )
        self.assertIsNotNone(match, name)
        return list(map(int, re.findall(r"\d+", match[1])))

    def test_sparse_era7_uses_its_original_descriptor_and_complete_objects(self):
        self.assertEqual(content.WORLD_ERAS, tuple(range(8)))
        self.assertEqual(content.SCENE_ORDER[95:97], (498, 503))
        manifest = json.loads((self.generated / "world-ambient-manifest.json").read_text())
        self.assertEqual(set(manifest["eras"]), set(map(str, range(8))))
        for era in content.WORLD_ERAS:
            self.assertIn(f"[{era}]={{ct_world{era}_script", self.source)
        descriptor = ambient.descriptor(self.rom, 7)
        objects = opening.packet(self.rom, 0x6FDF0, descriptor[12])
        self.assertEqual(len(objects), 8192)
        # Packet2 straddles two4KiB slots; the source80 skip preserves the
        # second half rather than clearing/truncating it.
        native = ambient.obj_tiles(self.rom, descriptor)
        expected = b"".join(
            opening.gba_video.pack4(tile) for tile in opening.maps.decode_tiles(objects, 4)
        )
        self.assertEqual(native[:8192], expected)

    def test_globe_gba_pixels_preserve_original_chr_map_and_palette_selection(self):
        chars = list(opening.maps.decode_tiles(opening.packet(self.rom, 0x6FE20, 0x22), 2))
        original = ambient.words(opening.packet(self.rom, 0x6FF40, 2))
        native = self.array("ct_recording_cloud_map")
        packed = b"".join(
            word.to_bytes(4, "little") for word in self.array("ct_recording_cloud_tiles")
        )
        self.assertEqual(len(native), 2048)
        for source, destination in zip(original, native):
            tile = chars[source & 1023]
            for y in range(8):
                for x in range(8):
                    sx = 7 - x if source & 0x4000 else x
                    sy = 7 - y if source & 0x8000 else y
                    value = tile[sy * 8 + sx]
                    dx = 7 - x if destination & 1024 else x
                    dy = 7 - y if destination & 2048 else y
                    byte = packed[(destination & 1023) * 32 + dy * 4 + dx // 2]
                    actual = (byte >> (4 * (dx & 1))) & 15
                    self.assertEqual(
                        0 if not value else ((source >> 10) & 7) * 4 + value,
                        0 if not actual else (destination >> 12) * 16 + actual,
                    )

    def test_recording_objects_palette_shake_and_fade_tables_are_original(self):
        source_objects = opening.packet(self.rom, 0x6FDF0, 2)
        packed = b"".join(
            word.to_bytes(4, "little") for word in self.array("ct_recording_obj_tiles")
        )
        expected = b"".join(
            opening.gba_video.pack4(tile) for tile in opening.maps.decode_tiles(source_objects, 4)
        )
        self.assertEqual(packed, expected)
        self.assertEqual(
            self.array("ct_recording_obj_palette"),
            ambient.words(opening.packet(self.rom, 0x6FEA0, 1)),
        )
        self.assertEqual(bytes(self.array("ct_world_shake_bytes")), self.rom[:448])
        self.assertEqual(bytes(self.array("ct_world_color_steps")), self.rom[0x22062:0x220A2])


if __name__ == "__main__":
    unittest.main(verbosity=2)
