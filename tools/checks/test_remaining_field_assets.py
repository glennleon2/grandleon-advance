"""Source-data and preview checks for the formerly omitted drawable fields."""

import hashlib
import json
import unittest

import toolpath  # noqa: F401
import extract_opening_assets as opening
import opening_content as content
from scene_cache import SceneCache


class RemainingFields(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = opening.read_rom()
        cls.scenes = {}
        cache = SceneCache(cls.rom)
        for sid in content.COLOR_MATH_FIELD_SCENES + content.WRAPPED_FIELD_SCENES:
            scene = cache.load(sid)
            if scene is None:
                scene = opening.field_data(cls.rom, sid, compact=True)
                scene["gba"] = opening.native_video(scene)
                cache.store(scene)
            cls.scenes[sid] = scene

    def test_catalog_is_append_only_and_all_admitted_fields_keep_programs(self):
        admitted = content.COLOR_MATH_FIELD_SCENES + content.WRAPPED_FIELD_SCENES
        self.assertEqual(content.SCENE_ORDER[-11:], admitted + content.COMPOSED_SCENES)
        self.assertEqual(len(content.SCENE_ORDER), 480)
        self.assertEqual(
            content.EVENT_SCENES[-len(content.SEPARATE_EVENT_SCENES) :],
            content.SEPARATE_EVENT_SCENES,
        )
        manifest = json.loads((opening.ROOT / "build/generated/events-manifest.json").read_text())
        programs = {row["scene"]: row for row in manifest["scenes"]}
        for sid in admitted:
            header = self.rom[0x360000 + sid * 14 : 0x360000 + sid * 14 + 14]
            _, body = opening.script.load_script(self.rom, int.from_bytes(header[8:10], "little"))
            self.assertEqual(programs[sid]["sha256"], hashlib.sha256(body).hexdigest())

    def test_preview_adaptation_preserves_source_cgram_collision_exits_and_native_budget(self):
        for sid in content.COLOR_MATH_FIELD_SCENES:
            scene = self.scenes[sid]
            with self.subTest(scene=sid):
                header = self.rom[0x360000 + sid * 14 : 0x360000 + sid * 14 + 14]
                source_palette = opening.maps.scene_palette(self.rom, header[3])
                opening.maps.apply_palette_anims(
                    source_palette, opening.maps.read_palette_anims(self.rom, header[3]), 0
                )
                expected = [opening.bgr555(color) for color in source_palette]
                self.assertEqual(scene["cgram"], expected + [0] * (128 - len(expected)))
                # Every unblended source shade remains exact in the preview too.
                self.assertTrue(set(expected) <= set(scene["palette"]))
                _, _, shape, plane, flags, mover = opening.maps.scene_props(self.rom, sid)
                for key, original in (
                    ("shape", shape),
                    ("zplane", plane),
                    ("zflags", flags),
                    ("mover", mover),
                ):
                    self.assertEqual(scene[key], original)
                self.assertEqual(scene["exits"], opening.maps.scene_exits(self.rom, sid))
                self.assertEqual(scene["treasures"], opening.scene_treasures(self.rom, sid))
                self.assertLessEqual(scene["map_w"] * scene["map_h"], 4096)
                self.assertLessEqual(scene["gba"]["tile_count"], 1024)
                self.assertLessEqual(len(scene["gba"]["plan"]), 4)
                adaptation = scene["preview_color_adaptation"]
                self.assertGreater(adaptation["original_colors"], 239)
                self.assertEqual(adaptation["retained_colors"], 239)
                self.assertGreater(adaptation["changed_pixels"], 0)
                self.assertLessEqual(adaptation["max_rgb5_squared_error"], 20)
                self.assertEqual(len(scene["pixels"]), 38400)
                self.assertLess(max(scene["pixels"]), 240)

    def test_authored_camera_bounds_keep_repeated_native_tiles(self):
        # These bounds and masks were read from $7E:1D1A..1D1F after the
        # original ROM entered each room through C0's location loader.
        source = {
            57: (48, 63, 0, 31, 15, 31),
            98: (16, 31, 16, 31, 31, 15),
            127: (0, 15, 16, 29, 15, 15),
            134: (46, 63, 0, 15, 15, 15),
            159: (16, 31, 1, 14, 15, 15),
        }
        for sid, (x0, x1, y0, y1, mx, my) in source.items():
            with self.subTest(scene=sid):
                scene = self.scenes[sid]
                self.assertEqual(
                    (scene["x"], scene["y"], scene["width"], scene["height"]),
                    (16 * x0, 16 * y0, 16 * (x1 - x0 + 1), 16 * (y1 - y0 + 1)),
                )
                self.assertEqual((scene["map_w"], scene["map_h"]), (mx + 1, my + 1))
                self.assertEqual(scene["exits"], opening.maps.scene_exits(self.rom, sid))
                video = scene["gba"]
                x, y = scene["x"] + 32, scene["y"] + 32
                wrapped = opening.gba_video.compose_preview(
                    video, video["maps"], video["sizes"], x, y, 64, 64
                )
                physical = opening.gba_video.compose_preview(
                    video,
                    video["maps"],
                    video["sizes"],
                    x & ((mx + 1) * 16 - 1),
                    y & ((my + 1) * 16 - 1),
                    64,
                    64,
                )
                self.assertGreater(len(set(wrapped)), 1)
                self.assertEqual(wrapped, physical)


if __name__ == "__main__":
    unittest.main(verbosity=2)
