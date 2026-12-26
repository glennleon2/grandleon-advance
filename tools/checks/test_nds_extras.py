import json
import struct
import unittest
import toolpath  # noqa: F401
from extract_nds_assets import ROOT
from nds_extras import extract_extras


class ExtrasTests(unittest.TestCase):
    def test_music_catalog_matches_native_title_and_play_tables(self):
        data = extract_extras()["music_box"]
        titles = json.loads((ROOT / "build/generated/nds/messages/bgm.json").read_text())
        native = (ROOT / "build/re/nds/arm9-decoded.bin").read_bytes()
        ids = struct.unpack_from("<70i", native, 0x558D4)
        self.assertEqual(ids[-1], -1)
        self.assertEqual([r["native_ds_bgm_id"] for r in data["tracks"]], list(ids[:-1]))
        self.assertEqual(
            [r["title"] for r in data["tracks"]], [r["text"].strip() for r in titles["rows"]]
        )
        self.assertEqual(sum(r["gba_song"] >= 0 for r in data["tracks"]), 69)
        self.assertEqual(len({r["gba_song"] for r in data["tracks"]}), len(data["tracks"]))
        self.assertTrue(
            all(
                r["gba_song"] == r["native_ds_bgm_id"] or r["gba_song"] == -1
                for r in data["tracks"]
            )
        )

    def test_menu_access_does_not_expose_title_viewers_in_settings(self):
        data = extract_extras()
        self.assertTrue(data["title_menu"]["requires_saved_file"])
        self.assertTrue(data["title_menu"]["save_selection"])
        self.assertEqual(data["in_game_menu"], ["Bestiary"])
        self.assertEqual(data["settings_shortcuts"], [])
        self.assertEqual(data["omitted_by_design"], ["Art Gallery"])
        self.assertEqual(
            data["native_visible_sections"],
            [
                "Theater",
                "Music Box",
                "Dojo",
                "Bestiary",
                "Item Encyclopedia",
                "Ending Log",
                "Treasure Atlas",
            ],
        )


if __name__ == "__main__":
    unittest.main()
