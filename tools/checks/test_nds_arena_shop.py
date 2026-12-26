"""Verify the Arena shop stock and mapped sale catalog against source bytes."""

import json
import struct
import unittest

import toolpath  # noqa: F401
from extract_nds_assets import ROOT
from nds_arena import ARENA_OVERLAY_BASE, ARM9_BASE, shop_data
from nds_runtime_assets import item_discovery_map
from extract_assets import read_rom


class ArenaShopSourceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.arm9 = (ROOT / "build/re/nds/arm9-decoded.bin").read_bytes()
        cls.overlay = (ROOT / "build/re/nds/overlay_13-decoded.bin").read_bytes()
        cls.manifest = json.loads((ROOT / "build/generated/nds/arena-decoding.json").read_text())
        cls.shop = shop_data(cls.arm9, cls.overlay, cls.manifest["script"])

    def test_exact_stock_and_prices(self):
        records = self.shop["records"]
        self.assertEqual([r["packed_id"] for r in records], list(range(0x4014, 0x401C)))
        self.assertEqual([r["price"] for r in records], [100, 200, 200, 200, 200, 400, 400, 500])
        for row in records:
            self.assertEqual(row["flags"], 0)
            start = row["address"] - ARM9_BASE
            self.assertEqual(bytes.fromhex(row["raw_hex"]), self.arm9[start : start + 6])
        self.assertEqual(self.manifest["shop"], self.shop)

    def test_unexpected_stock_is_rejected(self):
        damaged = bytearray(self.overlay)
        start = self.shop["stock_address"] - ARENA_OVERLAY_BASE
        struct.pack_into("<H", damaged, start, 0x4001)
        with self.assertRaisesRegex(ValueError, "Unexpected Arena shop stock"):
            shop_data(self.arm9, damaged, self.manifest["script"])

    def test_sale_mapping_uses_source_flags_and_floor_half(self):
        mapping = item_discovery_map(read_rom())
        prices = self.shop["native_sell_prices"]
        records = {r["native_item"]: r for r in self.shop["native_sell_records"]}
        self.assertEqual(len(prices), 256)
        for item, linear in enumerate(mapping):
            with self.subTest(item=item):
                if item not in records:
                    self.assertEqual(prices[item], 0xFFFF)
                    continue
                row = records[item]
                self.assertEqual(row["guide_item"], linear)
                start = row["address"] - ARM9_BASE
                raw = bytes.fromhex(row["raw_hex"])
                self.assertEqual(raw, self.arm9[start : start + len(raw)])
                expected = 0xFFFF if raw[0] & 4 else int.from_bytes(raw[2:4], "little") // 2
                self.assertEqual(prices[item], expected)
        self.assertEqual(prices[73:75], [0, 0])
        self.assertEqual(prices[242:249], [0xFFFF] * 7)
        self.assertEqual(prices[148:188], [0xFFFF] * 40)


if __name__ == "__main__":
    unittest.main()
