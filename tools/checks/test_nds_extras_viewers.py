"""Check native viewer source joins and complete catalog preservation."""

import json
import re
from pathlib import Path
import tempfile
import unittest
import toolpath  # noqa: F401
from extract_nds_assets import ROOT
import extras_text
import restored_items
import sanctum_quests
import visit_guide
from extract_assets import read_rom
from extras_viewer_assets import GUIDE, QUESTS, generate


class ExtrasViewerTests(unittest.TestCase):
    def test_source_joined_viewer_catalogs_and_flag_domains(self):
        with tempfile.TemporaryDirectory() as temporary:
            counts = generate(Path(temporary) / "viewers.c")
        self.assertEqual(counts, dict(enemies=247, items=264, endings=13))
        root = ROOT / "build/generated/nds"
        catalog = json.loads((root / "extras-viewer-catalog.json").read_text(encoding="utf-8"))[
            "groups"
        ]
        bestiary = json.loads((root / "bestiary.json").read_text(encoding="utf-8"))["entries"]
        self.assertEqual(
            [r["discovery_index"] for r in catalog["enemies"] if r["discovery_index"] < 380],
            [r["enemy_id"] for r in bestiary],
        )
        self.assertTrue(all(r["discovery_index"] < 384 for r in catalog["enemies"]))
        self.assertTrue(all(r["discovery_index"] < 347 for r in catalog["items"]))
        self.assertEqual([r["discovery_index"] for r in catalog["endings"]], list(range(13)))
        self.assertEqual(catalog["endings"][12]["name"], "Dream's Epilogue")
        added = next(r for r in catalog["enemies"] if r["discovery_index"] == 296)
        self.assertIn("HP\t32000", added["details"])
        self.assertIn("Time's Eclipse", added["details"].replace("\n", " "))

    def catalog(self):
        with tempfile.TemporaryDirectory() as temporary:
            generate(Path(temporary) / "viewers.c")
        return json.loads(
            (ROOT / "build/generated/nds/extras-viewer-catalog.json").read_text(encoding="utf-8")
        )["groups"]

    def test_every_line_fits_its_column_and_holds_known_letters(self):
        known = re.compile("[ -~\xe9\x01-\x07\x0e-\x11\x13-\x1a\t]*")
        for group, rows in self.catalog().items():
            column = extras_text.COLUMN if group == "enemies" else extras_text.WIDE
            for row in rows:
                self.assertLessEqual(extras_text.width(row["name"]), 31, row["name"])
                self.assertNotRegex(row["name"], r"<|[\x01-\x07]")
                for line in re.split("[\n\f]", row["details"]):
                    self.assertTrue(known.fullmatch(line), line)
                    # Only an enemy's item, a mint line without a value, may pass the column.
                    limit = (
                        extras_text.ENEMY_ITEM
                        if group == "enemies"
                        and line.startswith(extras_text.GAIN)
                        and "\t" not in line
                        else column
                    )
                    self.assertLessEqual(extras_text.width(line), limit, line)
                self.assertNotRegex(
                    row["details"].replace("? ? ?", "").replace("???", ""), r" \?|\?\w"
                )

    def test_enemies_of_one_name_say_which_they_are(self):
        names = [row["name"] for row in self.catalog()["enemies"]]
        self.assertEqual(sorted(names), sorted(set(names)))
        self.assertLessEqual(
            {"Lavos (Ocean Palace)", "Lavos (Phase 1)", "Lavos (Phase 2)"}, set(names)
        )

    def test_an_enemy_without_an_item_shows_grey_dashes(self):
        lines = [
            line for row in self.catalog()["enemies"] for line in re.split("[\n\f]", row["details"])
        ]
        self.assertNotIn(" None", lines)
        self.assertNotIn(extras_text.GAIN + " None", lines)
        self.assertIn(extras_text.MUTED + " --", lines)

    def test_item_guide_follows_the_ports_shops_chests_and_events(self):
        guide = json.loads(GUIDE.read_text(encoding="utf-8"))
        quests = json.loads(QUESTS.read_text(encoding="utf-8"))
        self.assertEqual(set(guide["omitted"]), set(quests["food_replacements"]))
        rows = {r["name"]: r for r in self.catalog()["items"]}
        self.assertFalse({"", "Dummy"} & set(rows))
        source = json.loads((ROOT / "build/generated/nds/items.json").read_text(encoding="utf-8"))[
            "entries"
        ]
        names = {f"{r['packed_id']:04X}": extras_text.label(r["name"]["text"]) for r in source}
        for packed in guide["omitted"]:
            self.assertNotIn(names[packed], rows)

        def found(packed):
            return rows[names[packed]]["details"].split("\f")[1]

        for packed in quests["food_replacements"].values():
            self.assertRegex(found(packed), "Event|Found", names[packed])
        for name in ("Pico Magnum", "Graedus"):
            self.assertIn(name, rows)

    def test_everything_in_1999_is_listed(self):
        """What the 1999 A.D. rooms sell, hold and give, and whom one meets there."""
        catalog = self.catalog()
        enemies = {row["discovery_index"]: row["details"] for row in catalog["enemies"]}
        met = visit_guide.encounters()
        self.assertEqual(set(met), {29, 76, 81, 105, 106, 380})
        for enemy, places in met.items():
            shown = enemies[enemy].replace("\n ", "").replace("  ", " ")
            self.assertIn(visit_guide.ERA, shown)
            for place in places:
                self.assertIn(place.replace(" ", ""), shown.replace(" ", ""))
        names = {
            row["packed_id"]: extras_text.label(row["name"]["text"])
            for row in json.loads(
                (ROOT / "build/generated/nds/items.json").read_text(encoding="utf-8")
            )["entries"]
        }
        restored = restored_items.restored()["items"].values()
        names |= {int(row["packed"], 16): row["name"] for row in restored if "name" in row}
        items = {row["name"]: row["details"].split("\f")[1] for row in catalog["items"]}
        for item, sources in visit_guide.item_sources(read_rom()).items():
            page = items[names[sanctum_quests.packed_item(item)]]
            for places in sources.values():
                self.assertIn(places[0], page.replace("\n  ", " "))
        self.assertIn("Tree Frog", items["2 Fangs"])

    def test_generated_rom_catalog_is_byte_reproducible(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "viewers.c"
            generate(path)
            first = path.read_bytes()
            generate(path)
            self.assertEqual(path.read_bytes(), first)
            self.assertIn(b"ct_extras_enemy_alias_offsets[382]", first)
            self.assertNotIn(b"\r", first)


if __name__ == "__main__":
    unittest.main()
