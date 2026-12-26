"""Source and boundary checks for DS extraction; does not launch the game."""

from __future__ import annotations

import json
import struct
import unittest

import toolpath  # noqa: F401
from roms import nds_rom
from extract_nds_assets import ROOT, NdsRom, MessageDecoder, sha256
from nds_dungeons import script_header
from nds_program import ARM9_DECODED_SHA256, decompress_blz


class NdsAssetsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = NdsRom(nds_rom())
        cls.out = ROOT / "build/generated/nds"
        cls.re = ROOT / "build/re/nds"
        cls.decoder = MessageDecoder(cls.rom.read("msg/big/msgcmn.fnt"))

    def load(self, name):
        return json.loads((self.out / name).read_text(encoding="utf-8"))

    def test_complete_filesystem_roundtrip(self):
        rows = self.load("filesystem.json")
        self.assertEqual(len(rows), 10381)
        self.assertEqual(len(self.rom.fat), 10400)
        self.assertEqual(len({r["id"] for r in rows}), len(rows))
        for row in rows:
            payload = self.out.joinpath("nitrofs", *row["path"].split("/")).read_bytes()
            self.assertEqual(len(payload), row["size"], row["path"])
            self.assertEqual(sha256(payload), row["sha256"], row["path"])
            self.assertEqual(payload, self.rom.read(row["path"]), row["path"])

    def test_all_english_text_pointers(self):
        manifest = self.load("manifest.json")
        self.assertEqual(len(manifest["message_tables"]), 69)
        for name, count in manifest["message_tables"].items():
            source = f"msg/big/{name}.msg"
            parsed = self.decoder.parse(self.rom.read(source), self.rom.provenance(source))
            self.assertEqual(parsed, self.load(f"messages/{name}.json"))
            self.assertEqual(len(parsed["rows"]), count)
        self.assertEqual(self.load("messages/zukan.json")["rows"][0]["text"], "Bestiary")
        self.assertEqual(self.load("messages/extra.json")["rows"][14]["text"], "Item Encyclopedia")

    def test_reject_bad_message_pointer_and_size(self):
        source = self.rom.provenance("msg/big/zukan.msg")
        good = self.rom.read(source["path"])
        bad = bytearray(good)
        struct.pack_into("<I", bad, 20, len(good) + 1)
        with self.assertRaises(ValueError):
            self.decoder.parse(bad, source)
        with self.assertRaises(ValueError):
            self.decoder.parse(good[:-1], source)

    def test_program_decompression_identity(self):
        programs, payloads = self.rom.programs()
        for row in programs:
            if row["path"] == "arm7.bin":
                continue
            decoded, metadata = decompress_blz(payloads[row["path"]])
            saved = (self.re / row["path"].replace(".bin", "-decoded.bin")).read_bytes()
            self.assertEqual(decoded, saved)
            self.assertEqual(sha256(decoded), metadata["output_sha256"])
            if row["kind"] == "overlay":
                self.assertEqual(len(decoded), row["ram_size"])
            else:
                self.assertEqual(sha256(decoded), ARM9_DECODED_SHA256)
        with self.assertRaises(ValueError):
            decompress_blz(payloads["arm9.bin"][:-1])

    def test_enemy_records_and_boss_forms(self):
        entries = self.load("enemies.json")["entries"]
        self.assertEqual(len(entries), 333)
        self.assertEqual(entries[12]["stats"]["hp"], 13)
        self.assertEqual(entries[146]["stats"]["hp"], 76)
        self.assertEqual(entries[252]["stats"]["hp"], 20000)
        self.assertEqual(entries[296]["name"], "Dream Devourer")
        self.assertEqual(entries[296]["stats"]["hp"], 32000)
        self.assertEqual(entries[263]["rewards"]["xp"], 10000)
        self.assertEqual(len(self.load("ds-enemies.json")["entries"]), 40)

    def test_bestiary_primary_bindings(self):
        bestiary = self.load("bestiary.json")
        self.assertEqual((bestiary["ordinary_count"], bestiary["boss_count"]), (158, 88))
        rows = {r["text_index"]: r for r in bestiary["entries"]}
        self.assertEqual(len(rows), 246)
        self.assertEqual(rows[0]["enemy_id"], 146)
        self.assertEqual(rows[161]["enemy_id"], 173)  # Tank head differs from body ID.
        self.assertEqual(rows[238]["enemy_id"], 290)
        self.assertEqual(rows[239]["enemy_id"], 291)
        self.assertEqual(rows[247]["enemy_id"], 296)

    def test_expanded_script_headers(self):
        dungeon = self.load("dungeons.json")
        self.assertEqual(len(dungeon["maps"]), 137)
        self.assertEqual(len(dungeon["scripts"]), 157)
        self.assertEqual(len(dungeon["ds_enemy_ai"]), 40)
        for row in dungeon["scripts"]:
            raw = self.rom.read(row["source"]["path"])
            self.assertEqual(script_header(raw), row["header"])
        with self.assertRaises(ValueError):
            script_header(bytes([2, 0, 0]))

    def test_runtime_enemy_resources(self):
        from nds_runtime_assets import unpack_lz10, sprite_preview

        catalog = self.load("runtime-assets.json")
        self.assertEqual(len(catalog["enemies"]), 40)
        for row in catalog["enemies"]:
            resources = []
            for source in [row["ai_source"], *row["sprite_sources"]]:
                payload = self.rom.read(source["path"])
                self.assertEqual(sha256(payload), source["sha256"])
                resources.append(payload)
            graphic, cell, _, palette = map(unpack_lz10, resources[1:])
            preview = sprite_preview(graphic, cell, palette)
            self.assertTrue(all(pixel < 16 for pixel in preview["pixels"]))

    def test_runtime_item_discovery_rejects_blank_original_slots(self):
        from nds_runtime_assets import (
            ARENA_EQUIPMENT_FIRST,
            ARENA_EQUIPMENT_GUIDE,
            item_discovery_map,
            registered_items,
        )
        from extract_assets import read_rom
        import text

        original = read_rom()
        names = text.item_names(original)
        mapping = item_discovery_map(original)
        registered = registered_items(original)
        self.assertEqual(registered, self.load("runtime-assets.json")["item_discovery_map"])
        # Gear the DS adds has its own guide entries under native IDs the original left unused.
        self.assertEqual(registered[0xBC], 100)
        self.assertEqual(
            len(set(registered) - {0xFFFF}), sum(index != 0xFFFF for index in registered)
        )
        prizes = range(ARENA_EQUIPMENT_FIRST, ARENA_EQUIPMENT_FIRST + len(ARENA_EQUIPMENT_GUIDE))
        self.assertEqual(tuple(mapping[item] for item in prizes), tuple(ARENA_EQUIPMENT_GUIDE))
        for item, name in enumerate(names[:256]):
            if not name.strip() and item not in prizes:
                self.assertEqual(mapping[item], 0xFFFF, item)
        self.assertTrue(
            all(
                index == 0xFFFF
                for item, index in enumerate(mapping)
                if item >= 232 and item not in prizes
            )
        )


if __name__ == "__main__":
    unittest.main()
