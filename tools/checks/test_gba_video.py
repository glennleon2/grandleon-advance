"""Check the generated native GBA data, independently of its packer.

The older asset tests validate the original rasters and software compositor.
These checks decode the actual 4bpp BG/OBJ arrays consumed by render.c, including
deduplicated array references, legal OBJ dimensions, tile addressing and bounds.
No emulator, compiler, or external package is required.
"""

from __future__ import annotations

import ast
import hashlib
from functools import lru_cache
import json
from pathlib import Path
import re
import unittest

import toolpath  # noqa: F401
import gba_video
import extract_opening_assets as opening
import hull_light
import visit_sprite_assets

ROOT = Path(__file__).resolve().parents[2]
OBJ_WIDTHS = ((8, 16, 32, 64), (16, 32, 32, 64), (8, 8, 16, 32))
OBJ_HEIGHTS = ((8, 16, 32, 64), (8, 8, 16, 32), (16, 32, 32, 64))


class NativeVideo(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = (ROOT / "build/generated/opening_assets.c").read_text()

    @classmethod
    @lru_cache(maxsize=None)
    def data(cls, name):
        start = cls.source.index(name + "[")
        start = cls.source.index("{", start)
        end = cls.source.index(";", start)
        literal = cls.source[start:end].replace("{", "[").replace("}", "]")
        literal = re.sub(r"\b[A-Za-z_]\w*\b", lambda m: repr(m[0]), literal)
        return ast.literal_eval(literal)

    @classmethod
    @lru_cache(maxsize=None)
    def tile_words(cls, kind, index):
        """Independently expand the actual ROM dictionary and its tile IDs."""
        pool = cls.data("ct_" + kind + "_tile_pool")
        ids = cls.data(cls.data("ct_" + kind + "_tile_indices")[index])
        result = []
        for tile in ids:
            if tile * 8 + 8 > len(pool):
                raise AssertionError("Tile dictionary reference outside its pool")
            result.extend(pool[tile * 8 : tile * 8 + 8])
        return result

    @classmethod
    @lru_cache(maxsize=None)
    def palette(cls, ref):
        """A scene palette: sixteen row numbers into ct_palette_rows."""
        rows = cls.data("ct_palette_rows")
        return [colour for number in cls.data(ref) for colour in rows[number]]

    @classmethod
    @lru_cache(maxsize=None)
    def displayed_tile_words(cls, index):
        """A scene's BG tiles as its screen entries show them: slots that load a
        mirror image are flipped back (tools/pack_bg_flips.py)."""
        words = cls.tile_words("bg", index)
        flips = json.loads((ROOT / "build/generated/bg-mirror-tables.json").read_text())["scenes"]
        result = list(words)
        for slot, flip in flips.get(str(index), {}).items():
            rows = words[int(slot) * 8 : int(slot) * 8 + 8]
            if flip & 1024:
                rows = [
                    sum((row >> (4 * x) & 15) << (4 * (7 - x)) for x in range(8)) for row in rows
                ]
            if flip & 2048:
                rows = rows[::-1]
            result[int(slot) * 8 : int(slot) * 8 + 8] = rows
        return result

    @classmethod
    def unpooled_table(cls, declaration):
        saved = json.loads(cls.source.split("/* CTA_ROM_PACK_ORIGINAL\n")[1].split("\n*/")[0])
        raw = saved[declaration]
        literal = raw[raw.index("{") : raw.rindex("}") + 1].replace("{", "[").replace("}", "]")
        return ast.literal_eval(re.sub(r"\b[A-Za-z_]\w*\b", lambda m: repr(m[0]), literal))

    def test_pooled_tiles_preserve_every_original_word(self):
        for kind, declaration in (
            ("bg", "CtGbaScene ct_gba_scenes"),
            ("obj", "CtGbaSprite ct_gba_sprites"),
        ):
            for index, original in enumerate(self.unpooled_table(declaration)):
                words = (
                    self.displayed_tile_words(index)
                    if kind == "bg"
                    else self.tile_words(kind, index)
                )
                self.assertEqual(words, self.data(original[0]), (kind, index))

    def test_field_tiles_leave_the_effect_scanline_palette_free(self):
        for index, scene in enumerate(self.data("ct_gba_scenes")):
            words = self.tile_words("bg", index)
            references = [ref for ref in scene[2] if ref]
            if scene[5]:
                references.append(scene[5])
            for reference in references:
                for entry in self.data(reference):
                    if entry >> 12 != 8:
                        continue
                    tile = entry & 1023
                    self.assertTrue(
                        all(
                            (word >> shift) & 15 < 8
                            for word in words[tile * 8 : tile * 8 + 8]
                            for shift in range(0, 32, 4)
                        ),
                        (index, reference, entry),
                    )

    def test_pack4_uses_gba_nibble_order_and_flips_share_exact_tiles(self):
        # Explicit expected bytes and an independent displayed-pixel decoder.
        pixels = [(x + y * 3) & 15 for y in range(8) for x in range(8)]
        self.assertEqual(gba_video.pack4(pixels)[:4], b"\x10\x32\x54\x76")
        bank = gba_video.TileBank()
        for hflip, vflip in ((False, False), (True, False), (False, True), (True, True)):
            displayed = [
                pixels[(7 - y if vflip else y) * 8 + (7 - x if hflip else x)]
                for y in range(8)
                for x in range(8)
            ]
            entry = bank.add(displayed)
            raw = bank.tiles[entry & 1023]
            actual = []
            for y in range(8):
                for x in range(8):
                    px, py = (7 - x if entry & 1024 else x), (7 - y if entry & 2048 else y)
                    actual.append(raw[py * 4 + px // 2] >> ((px & 1) * 4) & 15)
            self.assertEqual(actual, displayed)
        self.assertEqual(len(bank.tiles), 2)  # Blank plus one stored image.

    def test_direct_sprite_index_covers_the_complete_catalogue(self):
        sprites = self.data("ct_opening_sprites")
        lookup = self.data("ct_opening_sprite_indices")
        self.assertEqual(len(lookup), 512)
        self.assertGreater(len(sprites), 256)
        # The bonus rooms' actors follow the SNES catalogue and have a lookup of their own.
        count = int(re.search(r"ct_opening_sprite_count = (\d+);", self.source)[1])
        for index, sprite in enumerate(sprites[:count]):
            if sprite[0] < 512:
                self.assertEqual(lookup[sprite[0]], index)
        self.assertGreater(max(value for value in lookup if value != 65535), 255)
        for sid, index in enumerate(lookup):
            if index != 65535:
                self.assertLess(index, len(sprites))
                self.assertEqual(sprites[index][0], sid)

    def test_emitted_background_entries_fit_char_and_screen_memory(self):
        for index, scene in enumerate(self.data("ct_gba_scenes")):
            (
                tiles,
                palette,
                entries,
                maps,
                keys,
                pair_entries,
                count,
                pair_count,
                widths,
                heights,
                bldcnt,
                bldalpha,
                bg_count,
                _,
                bgs,
                *animation,
            ) = scene
            with self.subTest(scene=index):
                self.assertEqual(len(self.tile_words("bg", index)), count * 8)
                self.assertLessEqual(count, 1024)
                self.assertLessEqual(count * 32, 0xE000)  # First screen block.
                self.assertTrue(all(v == 0 for v in self.tile_words("bg", index)[:8]))
                self.assertEqual(len(self.data(palette)), 16)
                self.assertEqual(len(self.palette(palette)), 256)
                self.assertLessEqual(bg_count, 4)
                self.assertEqual(len(bgs), 4)
                for ref in entries:
                    if ref:
                        self.assertEqual(len(self.data(ref)) % 4, 0)
                        self.assertTrue(all((v & 1023) < count for v in self.data(ref)))
                for sources, priority, _ in bgs[:bg_count]:
                    self.assertLessEqual(priority, 3)
                    for s in sources:
                        if s == 255:
                            continue
                        self.assertLess(s, 6)
                        self.assertTrue(entries[s])
                        self.assertGreater(widths[s >> 1], 0)
                        self.assertGreater(heights[s >> 1], 0)
                for bg, ref in enumerate(maps):
                    if ref:
                        self.assertEqual(len(self.data(ref)), widths[bg] * heights[bg])
                        for s in (bg * 2, bg * 2 + 1):
                            if entries[s]:
                                self.assertLess(
                                    max(self.data(ref)) * 4 + 3, len(self.data(entries[s]))
                                )
                if pair_count:
                    pair_keys = self.data(keys)
                    values = self.data(pair_entries)
                    self.assertEqual(len(pair_keys), pair_count)
                    self.assertEqual(len(values), pair_count)
                    self.assertEqual(pair_keys, sorted(set(pair_keys)))
                    self.assertTrue(all((v & 1023) < count for v in values))
                else:
                    self.assertEqual((keys, pair_entries), (0, 0))
                self.assertLessEqual(bldalpha & 31, 16)
                self.assertLessEqual(bldalpha >> 8 & 31, 16)
                self.assertFalse(bldcnt & ~0x3FFF)

    def test_precomposed_maps_and_packed_collision_preserve_source_data(self):
        originals = self.data("ct_opening_scenes")
        unpooled = self.unpooled_table("CtOpeningScene ct_opening_scenes")
        for original, native, reference in zip(originals, self.data("ct_gba_scenes"), unpooled):
            sid = original[0]
            self.assertEqual(
                [original[i] for i in (8, 9, 17, 24, 25)],
                [0] * 5,
                "Software compositing references must stay outside cartridge ROM",
            )
            if not original[19]:
                self.assertEqual(original[10:14], [0] * 4)
                fields = [self.data(ref) for ref in reference[10:14]]
                expected = [a | (b << 8) | (c << 16) | (d << 24) for a, b, c, d in zip(*fields)]
                self.assertEqual(self.data(original[27]), expected, sid)
            entries = [self.data(ref) if ref else [] for ref in native[2]]
            maps = [
                self.data(ref or original[16][i][3]) if (ref or original[16][i][3]) else []
                for i, ref in enumerate(native[3])
            ]
            pairs = dict(zip(self.data(native[4]), self.data(native[5]))) if native[4] else {}
            for layer in range(native[12]):
                if not native[17][layer]:
                    self.assertNotIn(sid, opening.SCENE_ORDER[: opening.BAKED_SCENE_COUNT])
                    continue
                sublayers = [s for s in native[14][layer][0] if s != 255]
                width, height = native[18][layer], native[19][layer]
                baked = self.data(native[17][layer])
                self.assertEqual(len(baked), width * height)
                for y in range(height):
                    for x in range(width):
                        values = []
                        for sub in sublayers:
                            bg = sub // 2
                            w, h = native[8][bg], native[9][bg]
                            meta = maps[bg][((y // 2) % h) * w + ((x // 2) % w)]
                            values.append(entries[sub][meta * 4 + (y % 2) * 2 + x % 2])
                        expected = values[0]
                        if len(values) > 1:
                            back = values[1]
                            expected = (
                                pairs.get(expected * 65536 + back, expected)
                                if expected and back
                                else expected or back
                            )
                        self.assertEqual(baked[y * width + x], expected, (sid, layer, x, y))

    def test_every_emitted_obj_frame_reconstructs_the_original_raster(self):
        originals, natives = self.data("ct_opening_sprites"), self.data("ct_gba_sprites")
        extents = self.data("ct_obj_piece_extents")
        opacity_start = self.data("ct_obj_piece_opacity_start")
        opacity_indices = self.data("ct_obj_piece_opacity_rows")
        opacity_rows = self.data("ct_obj_opacity_rows")
        manifest = json.loads((ROOT / "build/generated/opening-assets-manifest.json").read_text())
        priority_hashes = {
            sprite["id"]: sprite.get("priority_sha256") for sprite in manifest["sprites"]
        }
        raster_references = {sprite["id"]: sprite["raster_array"] for sprite in manifest["sprites"]}
        bonus_manifest = ROOT / "build/generated/nds/dream-sprites.json"
        bonus_hashes = {}
        if bonus_manifest.exists():
            bonus_hashes = {
                sprite["logical_id"]: sprite["cell_pixel_sha256"]
                for sprite in json.loads(bonus_manifest.read_text())["sprites"]
            }
        bonus_hashes |= {
            source + visit_sprite_assets.SPRITE_OFFSET: [
                hashlib.sha256(frame).hexdigest() for frame in frames
            ]
            for source, frames in visit_sprite_assets.outfits(bytes(opening.read_rom())).items()
        }
        self.assertEqual(len(originals), len(natives))
        for index, (original, native) in enumerate(zip(originals, natives)):
            sid, width, height, _, anchor_y, frame_count, raster_ref, *_ = original
            tiles_ref, tile_starts_ref, piece_starts_ref, pieces_ref, palette_ref, masks_ref = (
                native
            )
            tiles, starts = self.tile_words("obj", index), self.data(tile_starts_ref)
            pstarts, pieces = self.data(piece_starts_ref), self.data(pieces_ref)
            self.assertEqual(
                raster_ref, 0, "Unused dense sprite rasters must not be retained in cartridge ROM"
            )
            raster = self.data(raster_references[sid]) if sid in raster_references else None
            masks = self.data(masks_ref) if masks_ref else None
            self.assertEqual(len(starts), frame_count + 1)
            self.assertEqual(len(pstarts), frame_count + 1)
            self.assertEqual(starts, sorted(starts))
            self.assertEqual(pstarts, sorted(pstarts))
            self.assertEqual(starts[-1] * 8, len(tiles))
            self.assertEqual(pstarts[-1], len(pieces))
            self.assertEqual(len(self.data(palette_ref)), 16)
            split = max(0, min(height, anchor_y - 16))
            ownership = bytearray()
            for frame in range(frame_count):
                with self.subTest(sprite=sid, frame=frame):
                    count = starts[frame + 1] - starts[frame]
                    self.assertLessEqual(count, 512)  # Actor half of OBJ VRAM.
                    self.assertLessEqual(pstarts[frame + 1] - pstarts[frame], 128)
                    decoded = bytearray(width * height)
                    selectors = bytearray([255]) * (width * height)
                    for x, y, attr, tile, mask, pixels in pieces[
                        pstarts[frame] : pstarts[frame + 1]
                    ]:
                        extent = mask
                        mask *= 16
                        shape, size = attr >> 2 & 3, attr & 3
                        self.assertLess(shape, 3)
                        pw, ph = OBJ_WIDTHS[shape][size], OBJ_HEIGHTS[shape][size]
                        self.assertLessEqual(tile + pw * ph // 64, count)
                        self.assertLessEqual(tile, 255)
                        if masks is not None:
                            self.assertLessEqual(mask + ph * 2, len(masks))
                        visible = []
                        for py in range(ph):
                            if masks is not None:
                                opaque = masks[mask + py * 2] | masks[mask + py * 2 + 1] << 32
                            else:
                                row_id = opacity_indices[opacity_start[extent] + py]
                                opaque = (
                                    opacity_rows[row_id * 2] | opacity_rows[row_id * 2 + 1] << 32
                                )
                            self.assertFalse(opaque >> pw)
                            for px in range(pw):
                                ti = starts[frame] + tile + (py // 8) * (pw // 8) + px // 8
                                value = tiles[ti * 8 + (py & 7)] >> ((px & 7) * 4) & 15
                                self.assertEqual(bool(opaque >> px & 1), bool(value))
                                if not value:
                                    continue
                                dx, dy = x + px, y + py
                                self.assertTrue(0 <= dx < width and 0 <= dy < height)
                                if priority_hashes.get(sid) is None:
                                    self.assertEqual(bool(attr & 128), dy >= split)
                                self.assertEqual(
                                    decoded[dy * width + dx], 0, "opaque pieces overlap"
                                )
                                decoded[dy * width + dx] = value
                                selectors[dy * width + dx] = (
                                    2 if attr & 64 else int(bool(attr & 128))
                                )
                                visible.append((dx, dy))
                        self.assertTrue(visible)
                        self.assertEqual(pixels, len(visible))
                        if masks is None:
                            self.assertGreater(extent, 0)
                            self.assertEqual(
                                extents[extent],
                                [
                                    min(dx for dx, _ in visible) - x,
                                    max(dx for dx, _ in visible) - x,
                                    min(dy for _, dy in visible) - y,
                                    max(dy for _, dy in visible) - y,
                                ],
                            )
                    if raster is None:
                        self.assertEqual(
                            hashlib.sha256(decoded).hexdigest(), bonus_hashes[sid][frame]
                        )
                    else:
                        expected = bytes(
                            raster[frame * width * height : (frame + 1) * width * height]
                        )
                        self.assertEqual(decoded, expected)
                    ownership.extend(selectors)
            if priority_hashes.get(sid) is not None:
                self.assertEqual(hashlib.sha256(ownership).hexdigest(), priority_hashes[sid])

    def background(self, native, maps, bounds, sample=None, light_window=None):
        """Decode emitted BG bytes with GBA priority/flip/alpha semantics.

        Deliberately does not call gba_video.compose_preview or entry_pixels:
        this checks the emitted representation rather than the packer's model.
        """
        (
            tiles_ref,
            palette_ref,
            entries_ref,
            _,
            keys_ref,
            values_ref,
            _,
            _,
            widths,
            heights,
            bldcnt,
            alpha,
            bg_count,
            _,
            bgs,
            *animation,
        ) = native
        tiles = self.tile_words("bg", self.data("ct_gba_scenes").index(native))
        palette = self.palette(palette_ref)
        entries = [self.data(ref) if ref else None for ref in entries_ref]
        pairs = dict(zip(self.data(keys_ref), self.data(values_ref))) if keys_ref else {}
        order = sorted(range(bg_count), key=lambda bg: (bgs[bg][1], bg))
        cache = {}

        def chip(entry):
            if entry not in cache:
                pixels = []
                for y in range(8):
                    for x in range(8):
                        px, py = (7 - x if entry & 1024 else x), (7 - y if entry & 2048 else y)
                        value = tiles[(entry & 1023) * 8 + py] >> (px * 4) & 15
                        pixels.append(palette[(entry >> 12) * 16 + value] if value else None)
                cache[entry] = pixels
            return cache[entry]

        def entry(s, cx, cy):
            bg = s >> 1
            meta = maps[bg][((cy >> 1) % heights[bg]) * widths[bg] + ((cx >> 1) % widths[bg])]
            return entries[s][meta * 4 + (cy & 1) * 2 + (cx & 1)]

        x0, y0, width, height = bounds
        rw, rh = sample or (width, height)
        output = [palette[0]] * (rw * rh)
        cell_cache = {}
        for dy in range(rh):
            sy = y0 + dy * height // rh
            cy, py = sy >> 3, sy & 7
            for dx in range(rw):
                sx = x0 + dx * width // rw
                cx, px = sx >> 3, sx & 7
                key = (cx, cy)
                if key not in cell_cache:
                    layers = []
                    for bg in order:
                        front, back = bgs[bg][0]
                        a = entry(front, cx, cy)
                        if back != 255:
                            b = entry(back, cx, cy)
                            a = (pairs.get(a << 16 | b, a) if b else a) if a else b
                        layers.append((bg, chip(a)))
                    cell_cache[key] = layers
                dark = light_window is not None and not hull_light.lit(light_window, sx, sy)
                visible = [
                    (bg, pixels[py * 8 + px])
                    for bg, pixels in cell_cache[key]
                    if pixels[py * 8 + px] is not None and not (dark and bgs[bg][0][0] >> 1 == 2)
                ]
                if not visible:
                    continue
                bg, color = visible[0]
                if (
                    bldcnt & 64
                    and bldcnt & (1 << bg)
                    and len(visible) > 1
                    and bldcnt & (256 << visible[1][0])
                ):
                    below = visible[1][1]
                    color = sum(
                        min(
                            31,
                            (
                                ((color >> shift) & 31) * (alpha & 31)
                                + ((below >> shift) & 31) * (alpha >> 8 & 31)
                            )
                            >> 4,
                        )
                        << shift
                        for shift in (0, 5, 10)
                    )
                output[dy * rw + dx] = color
        return output

    def test_emitted_backgrounds_match_rom_rasters_with_recorded_losses(self):
        rom = opening.visit_maps.image(opening.read_rom())
        manifest = json.loads((ROOT / "build/generated/opening-assets-manifest.json").read_text())
        from scene_cache import SceneCache

        cache = SceneCache(rom)
        for native, scene_manifest in zip(self.data("ct_gba_scenes"), manifest["scenes"]):
            sid = scene_manifest["id"]
            with self.subTest(scene=sid):
                compact = not scene_manifest["software_reference"]
                scene = (
                    opening.world_data(rom, sid - 496, compact=compact)
                    if sid >= 496
                    else (cache.load(sid) if compact else None)
                    or opening.field_data(rom, sid, compact=compact)
                )
                maps = scene["gba_maps"] if sid >= 496 else scene["layers"]
                actual = self.background(
                    native,
                    maps,
                    scene_manifest["bounds"],
                    (240, 160) if compact else None,
                    scene.get("light_window"),
                )
                expected = [scene["palette"][pixel] for pixel in scene["pixels"]]
                mismatch = sum(a != b for a, b in zip(actual, expected))
                self.assertEqual(mismatch, scene_manifest["gba"]["background_mismatch_pixels"])
                if sid == 2:
                    # Both live original E4/E5 map states need the new hardware
                    # layers; no cached Mode4 image is used by the renderer.
                    for state_manifest, (_, altered) in zip(
                        manifest["bedroom_states"], opening.bedroom_states(scene)
                    ):
                        actual = self.background(native, altered, scene_manifest["bounds"])
                        # Work in RGB5: the old Mode4 palette/LUT rounds some
                        # newly combined open-curtain colours. The hardware
                        # retains the exact source RGB5 addition instead.
                        expected = []
                        for y in range(scene["y"], scene["y"] + scene["height"]):
                            for x in range(scene["x"], scene["x"] + scene["width"]):
                                main = sub = coverage = 0
                                for bg, band in ((2, 0), (1, 0), (0, 0), (1, 1), (0, 1), (2, 1)):
                                    tile = altered[bg][
                                        ((y // 16) % scene["heights"][bg]) * scene["widths"][bg]
                                        + ((x // 16) % scene["widths"][bg])
                                    ]
                                    color = scene["atlases"][bg][band][
                                        tile * 256 + (y & 15) * 16 + (x & 15)
                                    ]
                                    if color:
                                        if scene["main_layers"] & (1 << bg):
                                            main, coverage = color, 1 << bg
                                        if scene["sub_layers"] & (1 << bg):
                                            sub = color
                                if main and sub and coverage & scene["effect_flags"] & 7:
                                    color = opening.blend_color(
                                        scene["palette"][main],
                                        scene["palette"][sub],
                                        scene["effect_flags"],
                                    )
                                else:
                                    color = scene["palette"][main or sub]
                                expected.append(color)
                        self.assertEqual(actual, expected, state_manifest["name"])

    def test_window_buffers_and_screen_ring_do_not_overlap_actor_vram(self):
        # Hardware 1D 4bpp OBJ layout: four64x64 objects form a256x64 canvas.
        self.assertEqual(4 * (64 * 64 // 2), 256 * 32)
        self.assertEqual(0x06010000 + 2 * 256 * 32, 0x06014000)
        self.assertEqual(0x06014000 + 512 * 32, 0x06018000)
        # Any scroll phase covers at most31x21 cells; modulo32 never aliases.
        for phase_x in range(8):
            for phase_y in range(8):
                xs = range(phase_x >> 3, ((phase_x + 239) >> 3) + 1)
                ys = range(phase_y >> 3, ((phase_y + 159) >> 3) + 1)
                addresses = {(y & 31) * 32 + (x & 31) for y in ys for x in xs}
                self.assertEqual(len(addresses), len(xs) * len(ys))
                self.assertLessEqual(len(xs), 31)
                self.assertLessEqual(len(ys), 21)

    def test_window_seven_frame_is_two_pixels_deep_around_a_plain_fill(self):
        art = gba_video.menu_art(opening.read_rom())
        frame = 2
        for width, height in ((192, 40), (96, 56)):
            image = gba_video.window_image(
                art, 6, width, height, gba_video.WINDOW_CROPS[6], palette=range(8)
            )
            self.assertEqual((len(image[0]), len(image)), (width, height))
            inside = {
                ink for row in image[frame : height - frame] for ink in row[frame : width - frame]
            }
            self.assertEqual(len(inside), 1)
            middle = image[height // 2]
            self.assertFalse(inside & set(middle[:frame] + middle[-frame:]))

    def test_bottom_window_dma_spans_cover_exactly_the_hardware_visible_words(self):
        # Decode the six64x32 OBJs exactly as hardware scans them. The bottom
        # objects start at y152, so only their first eight rows reach the LCD.
        width, height = gba_video.WINDOW_W, gba_video.WINDOW_H
        x0, y0 = (240 - width) // 2, 160 - height
        visible = set()
        for half in range(2):
            for column in range((width + 63) // 64):
                for py in range(32):
                    for px in range(64):
                        if not (
                            0 <= x0 + column * 64 + px < 240 and 0 <= y0 + half * 32 + py < 160
                        ):
                            continue
                        tile = column * 64 + half * 32 + (py // 8) * 8 + px // 8
                        visible.add(tile * 8 + py % 8)
        copied = {
            column * 512 + word
            for column in range((width + 63) // 64)
            for word in range(((height + 7) // 8) * 64)
        }
        self.assertEqual(visible, copied)
        self.assertEqual(len(visible) * 4, 3840)
        self.assertEqual(8192 - len(visible) * 4, 4352)
        templates = self.data("ct_window_tiles")
        for colour, template in enumerate(templates):
            # Start with stale unrelated pixels in the hidden buffer; opening
            # and closing must still reproduce the old full8KiB operations.
            for band in range(0, height // 2 + 1, 4):
                old = [0] * 2048
                new = [(i * 0x01234567 + 0x89ABCDEF) & 0xFFFFFFFF for i in range(2048)]
                for word in copied:
                    new[word] = 0
                for row in range(height // 2 - band, height // 2 + band):
                    for tx in range(width // 8):
                        at = (tx // 8) * 512 + (row // 8) * 64 + (tx % 8) * 8 + row % 8
                        old[at] = new[at] = template[at]
                self.assertTrue(all(old[at] == new[at] for at in visible), (colour, band))
        # A tall HUD and world labels intentionally keep their full-canvas
        # initialization. Guard against accidentally broadening this helper.
        # The renderer is render.c plus the sections it includes.
        renderer = "".join(
            path.read_text()
            for path in [ROOT / "src/render/render.c", *sorted((ROOT / "src/render").glob("*.inc"))]
        )

        def function(name):
            start = renderer.index("{", renderer.index("void " + name + "("))
            depth = 1
            end = start + 1
            while depth:
                depth += (renderer[end] == "{") - (renderer[end] == "}")
                end += 1
            return renderer[start:end]

        self.assertIn("canvas_flip(WINDOW_X, WINDOW_Y)", function("window_begin"))
        for name in ("prepare_battle", "prepare_world_labels"):
            body = function(name)
            self.assertIn("canvas_flip(0, 0)", body)
            self.assertNotIn("window_visible_canvas(", body)

    def test_inline_dialogue_width_preserves_all_character_advances_and_corpus_pages(self):
        font = (ROOT / "build/generated/ui_font_small.c").read_text()
        widths = [int(value) for value in re.findall(r"\{(\d+),\{", font)]
        self.assertEqual(len(widths), 97)
        old_table = {chr(code): widths[code - 32] + 1 for code in range(32, 128)}
        old_table["é"] = widths[96] + 1

        def old_width(char):
            # Former glyph_width with surface_window=1 after canvas_flip.
            return old_table.get(char, old_table["?"])

        def new_width(char):
            code = ord(char)
            if code == 0xE9:
                return widths[96] + 1
            if code < 32 or code > 127:
                code = ord("?")
            return widths[code - 32] + 1

        self.assertEqual(
            [old_width(chr(c)) for c in range(256) if c != 0xE9],
            [new_width(chr(c)) for c in range(256) if c != 0xE9],
        )
        # The accent stands in a column of its own beside the letter.
        self.assertEqual(new_width("é"), new_width("e") + 1)

        def layout(value, view, width, choices):
            # Preserve the actual pagination contract (indents, speaker wraps,
            # wrapped continuation lines and choice cursors), with width as
            # the sole exchanged operation. Compare every successive page.
            p = view
            line = 0
            original_line = value[:view].count("\n") + value[:view].count("\r")
            left = wrap = x = 31
            line_start = True
            wrapped = False
            items = []
            choice_y = -1
            q = p
            while q < len(value) and value[q] not in " \n":
                q += 1
            if q > p and value[q - 1] == ":":
                wrap = 41

            def word_width(at):
                total = 0
                while at < len(value) and value[at] not in " \n\r\x02":
                    total += width(value[at])
                    at += 1
                return total

            while p < len(value) and line < 4 and len(items) < 200:
                c = value[p]
                choice = choices and 1 <= original_line <= 2
                if line_start and choice and x < 41:
                    x = left = 41
                line_start = False
                if c == "\r":
                    p += 1
                    original_line += 1
                    line_start = True
                    continue
                if c == "\n" and wrapped and not choices and value[p + 1 : p + 2] == "\x02":
                    p += 2
                    original_line += 1
                    x += width(" ")
                    continue
                if c == "\n":
                    p += 1
                    line += 1
                    x = left = wrap = 31
                    original_line += 1
                    line_start = True
                    wrapped = False
                    items.append((0, 0, 0))
                    continue
                if c == "\x02":
                    p += 1
                    if x < 41:
                        x = left = wrap = 41
                    continue
                if x == left and c == " ":
                    p += 1
                    continue
                if (
                    c != " "
                    and (p == view or value[p - 1] in " \n\x02")
                    and x > left
                    and x + word_width(p) > 209
                ):
                    line += 1
                    x = left = wrap
                    wrapped = True
                    if line >= 4:
                        break
                if x + width(c) > 209:
                    line += 1
                    x = left = wrap
                    wrapped = True
                    if line >= 4:
                        break
                if choices and original_line == 2 and choice_y < 0:
                    choice_y = 125 + line * 8
                items.append((c, x - 24, line))
                x += width(c)
                p += 1
            while p < len(value) and value[p] in "\n\r \x02":
                p += 1
            return tuple(items), p if p < len(value) else 0, choice_y

        from extract_events import cstring

        corpus = json.loads((ROOT / "build/generated/event-dialogue.json").read_text())
        names = ("Crono", "Marle", "Lucca", "Robo", "Frog", "Ayla", "Magus")

        def substitutions(raw):
            result = []
            p = 0
            while p < len(raw):
                c = raw[p]
                p += 1
                if c == "\x01" and p < len(raw):
                    token = ord(raw[p])
                    p += 1
                    if 0x13 <= token <= 0x19:
                        result.append(names[token - 0x13])
                    elif token in (0x1A, 0x1B, 0x1C, 0x1D):
                        result.append(names[(token - 0x1A) % 3])
                    elif 0x0D <= token <= 0x0F:
                        result.append("123")
                    elif token == 0x1F:
                        result.append("Mid-Potion")
                    elif token == 0x20:
                        result.append("Epoch")
                elif c == "\x03":
                    p += 2
                elif c == "\x04":
                    break
                else:
                    result.append(c)
            return "".join(result)

        pages = 0
        for key, raw in corpus.items():
            encoded = ast.literal_eval(cstring(raw))
            for source_page in re.split("[\f\v]", encoded):
                value = substitutions(source_page)
                for choices in (False, True):
                    view = 0
                    visited = set()
                    while True:
                        old = layout(value, view, old_width, choices)
                        self.assertEqual(
                            layout(value, view, new_width, choices), old, (key, view, choices)
                        )
                        pages += 1
                        if not old[1]:
                            break
                        self.assertNotIn(old[1], visited)
                        visited.add(old[1])
                        view = old[1]
        self.assertGreater(pages, len(corpus) * 2)


class CompositePaletteReservation(unittest.TestCase):
    def test_large_composite_moves_past_the_scanline_palette(self):
        colors = list(range(1, 16))
        palettes = gba_video.CompositePalettes([0] * 128)
        palettes.pack([colors])
        bank, lookup = palettes.place(colors)
        self.assertNotEqual(bank, 8)
        output = palettes.palette()
        self.assertEqual(output[136:144], [0] * 8)
        self.assertEqual([output[bank * 16 + lookup[color]] for color in colors], colors)

    def test_exhausted_composites_never_use_the_scanline_slots(self):
        palettes = gba_video.CompositePalettes([0] * 128)
        tiles = [list(range(1 + group * 15, 16 + group * 15)) for group in range(12)]
        palettes.pack(tiles, trials=4)
        for colors in tiles:
            bank, lookup = palettes.place(colors)
            self.assertTrue(
                all(bank * 16 + index not in range(136, 144) for index in lookup.values())
            )
            output = palettes.palette()
            available = (
                output[bank * 16 + 1 : bank * 16 + 1 + palettes.row_limit(bank - 8)]
                if bank >= 8
                else output[bank * 16 + 1 : bank * 16 + 16]
            )
            for color in colors:
                actual = output[bank * 16 + lookup[color]]
                self.assertEqual(
                    gba_video._distance(color, actual),
                    min(gba_video._distance(color, candidate) for candidate in available),
                )
        self.assertEqual(palettes.palette()[136:144], [0] * 8)


if __name__ == "__main__":
    unittest.main(verbosity=2)
