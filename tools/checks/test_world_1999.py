"""The completed 1999 A.D. overworld and its rooms."""

import re
import unittest
from collections import deque

import toolpath  # noqa: F401
import extract_opening_assets as opening
import script
import visit_rooms
import world_1999 as world
from extract_assets import ROOT, read_rom
from extract_events import movement_boxes

CELLS_W, CELLS_H = world.GRID_W * 2, world.GRID_H * 2
FULL_SHAPES = {1, 30, 31}
IGNORE_PLANE = 1


class World1999(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = bytes(read_rom())
        cls.data = world.load()
        cls.world = world.build(cls.rom)
        cls.cells = opening.world_property_cells(cls.world["grids"], cls.world["property_blocks"])
        cls.rooms, cls.messages = visit_rooms.build()
        cls.boxes = movement_boxes(cls.rom, [room["scene"] for room in cls.rooms])

    def test_original_tiles_and_blocks_are_kept(self):
        selectors = opening.world_descriptor(self.rom, world.ERA)
        original = opening.packet(self.rom, 0x6FF00, selectors[16])
        grids = opening.packet(self.rom, 0x6FF20, selectors[17])
        for block in range(world.BLOCKS):
            if str(block) in self.data["cover_blocks"]:
                self.assertNotIn(block, grids[: world.LAYER])
            else:
                self.assertEqual(
                    self.world["defs"][block * 8 : block * 8 + 8],
                    original[block * 8 : block * 8 + 8],
                )
        changed = {
            block
            for block in range(world.BLOCKS)
            if self.world["defs"][2048 + block * 8 : 2056 + block * 8]
            != original[2048 + block * 8 : 2056 + block * 8]
        }
        shown = set(world.completed_grids(grids, self.data)[world.LAYER :])
        self.assertFalse(changed & shown)
        for tile in self.world["extra_tiles"]:
            self.assertEqual(len(tile), 64)

    def test_every_cell_beyond_the_roads_and_domes_looks_as_drawn(self):
        selectors = opening.world_descriptor(self.rom, world.ERA)
        original = opening.packet(self.rom, 0x6FF00, selectors[16])
        drawn = world.completed_grids(opening.packet(self.rom, 0x6FF20, selectors[17]), self.data)
        for cell in range(world.LAYER, world.LAYER * 2):
            before, after = drawn[cell], self.world["grids"][cell]
            self.assertEqual(
                original[2048 + before * 8 : 2056 + before * 8],
                self.world["defs"][2048 + after * 8 : 2056 + after * 8],
            )

    def reach(self, start):
        seen, queue = {start}, deque([start])
        while queue:
            x, y = queue.popleft()
            for step in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                if (
                    step not in seen
                    and 0 < step[0] < CELLS_W
                    and 0 < step[1] < CELLS_H
                    and self.stands(*step)
                ):
                    seen.add(step)
                    queue.append(step)
        return seen

    def stands(self, x, y):
        """Whether the lead, two cells wide, can stand with its feet on row y - 1."""
        return not (
            self.cells[(y - 1) * CELLS_W + x - 1] & 3 or self.cells[(y - 1) * CELLS_W + x] & 3
        )

    def test_the_epoch_cannot_land_on_a_tree(self):
        """C2:4533 refuses a landing when a cell under the Epoch has a mark; none walls it in."""
        marks = 7
        for left, top, width, height in self.data["trees"]:
            for y in range(top, top + height):
                for x in range(left, left + width):
                    self.assertTrue(self.cells[y * CELLS_W + x] & marks, (x, y))

        left, top, width, height = self.data["trees"][0]
        for y in range(top, top + height):
            for x in range(left, left + width):
                self.assertEqual(self.cells[y * CELLS_W + x], world.DOOR, (x, y))

    def test_every_door_opens_and_joins_its_neighbours_by_road(self):
        doors = {}
        for place in self.data["places"]:
            at = world.door_foot(place)
            for column in (at[0] - 1, at[0]):
                self.assertEqual(
                    self.cells[(at[1] - 1) * CELLS_W + column], world.DOOR, place["name"]
                )
            doors[place["name"]] = at
        west = self.reach(doors["Arris Dome"])
        for name in (
            "Observatory",
            "Truce Cottage",
            "Ashtear Museum",
            "Trann Dome",
            "Fiona's Garden",
            "Porre Dome",
        ):
            self.assertIn(doors[name], west, name)
        middle = self.reach(doors["Energy Works"])
        for name in (
            "Workers' Lodge",
            "Relay Station",
            "Smith's Rest",
            "Medina Dome",
            "Ruins Survey",
        ):
            self.assertIn(doors[name], middle, name)
        self.assertIn(doors["Archive Dome"], self.reach(doors["Choras Dome"]))
        self.assertNotIn(doors["Energy Works"], west)

    def test_no_road_ends_short_of_a_door_or_pier(self):
        up, down, left, right = 1, 2, 4, 8
        ways = {
            13: up | down | right,
            14: 15,
            15: left | right,
            29: up | down | left,
            30: up | down,
            31: down | left | right,
            45: up | left | right,
            46: down | right,
            47: down | left,
            62: up | right,
            63: up | left,
            120: up | down,
            121: left | right,
            122: up | down,
            123: up,
            124: left,
            125: right,
            # The machine domes' road.
            158: up | down,
            159: up | left | right,
            160: up | left,
        }
        cover = self.world["grids"][: world.LAYER]
        steps = {world.door_step(place) for place in self.data["places"]}
        for place in self.data["places"]:
            steps |= set(world.dome_cells(place))
        for cell, block in enumerate(cover):
            x, y = cell % world.GRID_W, cell // world.GRID_W
            for way, back, dx, dy in (
                (up, down, 0, -1),
                (down, up, 0, 1),
                (left, right, -1, 0),
                (right, left, 1, 0),
            ):
                if (
                    ways.get(block, 0) & way
                    and not ways.get(cover[cell + dy * world.GRID_W + dx], 0) & back
                ):
                    beside_dome = (x, y) in steps or (x + dx, y + dy) in steps
                    self.assertTrue(beside_dome, f"road at {x},{y} ends")

    def test_every_door_has_a_road_or_path_under_it(self):
        cover = self.world["grids"][: world.LAYER]
        for place in self.data["places"]:
            x, y = world.door_step(place)
            self.assertIn(cover[y * world.GRID_W + x], world.ROADS, place["name"])

    def test_roads_are_the_original_pieces_but_at_the_machine_domes(self):
        works = {
            world.door_step(place)[0] for place in self.data["places"] if place["dome"] == "works"
        }
        for cell, block in enumerate(self.world["grids"][: world.LAYER]):
            if block in (158, 159, 160):
                self.assertIn(cell % world.GRID_W, works)

    def test_bridge_posts_stand_by_the_water(self):
        near = 3
        for cell, block in enumerate(self.world["grids"][: world.LAYER]):
            if 120 <= block <= 125:
                x, y = cell % world.GRID_W * 2, cell // world.GRID_W * 2
                around = (
                    self.cells[row * CELLS_W + column]
                    for row in range(y - near, y + 2 + near)
                    for column in range(x - near, x + 2 + near)
                )
                self.assertTrue(
                    any(value & world.SEA for value in around), f"post at {x // 2},{y // 2}"
                )

    def test_entrance_records_name_each_room_once(self):
        records = world.entrance_records()
        rooms = [
            int.from_bytes(records[at + 3 : at + 5], "little") for at in range(0, len(records), 7)
        ]
        self.assertEqual([room & 511 for room in rooms], list(range(1, len(self.rooms) + 1)))
        for era in range(world.ERA):
            packet = opening.packet(self.rom, 0x6FFC0, opening.world_descriptor(self.rom, era)[21])
            for record in range(packet[0]):
                self.assertFalse(
                    int.from_bytes(packet[4 + record * 7 : 6 + record * 7], "little")
                    & world.ENTRANCE_ROOM
                )
        header = (ROOT / "src/field/visit_rooms.h").read_text()
        self.assertIn(f"CT_VISIT_ROOM_RECORD = 0x{world.ENTRANCE_ROOM:04X}", header)
        self.assertIn(f"CT_VISIT_ROOM_FIRST_NAME = {world.FIRST_NAME}", header)
        names = re.search(
            r"CT_LOCATION_NAMES = (\d+)", (ROOT / "src/world/world_labels.h").read_text()
        )
        self.assertEqual(int(names[1]), world.FIRST_NAME + len(self.rooms))

    def floor(self, room):
        width, height, shape, plane, flags, _ = opening.maps.scene_props(self.rom, room["scene"])
        x0, x1, y0, y1 = self.boxes[room["scene"]]
        return {
            (x, y)
            for y in range(max(0, y0), min(height, y1 + 1))
            for x in range(max(0, x0), min(width, x1 + 1))
            if shape[y * width + x] not in FULL_SHAPES
            and (plane[y * width + x] or flags[y * width + x] & IGNORE_PLANE)
        }

    @staticmethod
    def body(item):
        """The tiles a person fills: the feet rest on the edge of two rows (C0:9954)."""
        x, y = item["at"]
        return {(x, y), (x, y + 1)}

    @staticmethod
    def speaking_places(item):
        if "counter" in item:
            x, y = item["counter"]
            return {(x, y), (x + 1, y), (x - 1, y), (x, y + 1)}
        x, y = item["at"]
        return {(x, y + 2), (x, y - 1), (x - 1, y), (x + 1, y), (x - 1, y + 1), (x + 1, y + 1)}

    def test_everyone_stands_on_the_floor_and_can_be_reached(self):
        for room in self.rooms:
            floor = self.floor(room)
            people = set().union(*map(self.body, room["objects"]))
            self.assertEqual(len(people), 2 * len(room["objects"]), room["place"])
            start = tuple(room["arrival"])
            with self.subTest(place=room["place"]):
                self.assertIn(start, floor)
                seen, queue = {start}, deque([start])
                while queue:
                    x, y = queue.popleft()
                    for step in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                        if step in floor and step not in seen and step not in people:
                            seen.add(step)
                            queue.append(step)
                exit_x, exit_y, exit_width = room["exit"]
                self.assertTrue(
                    any((x, exit_y - 1) in seen for x in range(exit_x, exit_x + exit_width))
                )
                for item in room["objects"]:
                    with self.subTest(person=item["at"]):
                        self.assertTrue(self.speaking_places(item) & seen)

    def test_rooms_are_complete_programs_without_chests(self):
        for room in self.rooms:
            body, functions = room["program"].body, room["program"].functions
            self.assertFalse(opening.scene_treasures(self.rom, room["scene"]))
            self.assertTrue(all(len(entry) == visit_rooms.FUNCTIONS for entry in functions))
            starts, at = set(), 0
            while at < len(body):
                starts.add(at)
                at += script.op_len(bytes(body), at)
            self.assertEqual(at, len(body))
            self.assertTrue(all(pointer in starts for entry in functions for pointer in entry))

    def test_tones_are_slight_and_small_domes_are_lit_white(self):
        small = {place["name"] for place in self.data["places"] if place["dome"] == "small"}
        for room in self.rooms:
            limit = 8 if room["place"] in small else 3
            self.assertEqual(len(room["tone"]), 3)
            self.assertTrue(
                all(abs(channel - 16) <= limit for channel in room["tone"]), room["place"]
            )
            if room["place"] in small:
                red, green, blue = room["tone"]
                self.assertTrue(16 < red <= green < blue, room["place"])

    def test_dialogue_is_plain_and_its_table_is_unused(self):
        for message in self.messages:
            self.assertRegex(message, r"^[ -~\n\f]+$")
        self.assertGreater(visit_rooms.TEXT_TABLE, 0x3F0000)
        self.assertEqual(len(visit_rooms.text_records()), len(self.messages))


if __name__ == "__main__":
    unittest.main()
