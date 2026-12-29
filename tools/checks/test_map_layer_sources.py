"""Check every imported field grid against its source map and properties."""

import unittest
import toolpath  # noqa: F401
from map_layer_audit import run
from extract_assets import ROOT


class MapLayerSources(unittest.TestCase):
    def test_all_imported_collision_grids_layers_and_screen_masks_match(self):
        report = run(ROOT / "build/map-layer-audit/maps.json")
        self.assertEqual(report["failures"], [])


if __name__ == "__main__":
    unittest.main()
