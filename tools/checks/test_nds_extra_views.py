"""Source geometry and native bitmap boundary checks for Extras viewers."""

import json
import unittest
import zlib
from PIL import Image
import toolpath  # noqa: F401
from extract_nds_assets import ROOT
import extras_text
from nds_extra_views import (
    PICTURE_COLOURS,
    PICTURE_HEIGHT,
    PICTURE_WIDTH,
    better_chests,
    convert_picture,
    port_point,
)
from nds_extra_views import (
    ncg_image,
    convert_bitmap,
    atlas_records,
    atlas_point_label,
    atlas_place_names,
)
from nds_runtime_assets import unpack_lz10


class ExtraViewsTests(unittest.TestCase):
    def test_source_ncg_geometry_and_rejection(self):
        path = ROOT / "build/generated/nds/nitrofs/menu/Extra/illust"
        graphic = (path / "000_ncg.bin").read_bytes()
        palette = (path / "000_ncl.bin").read_bytes()
        image = ncg_image(graphic, palette, 256)
        self.assertEqual(image.size, (256, 192))
        self.assertEqual(image.getpixel((0, 0)), (0, 0, 0))
        self.assertEqual(image.getpixel((75, 0)), (255, 255, 255))
        with self.assertRaises(ValueError):
            ncg_image(graphic, palette, 255)
        with self.assertRaises(ValueError):
            ncg_image(unpack_lz10(graphic)[:-1], palette, 256)
        with self.assertRaises(ValueError):
            ncg_image(graphic, palette[:-2], 256)

    def test_native_bitmap_roundtrip_with_odd_width(self):
        image = Image.new("RGB", (7, 5), "white")
        image.putpixel((3, 2), (200, 0, 0))
        bitmap = convert_bitmap(image, 7, 5)
        data = bitmap["data"]
        self.assertEqual(int.from_bytes(data[:4], "little"), len(data) - 4)
        self.assertEqual(data[4], 0x60)
        raw = zlib.decompress(data[8:], wbits=-15)
        self.assertEqual(len(raw), 4 * 5)
        self.assertEqual(len(bitmap["palette"]), 16)
        self.assertEqual(bitmap["width"], 7)
        self.assertTrue(all(raw[y * 4 + 3] < 16 for y in range(5)))

    def test_dojo_screenshot_geometry_uses_source_tilemap(self):
        path = ROOT / "build/generated/nds/nitrofs/menu/Extra/skill"
        screen = (path / "bg_pct_skill_nsc.bin").read_bytes()
        self.assertEqual(screen[12 + 4 * 64 + 2 * 2 : 12 + 4 * 64 + 3 * 2], b"\x01\0")
        self.assertEqual(screen[12 + 19 * 64 + 18 * 2 : 12 + 19 * 64 + 19 * 2], b"\x1f\x01")
        image = ncg_image(
            (path / "000_000_ncg.bin").read_bytes(), (path / "000_000_ncl.bin").read_bytes(), 144
        )
        self.assertEqual(image.size, (144, 128))

    def test_atlas_reachable_graph_and_source_treasure_labels(self):
        overlay = (ROOT / "build/re/nds/overlay_09-decoded.bin").read_bytes()
        rows = atlas_records(overlay)
        self.assertEqual(sum(r["visible"] for r in rows), 492)
        self.assertEqual(sum(r["visible"] and r["geometry"]["kind"] == 1 for r in rows), 482)
        self.assertFalse(rows[440]["visible"])
        labels = atlas_place_names(overlay, rows)
        self.assertEqual(labels[79], 72)  # Reptite Lair, not a scene tileset ID.
        self.assertEqual(labels[91], 64)  # Mystic Mountains native area root.
        self.assertEqual(labels[1], 17)  # Heckran Cave.
        self.assertTrue(
            all(
                r["geometry"]["index"] in labels
                for r in rows
                if r["visible"] and r["geometry"]["kind"] == 1
            )
        )
        self.assertEqual(rows[1]["geometry"]["width"], 384)
        legacy = json.loads((ROOT / "build/generated/nds/messages/ex_item.json").read_text())[
            "rows"
        ]
        items = json.loads((ROOT / "build/generated/nds/messages/item.json").read_text())["rows"]
        self.assertEqual(atlas_point_label(1, rows[1]["points"][0], legacy, items), "Ether")
        self.assertIn("Magic Scarf", atlas_point_label(3, rows[3]["points"][0], legacy, items))
        self.assertEqual(
            atlas_point_label(400, dict(source_kind=1, source_index=0x4021), legacy, items),
            "2 of Each Capsule",
        )
        self.assertEqual(
            atlas_point_label(1, dict(source_kind=3, source_index=500), legacy, items), "5000 G"
        )

    def test_atlas_points_hold_what_the_port_gives(self):
        chests = better_chests()
        self.assertEqual(
            port_point(546, dict(source_kind=1, source_index=0, x=264, y=72), chests)[
                "source_index"
            ],
            0x4007,
        )
        gold = port_point(546, dict(source_kind=1, source_index=0, x=328, y=72), chests)
        self.assertEqual(atlas_point_label(0, gold, [], []), "10000 G")
        food = dict(source_kind=2, source_index=0x4020, x=0, y=0)
        self.assertEqual(port_point(1, food, {})["source_index"], 0x4009)
        plain = dict(source_kind=1, source_index=5, x=0, y=0)
        self.assertEqual(port_point(1, plain, chests), plain)

    def test_dojo_picture_keeps_its_own_size(self):
        image = Image.new("RGB", (144, 128), "black")
        image.putpixel((20, 20), (255, 0, 0))
        picture = convert_picture(image)
        raw = zlib.decompress(picture["data"][8:], wbits=-15)
        self.assertEqual(len(raw), PICTURE_WIDTH * PICTURE_HEIGHT)
        self.assertEqual(len(picture["palette"]), PICTURE_COLOURS)
        self.assertNotIn(0, raw)

    def test_guide_text_letters(self):
        text = extras_text.guide_text("<BYTE_C5><GLYPH_B8>, 2 <GLYPH_72> Fire <GLYPH_53>")
        self.assertEqual(text, "\x14, 2 x Fire \x02 ")
        self.assertEqual(extras_text.width("\x14, 2"), 9)
        with self.assertRaises(ValueError):
            extras_text.guide_text("<GLYPH_01>")
        self.assertEqual(
            extras_text.wrap("one two three", 7, " ", "  "), [" one", "  two", "  three"]
        )


if __name__ == "__main__":
    unittest.main()
