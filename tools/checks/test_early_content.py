"""Direct-ROM coverage for the connected Truce/Guardia early locations."""

from __future__ import annotations

import hashlib
import json
import unittest

import toolpath  # noqa: F401
import extract_events as events
import extract_opening_assets as opening
import opening_content as content
from test_canyon_assets import MemoryOutput


class EarlyContent(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = opening.read_rom()
        cls.manifest = json.loads(
            (opening.ROOT / "build/generated/opening-assets-manifest.json").read_text()
        )

    def test_shared_catalogue_preserves_indices_and_drawable_fields_have_events(self):
        self.assertEqual(content.SCENE_ORDER[:11], (1, 2, 5, 6, 7, 8, 434, 439, 496, 112, 113))
        self.assertEqual(len(set(content.SCENE_ORDER)), len(content.SCENE_ORDER))
        self.assertEqual(
            set(content.SCENE_ORDER)
            - {496 + era for era in content.WORLD_ERAS}
            - set(content.COMPOSED_SCENES),
            set(events.SCENES) - set(content.EVENT_ONLY_SCENES),
        )
        self.assertEqual(
            [scene["id"] for scene in self.manifest["scenes"]], list(content.SCENE_ORDER)
        )
        self.assertIn("CT_OPENING_SCENE_COUNT %d" % len(content.SCENE_ORDER), opening.HEADER)

    def test_blocks_only_the_era_script_places_have_tiles(self):
        # The forest shrine of 1000 A.D. (7F:0511) and the crater of 65,000,000 B.C. (7F:0572).
        for era, x, y in ((0, 0x16, 0x28), (3, 0x34, 0x24)):
            scene = opening.world_data(self.rom, era, compact=True)
            block = scene["map_states"][-1][0][y * 96 + x]
            self.assertNotIn(block, scene["gba_maps"][0])
            video = opening.gba_video.build_scene(
                scene["gba_groups"],
                scene["gba_group_of"],
                scene["cgram"],
                scene["gba_maps"],
                scene["gba_sizes"],
                3,
                0,
                0,
                (0, 0, 1536, 1024),
                scene["map_states"],
                max_layers=3,
            )
            self.assertTrue(
                any(
                    video["entries"][band][block * 4 + corner]
                    for band in (0, 1)
                    for corner in range(4)
                )
            )

    def test_select_map_metatile_samples_rebuild_every_era_picture(self):
        for era in range(8):
            scene = opening.world_data(self.rom, era, compact=True)
            maps, samples = scene["gba_maps"], scene["map_pixels"]
            picture = bytearray()
            for y in range(160):
                for x in range(240):
                    cell = (y // 5 * 2 + (y % 5 > 2)) * 96 + x // 5 * 2 + (x % 5 > 2)
                    front, back = (samples[k][maps[k][cell]][y % 5 * 5 + x % 5] for k in (0, 1))
                    shown = front if front and (front & 128 or not back & 128) else back
                    picture.append(shown & 127)
            self.assertEqual(bytes(picture), bytes(scene["pixels"]), era)

    def test_world_600_uses_era_header_full_native_maps_and_original_entrances(self):
        scene = opening.world_data(self.rom, 1, compact=True)
        self.assertEqual(scene["id"], 497)
        self.assertEqual(
            tuple(scene[key] for key in ("x", "y", "width", "height")), (0, 0, 1536, 1024)
        )
        header_pointer = 0x60000 + int.from_bytes(self.rom[0x6FD02:0x6FD04], "little")
        self.assertEqual(header_pointer, 0x6FD27)
        header = self.rom[header_pointer : header_pointer + 23]
        original_maps = opening.packet(self.rom, 0x6FF20, header[17])
        self.assertEqual(scene["gba_maps"][0], list(original_maps[:6144]))
        self.assertEqual(scene["gba_maps"][1], list(original_maps[6144:12288]))
        self.assertEqual(scene["gba_sizes"][:2], [(96, 64), (96, 64)])
        expected = {
            112: (432, 208),
            114: (368, 256),
            115: (368, 320),
            116: (400, 304),
            118: (352, 288),
            119: (272, 272),
            120: (272, 192),
            129: (192, 272),
        }
        for destination, position in expected.items():
            with self.subTest(destination=destination):
                self.assertTrue(
                    any(
                        exit["dest"] == destination and exit["pos"] == position
                        for exit in scene["exits"]
                    )
                )
        properties = opening.packet(self.rom, 0x6FF80, header[18])
        for x, y in ((0, 0), (191, 127), (33, 31), (34, 32), (55, 43), (24, 34)):
            block = original_maps[6144 + (y // 2) * 96 + x // 2]
            packed = properties[block * 2 + y % 2]
            self.assertEqual(
                scene["world_props"][y * 192 + x], packed & 15 if x & 1 else packed >> 4
            )
        # Era0 stays the original default rather than silently selecting era1.
        self.assertNotEqual(
            scene["gba_maps"][1], opening.world_data(self.rom, compact=True)["gba_maps"][1]
        )

    def test_every_room_names_its_place_within_the_menus_box(self):
        for scene in content.NAMES:
            name = content.NAMES[scene]
            with self.subTest(scene=scene, name=name):
                self.assertNotRegex(name, r"Original field|^$")
                lines = content.place_lines(name)
                self.assertLessEqual(len(lines), content.PLACE_LINES)
                self.assertLessEqual(max(map(len, lines)), content.PLACE_LETTERS)

    def test_early_rooms_use_original_links_and_fit_mutable_gba_tile_buffers(self):
        # Every edge in this set comes from the ROM exit table.
        expected_links = {
            116: {117},
            117: {116},
            120: {124, 480, 468, 123},
            121: {480},
            122: {468},
            123: {120},
            124: {120},
            468: {468, 122, 120},
            480: {480, 121, 120},
            13: {14},
            14: {13},
        }
        for sid, destinations in expected_links.items():
            actual = {
                exit["dest"]
                for exit in opening.maps.scene_exits(self.rom, sid)
                if exit["kind"] == "scene"
            }
            self.assertEqual(actual, destinations, sid)
        for scene in self.manifest["scenes"]:
            if scene["id"] in content.EARLY_FIELD_SCENES:
                with self.subTest(scene=scene["id"]):
                    self.assertLessEqual(scene["map_size"][0] * scene["map_size"][1], 4096)
                    self.assertFalse(scene["software_reference"])
                    self.assertLessEqual(scene["gba"]["tiles"], 1024)
                    self.assertLessEqual(len(scene["gba"]["layers"]), 4)

    def test_original_early_programs_are_complete_including_sixty_four_forest_objects(self):
        output = MemoryOutput()
        extracted = events.extract(self.rom, output)
        programs = {program["scene"]: program for program in extracted["scenes"]}
        self.assertEqual(programs[119]["actor_count"], 64)
        self.assertEqual(programs[120]["actor_count"], 33)
        self.assertEqual(programs[119]["script"], 116)
        self.assertEqual(programs[120]["script"], 240)
        for sid in content.EARLY_FIELD_SCENES:
            program = programs[sid]
            original_index = int.from_bytes(
                self.rom[0x360000 + sid * 14 + 8 : 0x360000 + sid * 14 + 10], "little"
            )
            objects, body = opening.script.load_script(self.rom, original_index)
            self.assertEqual(program["actor_count"], len(objects), sid)
            self.assertEqual(program["bytecode_size"], len(body), sid)
            self.assertEqual(program["sha256"], hashlib.sha256(body).hexdigest(), sid)
            self.assertEqual(
                set(program["sprite_ids"]), opening.scene_sprite_ids(self.rom, sid), sid
            )


if __name__ == "__main__":
    unittest.main(verbosity=2)
