"""The items the original never gives out: their shops, drops and texts."""

import unittest

import toolpath  # noqa: F401
from extract_assets import read_rom
import restored_items
import visit_rooms

LUCCA = 2


class RestoredItems(unittest.TestCase):
    def test_every_item_has_one_source(self):
        config = restored_items.restored()
        sold = [item for stock in config["shops"].values() for item in stock]
        given = [*sold, *config["drops"].values(), *config["exhibits"].values()]
        self.assertEqual(sorted(given), sorted(config["items"]))

    def test_an_exhibit_opens_for_its_maker_and_gives_its_item(self):
        rooms = {room["place"]: room for room in visit_rooms.build()[0]}
        for place, item in restored_items.restored()["exhibits"].items():
            opening = [
                action
                for thing in rooms[place]["objects"]
                for action in thing.get("actions", ())
                if int(item, 16) in action["reward"]
            ]
            self.assertEqual([action["party"] for action in opening], [LUCCA])

    def test_only_a_restored_weapon_changes_its_record(self):
        bank = bytes(range(256)) * 256
        changed = {
            k for k, (a, b) in enumerate(zip(bank, restored_items.rebalanced(bank))) if a != b
        }
        magnum = restored_items.WEAPONS + 0x22 * restored_items.WEAPON_BYTES
        self.assertEqual(changed, {magnum, magnum + restored_items.CRITICAL})

    def test_only_a_restored_weapon_changes_its_hit_effect(self):
        bank = read_rom()[0x0D0000:0x0E0000]
        changed = restored_items.with_hit_effects(bank)
        row = 5 * restored_items.HIT_EFFECT_ROWS
        saber = restored_items.HIT_EFFECTS + 0x07 * row
        self.assertEqual(changed[:saber], bank[:saber])
        self.assertEqual(changed[saber + row :], bank[saber + row :])
        self.assertEqual(changed[saber : saber + row], bytes.fromhex("262A2C0126") * 3)

    def test_stock_keeps_its_order(self):
        self.assertEqual(restored_items.shop_stock(6, [0x61, 0x7F, 0xBD]), [0x07, 0x61, 0x7F, 0xBD])
        self.assertEqual(restored_items.shop_stock(5, [0xBD]), [0xBD])

    def test_guide_names_the_sources(self):
        rows = restored_items.guide_rows([dict(packed_id=0x3024, name=dict(text="Accessory"))])
        self.assertEqual(rows[0]["name"]["text"], "Relic")
        self.assertIn("Giga Gaia", rows[0]["acquisition"]["text"])
        self.assertEqual(restored_items.guide_drops(), {0xD1: 0x3024, 0xA0: 0x3025})


if __name__ == "__main__":
    unittest.main()
