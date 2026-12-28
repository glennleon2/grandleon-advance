"""Connected visit rooms keep local dome coordinates and existing portrait keys."""

import copy
import unittest
from unittest import mock

import toolpath  # noqa: F401
import visit_maps
import visit_rooms
import world_1999


class VisitRoomPrograms(unittest.TestCase):
    def test_dome_doorways_resolve_both_ends_without_changing_source_data(self):
        rooms = [
            {
                "place": "Dome",
                "exit": [3, 12, 2],
                "arrival": [4, 11],
                "objects": [],
                "screens": [],
                "exits": [{"at": [2, 4, 1, 1], "to": "Annex", "arrival": [35, 45]}],
            },
            {
                "place": "Annex",
                "scene": 3,
                "area": [0, 40, 16, 14],
                "exits": [{"at": [5, 45, 1, 1], "to": "Dome", "arrival": [4, 9]}],
            },
        ]
        unchanged = copy.deepcopy(rooms)
        interiors = {"Dome": {"at": [10, 20], "size": [12, 14], "lifts": {}}}
        with mock.patch.object(
            visit_maps, "interiors", side_effect=lambda: copy.deepcopy(interiors)
        ):
            first = visit_rooms.with_maps(rooms)
            second = visit_rooms.with_maps(rooms)
        self.assertEqual(rooms, unchanged)
        self.assertEqual(first, second)
        self.assertEqual(first[0]["exits"][0]["at"], [12, 24, 1, 1])
        self.assertEqual(first[0]["exits"][0]["arrival"], [35, 45])
        self.assertEqual(first[1]["exits"][0]["arrival"], [14, 29])

    def test_existing_conversations_keep_their_portrait_message_indices(self):
        rooms, messages = visit_rooms.build()
        baseline = []
        for room in rooms[: len(world_1999.load()["places"])]:
            original = copy.deepcopy(room)
            original.pop("encounter", None)
            for item in original["objects"]:
                item.pop("actions", None)
            visit_rooms.assemble(original, baseline)
        self.assertEqual(messages[: len(baseline)], baseline)
        self.assertGreater(len(messages), len(baseline))
        self.assertTrue(messages[0x0B].startswith("You slept"))
        self.assertTrue(messages[0x23].startswith("The hum of the pipes"))


if __name__ == "__main__":
    unittest.main()
