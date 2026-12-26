"""Check native title assets against the verified original cartridge.

These checks decode the emitted graphics independently of the title extractor,
and compare its initialization and bytecode with an unmodified SNES boot. The
ARM task-state comparisons live in tests/test_title.c.
"""

from __future__ import annotations

import ast
import ctypes as C
from functools import lru_cache
import hashlib
import json
from pathlib import Path
import re
import unittest

import toolpath  # noqa: F401
from roms import snes_rom
from extract_assets import read_rom
from lz import lz_decompress
from snes_oracle import SnesOracle

ROOT = Path(__file__).resolve().parents[2]
CELLS = (
    8,
    0x11,
    0x13,
    0x15,
    0x17,
    0x44,
    0x5A,
    0x5C,
    0x5E,
    0x60,
    0x62,
    0x64,
    0x66,
    0x68,
    0x6C,
    0x6E,
    0x70,
    0x72,
    0xFE,
)


def planar4(source, tile, x, y):
    """SNES 4bpp: two bitplanes per 16-byte half, high bit at left."""
    start = tile * 32 + y * 2
    bit = 7 - x
    return sum(
        ((source[start + (plane // 2) * 16 + plane % 2] >> bit) & 1) << plane for plane in range(4)
    )


class BootAssets(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = (ROOT / "build/generated/boot_assets.c").read_text()
        cls.header = (ROOT / "build/generated/boot_assets.h").read_text()
        cls.manifest = json.loads((ROOT / "build/generated/boot-manifest.json").read_text())
        cls.rom = read_rom()
        cls.overlay = lz_decompress(cls.rom, 0x31313)
        cls.oracle = SnesOracle(snes_rom())
        cls.addClassCleanup(cls.oracle.close)
        # Find the first live NMI instead of relying on another emulator's
        # power-on/load duration. This identifies the original seed uniquely.
        for _ in range(300):
            cls.oracle.run(1)
            ram = cls.oracle.wram()
            if ram[0x384] == 2 and ram[8:10] == b"\x01\x00":
                cls.seed = ram
                cls.seed_frame = cls.oracle.frame
                break
        else:
            raise AssertionError("Original cartridge did not initialize its title")
        cls.seed_state_size = cls.oracle.lib.retro_serialize_size()
        cls.seed_state = C.create_string_buffer(cls.seed_state_size)
        if not cls.oracle.lib.retro_serialize(cls.seed_state, cls.seed_state_size):
            raise AssertionError("Original seed state could not be preserved")
        cls.oracle.run(1100 - cls.oracle.frame)
        if cls.oracle.lib.retro_get_memory_size(3) != 65536:
            raise AssertionError("Unexpected original VRAM size")
        cls.vram = C.string_at(cls.oracle.lib.retro_get_memory_data(3), 65536)

    @classmethod
    @lru_cache(maxsize=None)
    def data(cls, name):
        match = re.search(r"\b" + re.escape(name) + r"\[\d+\][^{;]*\{([^}]+)\}", cls.source)
        if not match:
            raise AssertionError("Missing generated title array " + name)
        return ast.literal_eval("[" + match[1] + "]")

    @classmethod
    def define(cls, name):
        match = re.search(r"^#define\s+" + re.escape(name) + r"\s+\((-?\d+)\)", cls.header, re.M)
        if not match:
            raise AssertionError("Missing generated title definition " + name)
        return int(match[1])

    def words(self, start, count):
        return [
            int.from_bytes(self.seed[p : p + 2], "little")
            for p in range(start, start + count * 2, 2)
        ]

    def test_manifest_records_exact_data_extents_and_provenance(self):
        manifest = self.manifest
        self.assertEqual(manifest["rom_sha256"], hashlib.sha256(self.rom).hexdigest())
        self.assertEqual(manifest["core_sha256"], self.oracle.system["core_sha256"])
        self.assertEqual(manifest["seed_frame"], self.seed_frame)
        self.assertEqual(manifest["source_overlay_offset"], 0x31313)
        self.assertEqual(manifest["source_overlay_bytes"], len(self.overlay))
        self.assertEqual(manifest["source_script"], [0x5B05, 0x5B99])
        sizes = {"uint8_t": 1, "uint16_t": 2, "uint32_t": 4}
        total = 0
        for name, entry in manifest["arrays"].items():
            values = self.data(name)
            self.assertEqual(len(values), entry["count"], name)
            size = sizes[entry["type"]]
            self.assertTrue(all(0 <= value < (1 << (8 * size)) for value in values), name)
            total += size * len(values)
        self.assertEqual(manifest["generated_bytes"], total)
        for name, expected in manifest["files"].items():
            self.assertEqual(
                hashlib.sha256((ROOT / "build/generated" / name).read_bytes()).hexdigest(), expected
            )

    def test_animation_bytecode_packages_and_math_tables_come_from_rom(self):
        for name, start, end in [("ctTitleScript", 0x5B05, 0x5B99), ("ctTitlePkg", 0x603F, 0x6212)]:
            self.assertEqual(
                bytes(self.data(name)), self.overlay[start - 0x3000 : end - 0x3000], name
            )
        self.assertEqual(self.data("ctTitleSlidePkg"), self.words(0x5D5D, 5))
        self.assertEqual(self.data("ctTitleSlideSpd"), self.words(0x5D67, 5))
        self.assertEqual(bytes(self.data("ctTitleSin")), self.rom[0xF900:0xFD00])

    def test_initialization_is_the_original_first_live_title_state(self):
        for name, start, count in [
            ("Reg", 0xA00, 16),
            ("Ctr", 0xA22, 16),
            ("Task", 0x920, 16),
            ("Vbl", 0x940, 8),
            ("Slide", 0x46, 5),
            ("Tgt", 0x50, 5),
            ("Wave", 0xC00, 64),
            ("PalShadow", 0x2200, 256),
        ]:
            self.assertEqual(self.data("ctTitleSeed" + name), self.words(start, count), name)
        self.assertEqual(
            self.data("ctTitleSeedCell"), [self.words(address, 1)[0] for address in CELLS]
        )
        self.assertEqual(bytes(self.data("ctTitleSeedOam")), self.seed[0x700:0x920])
        self.assertEqual(bytes(self.data("ctTitleSeedScratch")), self.seed[0xF0:0xFA])
        self.assertEqual(self.data("ctTitlePal0"), self.words(0x2000, 256))
        for name, address in [("IP", 0xA20), ("RET", 0xA30)]:
            self.assertEqual(self.define("CT_TITLE_SEED_" + name), self.words(address, 1)[0])
        for name, address in [
            ("SNDBUSY", 0x388),
            ("SNDCUR", 0x389),
            ("SNDREQ", 0x38A),
            ("BRI", 0x38D),
            ("BRIPER", 0x38E),
            ("BRICNT", 0x38F),
        ]:
            self.assertEqual(self.define("CT_TITLE_SEED_" + name), self.seed[address])
        self.assertEqual(self.seed[0x389], 0x30)  # Pendulum's original song.

    def test_reference_checkpoints_follow_the_same_cold_boot_seed(self):
        self.assertTrue(self.oracle.lib.retro_unserialize(self.seed_state, self.seed_state_size))
        self.oracle.frame = self.seed_frame
        frames, hashes = self.data("ctTitleTestFrames"), self.data("ctTitleTestHashes")
        self.assertEqual(len(frames), 14)
        self.assertEqual(len(frames), len(hashes))
        self.assertEqual(frames, sorted(set(frames)))
        for tick, expected in zip(frames, hashes):
            self.oracle.run(self.seed_frame + tick + 1 - self.oracle.frame)
            ram = self.oracle.wram()
            pieces = [
                ram[0xA00:0xA20],
                ram[0xA22:0xA30],
                ram[0xA20:0xA22],
                ram[0xA30:0xA32],
                ram[0x920:0x940],
                ram[0x940:0x950],
            ]
            # $FE is temporary task arithmetic, rather than state the next tick
            # reads; the original dispatcher overwrites it after the task.
            pieces += [ram[address : address + 2] for address in CELLS[:-1]]
            pieces += [
                ram[start:end]
                for start, end in (
                    (0x46, 0x50),
                    (0x50, 0x5A),
                    (0xC00, 0xC80),
                    (0x700, 0x920),
                    (0xF0, 0xFA),
                    (0x2200, 0x2400),
                )
            ]
            actual = 2166136261
            for byte in b"".join(pieces):
                actual = ((actual ^ byte) * 16777619) & 0xFFFFFFFF
            self.assertEqual(actual, expected, f"Original title tick {tick}")

    def test_cropped_mode7_map_retains_every_original_tile_and_texel(self):
        r0, c0, width, height, tiles = [
            self.define("CT_TITLE_M7_" + name)
            for name in ("MAP_R0", "MAP_C0", "MAP_W", "MAP_H", "TILES")
        ]
        cropped = self.data("ctTitleM7Map")
        self.assertEqual(len(cropped), width * height)
        self.assertEqual(len(self.data("ctTitleM7Chr")), tiles * 64)
        self.assertGreater(tiles, max(cropped))
        restored = bytearray(128 * 128)
        for y in range(height):
            restored[(r0 + y) * 128 + c0 : (r0 + y) * 128 + c0 + width] = bytes(
                cropped[y * width : (y + 1) * width]
            )
        self.assertEqual(restored, self.vram[:0x8000:2])
        self.assertEqual(bytes(self.data("ctTitleM7Chr")), self.vram[1 : tiles * 128 : 2])
        self.assertTrue(all(value == 0 for value in self.data("ctTitleM7Chr")[:64]))

    def test_title_backgrounds_decode_original_tile_addresses_flips_and_priorities(self):
        source = self.vram[0xA000:0xC000]
        decoded = [
            bytes(planar4(source, tile, x, y) for y in range(8) for x in range(8))
            for tile in range(len(source) // 32)
        ]
        for layer, map_start, width in ((1, 0xC800, 512), (2, 0xC000, 256)):
            pixels = self.data("ctTitleBg" + str(layer))
            self.assertEqual(len(pixels), width * 256)
            for row in range(32):
                for col in range(width // 8):
                    entry_at = map_start + (row * 32 + col % 32 + (1024 if col >= 32 else 0)) * 2
                    entry = int.from_bytes(self.vram[entry_at : entry_at + 2], "little")
                    number = entry & 1023
                    for y in range(8):
                        for x in range(8):
                            tx, ty = (
                                (7 - x if entry & 0x4000 else x),
                                (7 - y if entry & 0x8000 else y),
                            )
                            value = decoded[number][ty * 8 + tx] if number < len(decoded) else 0
                            expected = (
                                value + ((entry >> 10) & 7) * 16 + (128 if entry & 0x2000 else 0)
                                if value
                                else 0
                            )
                            actual = pixels[(row * 8 + y) * width + col * 8 + x]
                            if actual != expected:
                                self.fail(
                                    f"BG{layer} texel {(col * 8 + x, row * 8 + y)}: {actual} != {expected}"
                                )

    def test_title_objects_and_static_vram_retain_original_bitplanes(self):
        source = self.vram[0x8000:0xC000]
        expected = bytes(
            planar4(source, tile, x, y) for tile in range(512) for y in range(8) for x in range(8)
        )
        self.assertEqual(bytes(self.data("ctTitleObj")), expected)
        words = [int.from_bytes(self.vram[p : p + 2], "little") for p in range(0x8000, 0xE000, 2)]
        self.assertEqual(self.data("ctTitleVram"), words)


if __name__ == "__main__":
    unittest.main()
