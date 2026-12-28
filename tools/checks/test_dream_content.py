"""Cross-check the new DS bridge against source data and native GBA pixels."""

import unittest
import toolpath  # noqa: F401
from roms import snes_rom
from dream_content import attack_records
from dream_room import extract
from dream_routes import DS_PALETTE_PROGRAM, extract as routes, palette_programs
import field_palette
import field_tiles
from extract_nds_assets import ROOT
from dream_text import decode as text_decode
import maps
from dream_field_assets import Sources, metas, screen_layers
from dream_sprite_assets import field_animation


class DreamContentTests(unittest.TestCase):
    def test_eclipse_magus_pose_uses_legacy_field_bank(self):
        root = ROOT / "build"
        arm9 = (root / "re/nds/arm9-decoded.bin").read_bytes()
        source = root / "generated/nds/nitrofs/PS_BIN"
        slots = (source / "SlotAddress.bin").read_bytes()
        intervals = (source / "IntervalAddress.bin").read_bytes()
        animation = field_animation(arm9, 258, slots, intervals)
        self.assertEqual(animation["bank"], 6)
        self.assertEqual(animation["facing_stride"], 244)
        pose = animation["actions"][0x12]
        self.assertEqual(pose["intervals"], [25, 35])
        self.assertEqual(pose["slots_by_facing"], [[144, 75], [141, 72], [142, 73], [143, 74]])

    def test_unloaded_graphics_are_rejected_when_reachable(self):
        raw = (0x430C).to_bytes(2, "little") + b"\x01" + b"\0" * 9
        with self.assertRaisesRegex(ValueError, "absent graphics"):
            metas(raw, 1, 256, True, {0})
        # Unused source definitions are not silently wrapped into another bank.
        self.assertEqual(metas(raw, 1, 256, True, set())[0][0][0], 0xFFFF)

    def test_bg3_palette_numbers_are_the_snes_sub_palettes(self):
        rom = snes_rom().read_bytes()
        tables = maps.get_entries_3byte(rom, maps.ASM3_PTRS, 19)
        chips = ROOT / "build/generated/nds/nitrofs/PS_BIN/ChipTable"
        shared = 0
        for scene in range(496):
            path = chips / f"ChipTableBg3_{scene:04d}.dat"
            bank = rom[maps.SCENE_HDR + scene * 14 + 2]
            if not path.exists() or bank >= len(tables) or not tables[bank]:
                continue
            original = maps._metatiles(maps.lz_decompress(rom, tables[bank]), 256, 4, False)
            for source, port in zip(
                original, metas(path.read_bytes(), 256, 1024, palette_colours=4)
            ):
                for (tile, base, *_), (ds_tile, ds_base, *_) in zip(source, port):
                    if tile and tile == ds_tile:
                        self.assertEqual(base, ds_base)
                        shared += 1
        self.assertGreater(shared, 100000)

    def test_fog_blends_over_sprites_on_the_sub_screen(self):
        self.assertEqual(screen_layers(0xB4), (0x04, 0x13))
        source = Sources()
        for scene in (595, 661, 662):
            # Both mist bands average with the ground's two bands and the sprites.
            self.assertEqual(source.scene(scene)["video"]["bldcnt"], 0x1C43)
        # Sprites on the main screen are not part of the sub screen's sum.
        self.assertFalse(source.scene(646)["video"]["bldcnt"] & 0x1000)

    def test_mist_room_draws_bg3_from_the_animated_colours(self):
        words = Sources().scene(626)["video"]["entries"][4]
        self.assertEqual({word >> 12 for word in words if word}, {1})

    def test_tile_programs_match_the_original_table(self):
        field = (ROOT / "build/re/nds/overlay_04-decoded.bin").read_bytes()
        rom = snes_rom().read_bytes()
        changed = [
            selector
            for selector in range(64)
            if list(field_tiles.ds_records(field, selector))
            != list(field_tiles.records(rom, selector))
        ]
        self.assertEqual(changed, [0, 4, 44])

    def test_vortex_rooms_animate_their_tiles(self):
        sources = Sources()
        for scene, tracks in ((645, 7), (646, 5), (632, 6), (601, 0), (592, 0)):
            video = sources.scene(scene)["video"]
            self.assertEqual(len(video["animations"]), tracks)
            for track in video["animations"]:
                self.assertEqual(
                    len(track["tiles"]), 32 * len(track["destinations"]) * len(track["durations"])
                )
                self.assertLess(max(track["destinations"]), video["tile_count"])

    def test_ds_dialogue_names_pages_and_unknown_controls(self):
        text, error = text_decode(bytes.fromhex("c5b7c5b8c5bdc5bfc5be02"), {})
        self.assertIsNone(error)
        self.assertEqual(text, "\x01\x13\x01\x14\x01\x19\f\x01\x20")
        self.assertEqual(text_decode(bytes.fromhex("c6fe02"), {}), (None, "C6FE"))
        self.assertEqual(
            text_decode(bytes.fromhex("c682c683c68402"), {}), ("\x01\x1b\x01\x1c\x01\x1d", None)
        )

    def test_ds_attacks_match_verified_shared_effects(self):
        original = snes_rom().read_bytes()
        ids = [31, 35, 54, 73, 86, 87, 88, 91, 98, 105, 137, 143, 152, 154, 158, 252]
        for r in attack_records(ids):
            tech = r["tech_id"]
            h = bytes.fromhex(r["effect_header_hex"])
            c = bytes.fromhex(r["control_hex"])
            self.assertEqual(h, original[0xC7AC9 + tech * 12 : 0xC7AC9 + (tech + 1) * 12])
            old = original[0xC6FCA + tech * 11 : 0xC6FCA + (tech + 1) * 11]
            self.assertEqual(c[1:5], old[:4])
            self.assertEqual(r["effect_id"], old[4])
            self.assertEqual(r["extra_id"], old[7])
            self.assertEqual(
                bytes.fromhex(r["target_hex"]),
                original[0xC86C9 + tech * 2 : 0xC86C9 + (tech + 1) * 2],
            )
            self.assertEqual(
                bytes.fromhex(r["extra_routine_hex"]),
                original[0xC2A05 + old[7] * 3 : 0xC2A05 + (old[7] + 1) * 3],
            )

    def test_three_routes_reach_distinct_source_shades(self):
        r = routes()
        self.assertEqual(r["scene_count"], 126)
        self.assertEqual(
            {k: (v["entrance"], v["shade"]) for k, v in r["routes"].items() if "shade" in v},
            {"present": (595, 646), "future": (661, 647), "antiquity": (662, 645)},
        )
        for route in (v for v in r["routes"].values() if "shade" in v):
            self.assertIn(route["shade"], route["possible_scenes"])
            self.assertEqual(len(route["world_exit_scenes"]), 1)
        self.assertTrue(
            any(e["kind"] == "unresolved_exit" for s in r["scenes"] for e in s["edges"])
        )

    def test_native_room_tiles_preserve_all_source_pixels(self):
        r = extract()
        colors = r["colors"]
        native = []
        for y in range(256):
            for x in range(256):
                color = colors[0]
                for screen in reversed(r["maps"]):
                    w = screen[y // 8 * 32 + x // 8]
                    t = r["tiles"][w & 1023]
                    px = 7 - x % 8 if w & 1024 else x % 8
                    py = 7 - y % 8 if w & 2048 else y % 8
                    ink = t[py * 4 + px // 2] >> ((px & 1) * 4) & 15
                    if ink:
                        color = colors[(w >> 12) * 16 + ink]
                native.append(color)
        self.assertEqual(native, r["pixels"])
        self.assertEqual(colors[0], 0)

    def test_palette_programs_match_the_original_table(self):
        base = ROOT / "build/re/nds"
        colors = (ROOT / "build/generated/nds/nitrofs/PS_BIN/PaletteAnimeColor.bin").read_bytes()
        ported = palette_programs(
            (base / "arm9-decoded.bin").read_bytes(),
            (base / "overlay_04-decoded.bin").read_bytes(),
            colors,
        )

        def timing(program):
            return [(r.mode, r.first, r.count, r.delay, r.frames, r.slot) for r in program]

        original = snes_rom().read_bytes()
        for index, program in enumerate(ported):
            if index == DS_PALETTE_PROGRAM:
                # The Eclipse arena rotates thirteen colors of three rows every other tick.
                self.assertEqual(
                    timing(program),
                    [(0x20, row * 16 + 1, 13, 2, (), slot) for slot, row in enumerate((3, 5, 6))],
                )
            else:
                self.assertEqual(timing(program), timing(field_palette.records(original, index)))


if __name__ == "__main__":
    unittest.main()
