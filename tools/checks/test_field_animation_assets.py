"""Validate writable tile ownership, transparency and merged animation frames."""

import json
import unittest
import toolpath  # noqa: F401
import extract_opening_assets as opening
import gba_video as video
import test_gba_video as native_test

WORLDS = {496 + era for era in opening.WORLD_ERAS}


def apply_frame(scene, tick, phases=None):
    tiles = bytearray(scene["tiles"])
    for anim in scene["animations"]:
        if anim["drivers"]:
            f = sum(
                phases[d] * (anim["first_count"] if i else 1) for i, d in enumerate(anim["drivers"])
            )
        else:
            phase = tick % sum(anim["durations"])
            for f, duration in enumerate(anim["durations"]):
                if phase < duration:
                    break
                phase -= duration
        count = len(anim["destinations"])
        for i, dest in enumerate(anim["destinations"]):
            start = (f * count + i) * 32
            tiles[dest * 32 : (dest + 1) * 32] = anim["tiles"][start : start + 32]
    return dict(scene, tiles=bytes(tiles))


class FieldAnimation(unittest.TestCase):
    def test_high_priority_subscreen_light_does_not_cover_opaque_main_graphics(self):
        blank = (0xFFFF, 0, False, False, False)
        main = [(0, 0, False, False, False)] * 4
        light = [(0, 16, False, False, True)] * 4
        palette = [0] * 128
        palette[1] = 31
        palette[17] = 31 << 10
        scene = video.build_scene(
            [([bytes([1]) * 64], [main], False), ([bytes([1]) * 64], [light], True)],
            [0, 0, 1],
            palette,
            [[0], [], [0]],
            [(1, 1), (0, 0), (1, 1)],
            1,
            4,
            1,
            (0, 0, 16, 16),
        )
        self.assertEqual(scene["plan"][0][1], [0])
        self.assertEqual(scene["plan"][1][1], [5])
        self.assertGreaterEqual(scene["plan"][1][0], scene["plan"][0][0])
        self.assertEqual(
            video.compose_preview(scene, [[0], [], [0]], [(1, 1), (0, 0), (1, 1)], 0, 0, 16, 16),
            [31 | (31 << 10)] * 256,
        )

    def test_primary_first_interleaved_plan_retains_its_immediate_blend_target(self):
        plan = [(0, [5]), (1, [1]), (2, [0]), (2, [2])]
        self.assertEqual(video._blend_order(plan, 6, 1, 6), plan)

    def test_composites_keep_equal_initial_colors_with_different_animation_owners(self):
        colors = [0] * 128
        colors[1] = 31 | (2 << 16)
        colors[17] = 31 | (18 << 16)
        palettes = video.CompositePalettes(colors)
        row, lookup = palettes.place([colors[1], colors[17]])
        self.assertEqual(row, 8)
        self.assertNotEqual(lookup[colors[1]], lookup[colors[17]])
        self.assertEqual(palettes.palette()[129:131], [31, 31])
        self.assertEqual(palettes.animation_bindings(), [(129, 1), (130, 17)])

    def test_merged_colours_of_a_world_follow_its_palette(self):
        """The travel flash turns every map colour white, and the merged tiles' with them."""
        path = opening.ROOT / "build/generated/opening-assets-manifest.json"
        worlds = [row for row in json.loads(path.read_text())["scenes"] if row["id"] in WORLDS]
        merged = {row["id"] for row in worlds if row["gba"]["composites"]}
        bound = {row["id"] for row in worlds if row["palette_animation"]["bindings"]}
        self.assertTrue(merged)
        self.assertLessEqual(merged, bound)

    def test_initially_blank_animation_does_not_alias_blank_or_static_tiles(self):
        chips = [bytes(64), bytes([1]) * 64, bytes([1]) * 64]
        metas = [
            [(0, 0, False, False, False)] * 4,
            [(1, 0, False, False, False)] * 4,
            [(2, 0, False, False, False)] * 4,
        ]
        scene = video.build_scene(
            [(chips, metas, False)],
            [0, 0, 0],
            list(range(128)),
            [[0, 1, 2], [], []],
            [(3, 1), (0, 0), (0, 0)],
            1,
            0,
            0,
            (0, 0, 48, 16),
            animations={
                (0, 0): ([chips[0], chips[1]], [4, 4]),
                (0, 1): ([chips[1], chips[0]], [4, 4]),
            },
        )
        a, b, c = [scene["entries"][0][m * 4] & 1023 for m in range(3)]
        self.assertNotEqual(a, 0)
        self.assertNotEqual(b, c)
        self.assertNotEqual(a, b)
        later = apply_frame(scene, 4)["tiles"]
        self.assertEqual(later[a * 32 : (a + 1) * 32], video.pack4(chips[1]))
        self.assertEqual(later[b * 32 : (b + 1) * 32], bytes(32))
        self.assertEqual(later[c * 32 : (c + 1) * 32], video.pack4(chips[2]))

    def test_opaque_front_becoming_transparent_reveals_animated_composite_back(self):
        chips = [bytes([1]) * 64] * 6
        blank = (0xFFFF, 0, False, False, False)
        metas = [
            [(0, 0, False, False, True), (1, 0, False, False, False), blank, blank],
            [(2, 16, False, False, True), (3, 16, False, False, False), blank, blank],
            [blank, blank, (4, 0, False, False, False), (5, 0, False, False, True)],
        ]
        palette = [0] * 128
        palette[1] = 31
        palette[17] = 31 << 5
        maps = [[0], [1], [2]]
        sizes = [(1, 1)] * 3
        scene = video.build_scene(
            [(chips, metas, False)],
            [0, 0, 0],
            palette,
            maps,
            sizes,
            7,
            0,
            0,
            (0, 0, 16, 16),
            animations={(0, 0): ([chips[0], bytes(64)], [4, 4])},
        )
        self.assertEqual(len(scene["plan"]), 4)
        self.assertTrue(scene["pair_keys"])
        self.assertEqual(video.compose_preview(scene, maps, sizes, 0, 0, 1, 1), [31])
        self.assertEqual(
            video.compose_preview(apply_frame(scene, 4), maps, sizes, 0, 0, 1, 1), [31 << 5]
        )
        scene = video.build_scene(
            [(chips, metas, False)],
            [0, 0, 0],
            palette,
            maps,
            sizes,
            7,
            0,
            0,
            (0, 0, 16, 16),
            animations={
                (0, 0): ([chips[0], bytes(64)], [1, 1], (1,)),
                (0, 2): ([chips[2], bytes(64)], [1, 1], (7,)),
            },
        )
        for front, back, color in ((0, 0, 31), (0, 1, 31), (1, 0, 31 << 5), (1, 1, 0)):
            frame = apply_frame(scene, 0, {1: front, 7: back})
            self.assertEqual(video.compose_preview(frame, maps, sizes, 0, 0, 1, 1), [color])

    def test_emitted_tracks_fit_vram_and_vblank_queue(self):
        NativeVideo = native_test.NativeVideo
        NativeVideo.setUpClass()
        animated = 0
        for index, scene in enumerate(NativeVideo.data("ct_gba_scenes")):
            tiles = NativeVideo.tile_words("bg", index)
            count = scene[6]
            ref, tracks = scene[15:17]
            if not tracks:
                continue
            animated += 1
            self.assertLessEqual(tracks, 64)
            owners = set()
            patches = 0
            for data, dest, durations, n, frames, drivers, first_count in NativeVideo.data(ref):
                values = NativeVideo.data(data)
                targets = NativeVideo.data(dest)
                ticks = NativeVideo.data(durations)
                self.assertEqual(len(values), n * frames * 8)
                self.assertEqual(len(targets), n)
                self.assertEqual(len(ticks), frames)
                self.assertTrue(all(ticks))
                self.assertLessEqual(sum(ticks), 96)
                self.assertTrue(1 <= drivers[0] <= 12 and 0 <= drivers[1] <= 12)
                self.assertIn(first_count, (2, 4, 8))
                self.assertIn(frames // first_count, (2, 4, 8) if drivers[1] else (1,))
                for i, target in enumerate(targets):
                    self.assertTrue(0 < target < count)
                    self.assertNotIn(target, owners)
                    owners.add(target)
                    self.assertEqual(
                        values[i * 8 : (i + 1) * 8], tiles[target * 8 : (target + 1) * 8]
                    )
                patches += sum(
                    i == 0 or target != targets[i - 1] + 1 for i, target in enumerate(targets)
                )
            self.assertLessEqual(patches, 80)  # 96 DMA jobs less16 renderer uploads.
        self.assertGreater(animated, 4)


if __name__ == "__main__":
    unittest.main(verbosity=2)
