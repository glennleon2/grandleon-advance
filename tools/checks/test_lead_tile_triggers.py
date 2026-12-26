"""The native list of live lead-tile scenes matches the original field programs."""

import re
import unittest

import toolpath  # noqa: F401
import lead_tile_triggers as triggers
from event_audit import ROOT, read_rom

WOODS = 140
WOODS_TRIGGER = (0x0595, 7, 0x27)


class LeadTileTriggers(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.scenes = triggers.scenes(read_rom())

    def test_native_list_is_the_derived_list(self):
        source = (ROOT / "src/event/event_vm.c").read_text(encoding="utf-8")
        body = re.search(r"lead_tile_scenes\[\] = \{([^}]*)\}", source)[1]
        self.assertEqual([int(value) for value in re.findall(r"\d+", body)], sorted(self.scenes))

    def test_cursed_woods_entrance_is_listed(self):
        self.assertIn(WOODS_TRIGGER, self.scenes[WOODS])

    def test_a_scene_that_reuses_the_local_is_rejected(self):
        publisher = bytes((0x22, 0, 6, 7, 0))
        tester = bytes((0x12, 7, 0x27, 0, 5, 0xD8, 0, 0, 0))
        functions = [[0] * 16, [len(publisher)] * 16]
        self.assertEqual(triggers.shared_triggers(functions, publisher + tester), [(5, 7, 0x27)])
        reuse = bytes((0x8C, 6, 7))
        self.assertEqual(triggers.shared_triggers(functions, publisher + tester + reuse), [])


if __name__ == "__main__":
    unittest.main()
