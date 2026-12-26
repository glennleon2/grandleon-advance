"""Verify all eight world property grids against the original descriptor+12h."""

import hashlib
import json
import re
from pathlib import Path
import tempfile
import unittest

import toolpath  # noqa: F401
from extract_assets import ROOT, c_array, read_rom
import extract_opening_assets as opening
import opening_content as content
import world_1999
from pack_rom_assets import WORLD_MAP_FIELD, WORLD_MAP_MARKER, table


class WorldProperties(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = read_rom()
        cls.generated = ROOT / "build/generated"
        cls.manifest = json.loads((cls.generated / "opening-assets-manifest.json").read_text())
        cls.scenes = {row["id"]: row for row in cls.manifest["scenes"]}

    def original_cells(self, era, selector_offset=18):
        at = 0x60000 + int.from_bytes(self.rom[0x6FD00 + era * 2 : 0x6FD02 + era * 2], "little")
        descriptor = self.rom[at : at + 23]
        grid = opening.packet(self.rom, 0x6FF20, descriptor[17])[6144:12288]
        blocks = opening.packet(self.rom, 0x6FF80, descriptor[selector_offset])
        if era == world_1999.ERA:
            # The ROM left this era's map and walkability unfinished.
            completed = world_1999.build(bytes(self.rom))
            grid, blocks = completed["grids"][6144:12288], completed["property_blocks"]
        output = bytearray(24576)
        for cell in range(24576):
            x, y = cell % 192, cell // 192
            tile = grid[(y >> 1) * 96 + (x >> 1)]
            value = blocks[tile * 2 + (y & 1)]
            output[cell] = value & 15 if x & 1 else value >> 4
        return bytes(output)

    def test_reused_1999_ground_grid_matches_current_entrance_properties(self):
        self.assertTrue(
            opening.world_grid_current(self.rom, self.generated),
            "The 1999 ground grid must be refreshed with its entrance property blocks",
        )

    def test_runtime_and_offline_grids_must_both_be_current(self):
        grids = world_1999.build(bytes(self.rom))["grids"]
        top, current = grids[: world_1999.LAYER], grids[world_1999.LAYER :]
        stale = bytearray(current)
        stale[18 * 96 + 24] ^= 1
        top_source = c_array("ct_gba_503_map0", "uint16_t", "[6144]", top)
        fresh_source = top_source + c_array("ct_gba_503_map1", "uint16_t", "[6144]", current)
        stale_source = top_source + c_array("ct_gba_503_map1", "uint16_t", "[6144]", stale)
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory)
            self.assertFalse(opening.world_grid_current(self.rom, output))
            for name in ("opening_assets.c", "opening_runtime.c"):
                (output / name).write_text(fresh_source)
            self.assertTrue(opening.world_grid_current(self.rom, output))
            for name in ("opening_assets.c", "opening_runtime.c"):
                path = output / name
                path.write_text(stale_source)
                self.assertFalse(opening.world_grid_current(self.rom, output))
                path.write_text(fresh_source)

    def test_every_source_cell_and_generated_manifest_uses_property_selector18(self):
        for era in range(8):
            with self.subTest(era=era):
                actual, metadata = opening.world_property_data(self.rom, era)
                self.assertEqual(actual, self.original_cells(era))
                self.assertEqual(metadata["selector_offset"], 18)
                self.assertEqual(metadata, self.scenes[496 + era]["world_property_source"])
                self.assertEqual(metadata["cell_sha256"], hashlib.sha256(actual).hexdigest())

    def test_later_eras_cannot_regress_to_unrelated_bg3_selector(self):
        differences = {}
        for era in range(8):
            differences[era] = sum(
                a != b for a, b in zip(self.original_cells(era), self.original_cells(era, 20))
            )
        self.assertEqual(differences, {0: 0, 1: 0, 2: 21200, 3: 5737, 4: 0, 5: 938, 6: 14137, 7: 0})
        self.assertEqual(sum(differences.values()), 42012)

    def test_generated_world_arrays_match_original_complete_grids(self):
        # Checking actual emitted arrays catches stale assets even after the
        # high-level decoder and its tests have already been fixed.
        text = (self.generated / "opening_assets.c").read_text()
        for era in range(8):
            with self.subTest(era=era):
                pattern = (
                    r"const uint8_t ct_scene_"
                    + str(496 + era)
                    + r"_world_props\[[^\n]*?=\s*\{(.*?)\n\};"
                )
                match = re.search(pattern, text, re.S)
                self.assertIsNotNone(match)
                cells = bytes(map(int, re.findall(r"\d+", match[1])))
                self.assertEqual(cells, self.original_cells(era))
        self.assertEqual(
            [row["id"] for row in self.manifest["scenes"][-5:]], list(content.SCENE_ORDER[-5:])
        )

    def test_cartridge_links_only_the_world_map_marker(self):
        # The cartridge reads terrain from the ambient engine's property blocks.
        text = (self.generated / "opening_runtime.c").read_text()
        self.assertNotRegex(text, r"ct_scene_\d+_world_props\b")
        _, _, _, rows = table(text, "CtOpeningScene ct_opening_scenes")
        flags = {int(row[0]): row[WORLD_MAP_FIELD] for row in rows}
        self.assertEqual(
            {scene for scene, flag in flags.items() if flag != "0"}, set(range(496, 504))
        )
        self.assertEqual({flags[scene] for scene in range(496, 504)}, {WORLD_MAP_MARKER})


if __name__ == "__main__":
    unittest.main(verbosity=2)
