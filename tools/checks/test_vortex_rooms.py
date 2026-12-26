"""The shortened ways into the three Dimensional Vortexes."""

import json
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import toolpath  # noqa: F401
import vortex_rooms
from dream_field_assets import Sources

NEW_ROOMS = {"present": {597}, "future": {598, 599}, "antiquity": {596}}
STOPS = 3


def scene_changes(data, chain):
    """Every scene change in a script that the rolled chain's test guards."""
    test = bytes((vortex_rooms.TEST_SERVICE, vortex_rooms.CHAIN_SERVICE, 1 << chain, 0))
    found, position = [], data.find(test)
    while position >= 0:
        if data[position + 5] == vortex_rooms.CHANGE_SCENE:
            found.append(
                int.from_bytes(data[position + 6 :][:2], "little") & vortex_rooms.SCENE_MASK
            )
        position = data.find(test, position + 1)
    return found


class VortexRooms(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        root = Sources().root
        cls.scenes = {
            row["scene_id"]: row
            for row in json.loads((root / "scene-decoding.json").read_text())["scenes"]
        }
        cls.decoded = {
            row["script_id"]: row
            for row in json.loads((root / "event-decoding.json").read_text())["scripts"]
        }
        cls.source = staticmethod(lambda path: (root / "nitrofs" / path).read_bytes())
        cls.scripts = vortex_rooms.edited(cls.source, cls.decoded, cls.scenes)

    def test_every_chain_crosses_three_rooms_to_the_refuge(self):
        for name, route in vortex_rooms.routes():
            for chain in range(vortex_rooms.CHAINS):
                room, crossed = route["entrance"], []
                while room != route["refuge"]:
                    [room] = scene_changes(self.scripts[660 if room == 637 else room], chain)
                    crossed.append(room)
                    self.assertLessEqual(len(crossed), STOPS + 1)
                self.assertEqual(crossed[:-1], route["chains"][chain])
                self.assertEqual(len(crossed), STOPS + 1)

    def test_every_chain_shows_the_new_rooms(self):
        for name, route in vortex_rooms.routes():
            for chain in route["chains"]:
                self.assertLessEqual(NEW_ROOMS[name], set(chain))
                self.assertEqual(len(set(chain)), STOPS)

    def test_no_source_room_is_lost(self):
        for name, route in vortex_rooms.routes():
            original = set()
            for scene in self.scripts:
                data = self.source(self.scenes[scene]["script_source"]["path"])
                for chain in range(vortex_rooms.CHAINS):
                    original |= (
                        set(scene_changes(data, chain)) if scene == route["entrance"] else set()
                    )
            self.assertLessEqual(original, set(sum(route["chains"], [])))

    def test_the_refuge_is_remembered_and_offered(self):
        for bit, (_, route) in enumerate(vortex_rooms.routes()):
            service = vortex_rooms.REFUGE_SERVICE
            self.assertIn(bytes((0x45, bit, service)), self.scripts[route["refuge"]])
            self.assertIn(
                bytes((vortex_rooms.TEST_SERVICE, service, 1 << bit, 6)),
                self.scripts[route["entrance"]],
            )

    def test_the_roll_keeps_its_place_in_the_script_budget(self):
        for _, route in vortex_rooms.routes():
            source = self.source(self.scenes[route["entrance"]]["script_source"]["path"])
            edited = self.scripts[route["entrance"]]
            start = 1 + int.from_bytes(source[1:3], "little")
            self.assertEqual(1 + int.from_bytes(edited[1:3], "little"), start)
            roll = source.index(bytes((0xFC, 0x31)), start)
            self.assertEqual(edited[start:roll], source[start:roll])

    def test_leaving_the_mouth_lets_every_group_return(self):
        for _, route in vortex_rooms.routes():
            reset = b"".join(
                bytes((0x3A, 0, vortex_rooms.ENCOUNTER_SERVICE + index))
                for index in range(vortex_rooms.ENCOUNTER_BYTES)
            )
            self.assertEqual(self.scripts[route["entrance"]].count(reset), 1)

    def test_rumours_have_one_size(self):
        code = vortex_rooms.gaspar_rumours()
        self.assertEqual(len(code), 3 * vortex_rooms.RUMOUR_BYTES)

    def test_fights_fit_their_saved_bits(self):
        rows = vortex_rooms.encounters(self.source, self.decoded, self.scenes)
        self.assertEqual(len({row[:3] for row in rows}), len(rows))
        self.assertEqual({row[0] for row in rows}, set(vortex_rooms.ENCOUNTER_SCENES))


if __name__ == "__main__":
    unittest.main()
