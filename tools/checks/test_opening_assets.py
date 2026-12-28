"""Check opening asset boundaries and original-ROM/oracle agreement."""

from __future__ import annotations

import json
import hashlib
import re
import struct
import unittest
import zlib
from array import array

import toolpath  # noqa: F401
import extract_opening_assets as opening
import opening_content


class OpeningAssets(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = opening.read_rom()
        cls.generated = opening.ROOT / "build/generated"
        cls.manifest = json.loads((cls.generated / "opening-assets-manifest.json").read_text())
        cls.source = (cls.generated / "opening_assets.c").read_text()

    def values(self, name, typ="B"):
        pattern = r"const uint(?:8|16)_t " + re.escape(name) + r"\[[^\n]+?=\s*\{(.*?)\n\};"
        match = re.search(pattern, self.source, re.S)
        self.assertIsNotNone(match, name)
        return array(typ, map(int, re.findall(r"\d+", match[1])))

    def test_snes_native_rgb5_half_math_and_clamp_order(self):
        # RGB8 expansion plus separate right shifts incorrectly gives31 here.
        self.assertEqual(opening.blend_color(31, 30, 0x40), 30)
        # Halving must precede saturation: clamp-before-half would give15.
        self.assertEqual(opening.blend_color(31, 31, 0x40), 31)
        self.assertEqual(opening.blend_color(31, 31, 0), 31)
        self.assertEqual(opening.blend_color(4, 7, 0xC0), 0)
        main, sub = 31 | (20 << 5) | (9 << 10), 30 | (17 << 5) | (14 << 10)
        self.assertEqual(opening.blend_color(main, sub, 0x40), 30 | (18 << 5) | (11 << 10))

    def test_original_scene_bounds_exits_and_preview_extents(self):
        expected = {
            1: (0, 0, 256, 224),
            2: (256, 16, 256, 224),
            5: (0, 304, 768, 464),
            6: (0, 0, 256, 256),
            7: (0, 0, 256, 256),
            8: (0, 0, 256, 224),
            434: (0, 0, 256, 224),
            439: (0, 0, 768, 368),
            496: (256, 128, 512, 384),
            112: (0, 0, 512, 512),
            113: (0, 0, 256, 224),
        }
        for era in opening.WORLD_ERAS:
            expected[496 + era] = opening.WORLD_BOUNDS[era]
        for sid in (
            opening.EARLY_FIELD_SCENES + opening.CATHEDRAL_FIELD_SCENES + opening.STORY_FIELD_SCENES
        ):
            header = self.rom[0x360000 + sid * 14 : 0x360000 + sid * 14 + 14]
            # C0:7477 uses BG1 dimensions only when the header's high bit
            # is set. Otherwise the authored camera can extend past the grid.
            pointer = (
                int.from_bytes(
                    self.rom[
                        opening.maps.MAP_PTRS
                        + int.from_bytes(header[4:6], "little") * 3 : opening.maps.MAP_PTRS
                        + int.from_bytes(header[4:6], "little") * 3
                        + 3
                    ],
                    "little",
                )
                - 0xC00000
            )
            raw = opening.maps.lz_decompress(self.rom, pointer)
            if header[10] & 128:
                expected[sid] = (0, 0, ((raw[0] & 3) + 1) * 256, ((raw[0] >> 2 & 3) + 1) * 256)
            else:
                x, y = header[10] * 16, header[11] * 16
                expected[sid] = (x, y, (header[12] + 1) * 16 - x, (header[13] + 1) * 16 - y)
        expected.update({sid: (0, 0, 1024, 1024) for sid in opening_content.COMPOSED_SCENES})
        self.assertEqual(set(expected), {s["id"] for s in self.manifest["scenes"]})
        self.assertEqual([s["id"] for s in self.manifest["scenes"]], list(opening.SCENE_ORDER))
        for scene in self.manifest["scenes"]:
            sid = scene["id"]
            with self.subTest(scene=sid):
                self.assertEqual(tuple(scene["bounds"]), expected[sid])
                png = (opening.ROOT / "build/previews" / f"opening-scene-{sid}.png").read_bytes()
                self.assertEqual(struct.unpack(">II", png[16:24]), tuple(scene["raster_size"]))
                if sid < 496:
                    exits = json.loads(json.dumps(opening.maps.scene_exits(self.rom, sid)))
                    self.assertEqual(scene["exits"], exits)

    def test_obj_priority_occlusion_is_regenerated_with_every_scene(self):
        for scene in self.manifest["scenes"]:
            if not scene["software_reference"]:
                continue  # These fields use native BG priority/OAM directly.
            with self.subTest(scene=scene["id"]):
                mask = self.values(f"ct_scene_{scene['id']}_occlusion")
                self.assertEqual(len(mask), scene["bounds"][2] * scene["bounds"][3])
                self.assertTrue(set(mask).issubset({0, 3, 7, 15}))
                self.assertEqual(
                    hashlib.sha256(mask.tobytes()).hexdigest(), scene["occlusion_sha256"]
                )
        # On this BG1-low bedsheet, priorities0/1 are behind it;2/3 are above it.
        mask = self.values("ct_scene_2_occlusion")[(136 - 16) * 256 + 424 - 256]
        self.assertEqual([bool(mask & (1 << p)) for p in range(4)], [True, True, False, False])

    def test_curtain_states_preserve_full_original_tile_map_signatures(self):
        scene = opening.field_data(self.rom, 2)
        states = opening.bedroom_states(scene)
        manifest = self.manifest["bedroom_states"]
        self.assertEqual([item["name"] for item in manifest], ["closed", "open"])
        self.assertEqual(len(manifest), len(states))
        for data, (name, layers) in zip(manifest, states):
            with self.subTest(state=name):
                self.assertEqual(
                    data["tile_hashes"], [opening.tile_hash(layer) for layer in layers]
                )
                for key in ("pixel", "occlusion"):
                    values = self.values(data[key + "_array"])
                    self.assertEqual(len(values), 256 * 224)
                    self.assertEqual(
                        hashlib.sha256(values.tobytes()).hexdigest(), data[key + "_sha256"]
                    )
                # The offscreen closed-curtain save buffer is part of the signature.
                for layer, original in zip(layers, scene["layers"]):
                    for y in range(11):
                        self.assertEqual(
                            layer[(0x12 + y) * 64 + 0x13 : (0x12 + y) * 64 + 0x1C],
                            original[(0x02 + y) * 64 + 0x13 : (0x02 + y) * 64 + 0x1C],
                        )
        self.assertNotEqual(manifest[0]["tile_hashes"], manifest[1]["tile_hashes"])
        # Restoring the saved graphics exactly restores the original visible map.
        self.assertEqual(self.values(manifest[0]["pixel_array"]), self.values("ct_scene_2_pixels"))
        self.assertEqual(
            self.values(manifest[0]["occlusion_array"]), self.values("ct_scene_2_occlusion")
        )

    def test_sleeping_dark_cover_stays_behind_the_native_bedsheet(self):
        cover = next(sprite for sprite in self.manifest["sprites"] if sprite["id"] == 157)
        pixels = self.values("ct_opening_sprite_157_frames")
        self.assertEqual(cover["frames"], 1)
        mask = self.values("ct_scene_2_occlusion")
        width, height = cover["width"], cover["height"]
        hidden = 0
        for i, color in enumerate(pixels[: width * height]):
            if color:
                x = 424 + i % width - cover["anchor"][0]
                y = 144 + i // width - cover["anchor"][1]
                # Original scene2 obj11 uses8E08: both halves have OBJ priority0.
                self.assertTrue(mask[(y - 16) * 256 + x - 256] & 1)
                hidden += 1
        self.assertEqual(hidden, 640)
        palette = self.values("ct_scene_2_palette", "H")
        for state in self.manifest["bedroom_states"]:
            background = self.values(state["pixel_array"])
            self.assertEqual(palette[background[(136 - 16) * 256 + 424 - 256]], 0x5F5B)

    def test_original_sleeping_oracle_confirms_cover_depth_and_bedsheet_color(self):
        path = opening.ROOT / "build/oracle/bedroom-sleeping"
        if not path.with_suffix(".wram").exists() or not path.with_suffix(".png").exists():
            self.skipTest("Original sleeping-room capture not available locally")
        ram = path.with_suffix(".wram").read_bytes()
        self.assertEqual(ram[0xF80 + 11 * 2], 0x08)
        self.assertEqual(ram[0xC00 + 11 * 2 : 0xC02 + 11 * 2], b"\0\0")
        self.assertEqual(ram[0xF80 + 1 * 2], 0x26)
        self.assertEqual(ram[0xC00 + 1 * 2 : 0xC02 + 1 * 2], b"\x20\x20")
        # The oracle frontend writes RGB8 PNG scanlines without PNG filters.
        png, compressed, pos = path.with_suffix(".png").read_bytes(), b"", 8
        while pos < len(png):
            size = int.from_bytes(png[pos : pos + 4], "big")
            kind, data = png[pos + 4 : pos + 8], png[pos + 8 : pos + 8 + size]
            if kind == b"IHDR":
                width, height = struct.unpack(">II", data[:8])
            if kind == b"IDAT":
                compressed += data
            pos += 12 + size
        self.assertEqual((width, height), (256, 224))
        raw = zlib.decompress(compressed)
        y, x = 119, 168  # map(424,136), original fixed camera(256,17)
        self.assertEqual(raw[y * (width * 3 + 1)], 0)
        offset = y * (width * 3 + 1) + 1 + x * 3
        red, green, blue = raw[offset : offset + 3]
        # SNES9x's RGB565 callback duplicates green's high bit. Undo that toRGB5.
        word = (
            round(red * 31 / 255)
            | ((round(green * 63 / 255) >> 1) << 5)
            | (round(blue * 31 / 255) << 10)
        )
        self.assertEqual(word, 0x5F5B)
        closed = self.values(self.manifest["bedroom_states"][0]["pixel_array"])
        palette = self.values("ct_scene_2_palette", "H")
        # Every pixel of the24x24 lower bedsheet and frame matches the source;
        # the incorrect dark cover used to draw across precisely this region.
        for y in range(106, 130):
            for x in range(155, 179):
                offset = y * (width * 3 + 1) + 1 + x * 3
                red, green, blue = raw[offset : offset + 3]
                original = (
                    round(red * 31 / 255)
                    | ((round(green * 63 / 255) >> 1) << 5)
                    | (round(blue * 31 / 255) << 10)
                )
                self.assertEqual(palette[closed[(y + 1) * 256 + x]], original, (x, y))

    def test_original_curtain_states_match_all_mutable_map_tiles(self):
        scene = opening.field_data(self.rom, 2)
        candidates = {
            tuple(opening.tile_hash(layer) for layer in layers): (name, layers)
            for name, layers in opening.bedroom_states(scene)
        }
        for name, expected_state in (
            ("bedroom-sleeping", "closed"),
            ("route-bedroom-free", "open"),
            ("curtain-finish", "closed"),
        ):
            path = opening.ROOT / "build/oracle" / (name + ".wram")
            if not path.exists():
                self.skipTest("Original curtain snapshots not available locally")
            ram, layers = path.read_bytes(), []
            for k in range(3):
                # Source WRAM rows interleave three64-byte graphic planes and
                # one64-byte property plane; the first two bits hold tile bit8.
                layers.append(
                    [
                        ram[0x3000 + y * 256 + k * 64 + x]
                        | ((((ram[0x30C0 + y * 256 + x] >> k) & 1) << 8) if k < 2 else 0)
                        for y in range(64)
                        for x in range(64)
                    ]
                )
            hashes = tuple(opening.tile_hash(layer) for layer in layers)
            with self.subTest(snapshot=name):
                self.assertIn(hashes, candidates)
                state, expected_layers = candidates[hashes]
                self.assertEqual(state, expected_state)
                self.assertEqual(layers, expected_layers)

    def test_rom_connections_keep_original_overworld_geography(self):
        scenes = {s["id"]: s for s in self.manifest["scenes"]}
        self.assertTrue(
            any(e["kind"] == "world" and e["dpos"] == [440, 280] for e in scenes[1]["exits"])
        )
        self.assertTrue(
            any(e["kind"] == "world" and e["dpos"] == [424, 232] for e in scenes[5]["exits"])
        )
        world = scenes[496]["exits"]
        self.assertTrue(any(e["dest"] == 1 and e["pos"] == [432, 272] for e in world))
        self.assertTrue(any(e["dest"] == 5 and e["pos"] == [416, 224] for e in world))
        self.assertFalse(any(e["dest"] == 5 and e["kind"] == "scene" for e in scenes[1]["exits"]))

    def test_room_pixels_luts_and_blend_tables_stay_out_of_ui_palette(self):
        for scene in self.manifest["scenes"]:
            sid = scene["id"]
            with self.subTest(scene=sid):
                if scene["pixel_array"] != "0":
                    pixels = self.values(scene["pixel_array"])
                    self.assertEqual(len(pixels), scene["bounds"][2] * scene["bounds"][3])
                    self.assertGreater(min(pixels), 0)
                    self.assertLess(max(pixels), 240)
                if scene["software_reference"]:
                    lut = self.values(f"ct_scene_{sid}_actor_lut")
                    self.assertEqual(len(lut), len(self.manifest["sprites"]) * 16)
                    self.assertTrue(all(lut[i] == 0 for i in range(0, len(lut), 16)))
                    self.assertLess(max(lut), 240)
                    if sid != 496:
                        blend = self.values(f"ct_scene_{sid}_blend_lut")
                        self.assertEqual(len(blend), 65536)
                        self.assertLess(max(blend), 240)
        adaptation = {s["id"]: s["palette_adaptation"] for s in self.manifest["scenes"]}
        # Legacy full references preserve their earlier palette contract;
        # appended previews independently report any palette adaptation.
        legacy = {s["id"] for s in self.manifest["scenes"] if s["software_reference"]}
        self.assertEqual(
            {sid for sid, a in adaptation.items() if sid in legacy and a["pixels_changed"]}, {439}
        )
        self.assertLess(adaptation[439]["pixels_changed"], 300)
        self.assertLessEqual(adaptation[439]["max_squared_rgb5_error"], 5)

    def test_sprite_frame_bounds_and_original_miniature(self):
        for sprite in self.manifest["sprites"]:
            with self.subTest(sprite=sprite["id"]):
                # Bounds are source assembly coordinates, not the old 96px
                # preview crop. The packed frame-bound entries are bytes.
                self.assertLessEqual(sprite["width"], 255)
                self.assertLessEqual(sprite["height"], 255)
                self.assertLessEqual(sprite["frames"], 256)
        mini = next(s for s in self.manifest["sprites"] if s["id"] == 32768)
        self.assertEqual((mini["width"], mini["height"], mini["anchor"]), (18, 17, [9, 17]))
        bounds = self.values("ct_opening_sprite_32768_bounds")
        self.assertEqual(len(bounds), mini["frames"] * 4)
        self.assertTrue(
            all(bounds[i + 2] <= 18 and bounds[i + 3] <= 17 for i in range(0, len(bounds), 4))
        )
        # Original C2:2882 overrides the environmental OBJ colors with the
        # current character's row from the shared character-palette packet0.
        colors = opening.packet(self.rom, 0x6FEA0, 0)
        expected = [0] + [
            int.from_bytes(colors[i * 2 : i * 2 + 2], "little") & 32767 for i in range(1, 16)
        ]
        self.assertEqual(list(self.values("ct_opening_sprite_32768_obj_palette", "H")), expected)

    def test_scripted_tile_copies_have_their_merged_tiles(self):
        # These rooms merge BG1's and BG2's high bands into one GBA layer and copy
        # tiles into it. A pair without its merged tile shows black for the back one.
        for sid in (10, 24, 27, 81, 355, 357):
            scene = opening.field_data(self.rom, sid, sid not in opening.LEGACY_SCENE_ORDER)
            states = opening.script_map_states(self.rom, scene)
            video = opening.native_video(scene, states)
            stored = opening.native_video(scene)
            with self.subTest(scene=sid):
                self.assertTrue(states)
                self.assertLess(set(stored["pair_keys"]), set(video["pair_keys"]))
                row = next(row for row in self.manifest["scenes"] if row["id"] == sid)
                self.assertEqual(row["gba"]["composites"], len(video["pair_keys"]))

    def test_every_original_opening_actor_palette_is_exact(self):
        ids = [s["id"] for s in self.manifest["sprites"]]
        _, _, pointers, _ = opening.sprites.parse_tables(self.rom)
        for scene in opening.SCENES:
            if scene not in opening.LEGACY_SCENE_ORDER:
                continue  # Independent native OBJ palette test covers new fields.
            palette = self.values(f"ct_scene_{scene}_palette", "H")
            lut = self.values(f"ct_scene_{scene}_actor_lut")
            if scene in opening.CANYON_SCENES:
                sprite_ids = opening.scene_sprite_ids(self.rom, scene)
            else:
                actors = opening.script.extract_actors(self.rom, scene)[0]
                sprite_ids = {
                    a["sprite"]
                    for a in actors
                    if a["sprite"] is not None and a["sprite"] not in (3, 4, 5, 6)
                }
            for sid in sprite_ids:
                with self.subTest(scene=scene, sprite=sid):
                    index = ids.index(sid)
                    original = opening.sprites.read_sprite_palette(
                        self.rom, pointers, opening.sprites.read_header(self.rom, sid)["palette"]
                    )
                    for color in range(1, 16):
                        self.assertEqual(
                            palette[lut[index * 16 + color]], opening.bgr555(original[color])
                        )

    def test_original_core_world_memory_matches_rom_decoder(self):
        path = opening.ROOT / "build/oracle/world-house-exit.wram"
        video = opening.ROOT / "build/oracle/world-house-exit.vram"
        if not path.exists() or not video.exists():
            self.skipTest("Original core world snapshot not captured locally")
        ram, vram = path.read_bytes(), video.read_bytes()
        h = 0x60000 + int.from_bytes(self.rom[0x6FD00:0x6FD02], "little")
        d = self.rom[h : h + 23]
        defs = opening.packet(self.rom, 0x6FF00, d[16])
        grids = opening.packet(self.rom, 0x6FF20, d[17])
        self.assertEqual(defs[:2048], ram[0x3000:0x3800])
        self.assertEqual(defs[2048:], ram[0x3800:0x4000])
        self.assertEqual(grids[:6144], ram[0x4000:0x5800])
        self.assertEqual(grids[6144:], ram[0x5800:0x7000])
        self.assertEqual(opening.packet(self.rom, 0x6FF80, d[20]), ram[0x7000:0x7200])
        self.assertEqual(opening.packet(self.rom, 0x6FDF0, 0)[:1024], vram[0x2000:0x2400])


if __name__ == "__main__":
    unittest.main(verbosity=2)
