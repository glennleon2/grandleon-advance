"""Validate original Truce Canyon extraction without writing generated assets."""

from __future__ import annotations

import hashlib
import json
import unittest

import toolpath  # noqa: F401
import extract_events as events
import extract_opening_assets as opening


class MemoryOutput:
    """The extractor's output sink, so tests never replace a live build's files."""

    def __init__(self):
        self.files = {}

    def mkdir(self, **_):
        pass

    def __truediv__(self, name):
        output = self

        class File:
            def write_text(self, data, **_):
                output.files[name] = data

        return File()


class CanyonAssets(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = opening.read_rom()

    def test_canyon_maps_use_exact_native_backgrounds_and_original_exits(self):
        expected = {112: ((0, 0, 512, 512), 508), 113: ((0, 0, 256, 224), 339)}
        for sid, (bounds, tiles) in expected.items():
            scene = opening.field_data(self.rom, sid)
            sizes = list(zip(scene["widths"], scene["heights"]))
            with self.subTest(scene=sid):
                self.assertEqual(tuple(scene[key] for key in ("x", "y", "width", "height")), bounds)
                video = opening.gba_video.build_scene(
                    scene["gba_groups"],
                    scene["gba_group_of"],
                    scene["cgram"],
                    scene["layers"],
                    sizes,
                    scene["main_layers"],
                    scene["sub_layers"],
                    scene["effect_flags"],
                    bounds,
                )
                self.assertEqual(video["tile_count"], tiles)
                self.assertEqual(video["composite_error"], 0)
                self.assertEqual(len(video["plan"]), 4)
                actual = opening.gba_video.compose_preview(video, scene["layers"], sizes, *bounds)
                self.assertEqual(actual, [scene["palette"][value] for value in scene["pixels"]])
        upper = opening.maps.scene_exits(self.rom, 113)
        lower = opening.maps.scene_exits(self.rom, 112)
        self.assertEqual(
            upper,
            [dict(pos=(0, 112), size=(16, 64), kind="scene", dest=112, dpos=(488, 215), facing=2)],
        )
        self.assertTrue(any(exit["dest"] == 113 and exit["dpos"] == (56, 143) for exit in lower))
        self.assertTrue(
            any(
                exit["kind"] == "world" and exit["dest"] == 1 and exit["dpos"] == (440, 216)
                for exit in lower
            )
        )

    def test_all_story_branch_sprite_loads_and_party_members_are_retained(self):
        self.assertEqual(
            opening.scene_sprite_ids(self.rom, 113),
            set(range(7)) | {17, 94, 95, 104, 158, 268, 422},
        )
        self.assertEqual(
            opening.scene_sprite_ids(self.rom, 112),
            set(range(7)) | {268, 269, 272, 273, 275, 277, 282},
        )
        self.assertEqual(opening.SCENE_ORDER[:9], (1, 2, 5, 6, 7, 8, 434, 439, 496))
        self.assertEqual(opening.SCENE_ORDER[9:11], (112, 113))

    def test_new_original_sprites_fit_existing_native_obj_format(self):
        for sid in (3, 4, 5, 6, 17, 104, 268, 269, 272, 273, 275, 277, 282, 422):
            with self.subTest(sprite=sid):
                sprite = opening.sprite_data(self.rom, sid)
                video = opening.gba_video.build_sprite(
                    sprite["frames"],
                    sprite["width"],
                    sprite["height"],
                    sprite["anchor_y"],
                    sprite["priority_frames"],
                )
                # The old96px preview is not a source-assembly boundary.
                # Frame-bound coordinates and each piece origin are bytes.
                self.assertLessEqual(sprite["width"], 255)
                self.assertLessEqual(sprite["height"], 255)
                self.assertLessEqual(len(sprite["frames"]), 256)
                self.assertTrue(any(sprite["frames"][0]))
                self.assertLessEqual(video["tile_start"][-1], 0xFFFF)
                self.assertLessEqual(video["piece_start"][-1], 0xFFFF)
                dimensions = (
                    ((8, 8), (16, 16), (32, 32), (64, 64)),
                    ((16, 8), (32, 8), (32, 16), (64, 32)),
                    ((8, 16), (8, 32), (16, 32), (32, 64)),
                )
                for frame, raster in enumerate(sprite["frames"]):
                    self.assertEqual(len(raster), sprite["width"] * sprite["height"])
                    self.assertLessEqual(max(raster), 15)
                    start, end = video["tile_start"][frame : frame + 2]
                    # Worst-case battle cache:1024 OBJ tiles minus512 text,
                    # 104 face/gauge/dissolve/popup tiles and64 mask copies.
                    self.assertLessEqual(end - start, 344)
                    pstart, pend = video["piece_start"][frame : frame + 2]
                    self.assertLessEqual(pend - pstart, 128)  # Hardware OAM slots.
                    for x, y, attr, tile, mask, pixels in video["pieces"][pstart:pend]:
                        self.assertTrue(all(0 <= value <= 255 for value in (x, y, attr, tile)))
                        shape, size = attr >> 2 & 3, attr & 3
                        self.assertLess(shape, 3)
                        width, height = dimensions[shape][size]
                        self.assertLessEqual(tile + width * height // 64, end - start)
                        self.assertLessEqual(mask, 0xFFFF)
                        self.assertLessEqual(mask + height * 2, len(video["masks"]))
                        self.assertTrue(0 < pixels <= width * height)
                        for row in range(height):
                            opaque = (
                                video["masks"][mask + row * 2]
                                | video["masks"][mask + row * 2 + 1] << 32
                            )
                            self.assertFalse(opaque >> width)
                            if opaque:
                                self.assertLess(y + row, sprite["height"])
                                self.assertLess(x + opaque.bit_length() - 1, sprite["width"])

    def test_original_canyon_programs_and_all_eighteen_dialogue_records(self):
        output = MemoryOutput()
        manifest = events.extract(self.rom, output)
        scenes = {scene["scene"]: scene for scene in manifest["scenes"]}
        for sid, script_index, actors, size in ((112, 333, 27, 1219), (113, 334, 17, 1926)):
            with self.subTest(scene=sid):
                scene = scenes[sid]
                self.assertEqual(
                    (scene["script"], scene["actor_count"], scene["bytecode_size"]),
                    (script_index, actors, size),
                )
                _, body = opening.script.load_script(self.rom, script_index)
                self.assertEqual(scene["sha256"], hashlib.sha256(body).hexdigest())
                self.assertEqual(set(scene["sprite_ids"]), opening.scene_sprite_ids(self.rom, sid))
                # Both scripts retain their real battle request and original event flow.
                self.assertIn("D8", scene["opcodes"])
        self.assertEqual(scenes[112]["tables"], [])
        self.assertEqual(scenes[113]["tables"], [0x370000])
        self.assertEqual(scenes[113]["text_indices"], list(range(0xA4, 0xB6)))
        dialogue = json.loads(output.files["event-dialogue.json"])
        for index in range(0xA4, 0xB6):
            self.assertTrue(dialogue[f"370000:{index:02X}"].strip())


if __name__ == "__main__":
    unittest.main(verbosity=2)
