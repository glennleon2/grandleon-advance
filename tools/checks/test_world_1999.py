"""The completed 1999 A.D. overworld and its rooms."""

import json
import re
import unittest
from collections import deque
from unittest import mock

import toolpath  # noqa: F401
import extract_opening_assets as opening
import script
import visit_maps
import visit_rooms
import visit_sprite_assets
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
        cls.hubs = cls.rooms[: len(cls.data["places"])]
        cls.maps = visit_maps.image(cls.rom)
        cls.boxes = movement_boxes(cls.maps, [room["scene"] for room in cls.rooms])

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
        for tile in self.world["extra_tiles"]:
            self.assertEqual(len(tile), 64)

    def test_every_cell_beyond_the_roads_and_domes_looks_as_drawn(self):
        selectors = opening.world_descriptor(self.rom, world.ERA)
        original = opening.packet(self.rom, 0x6FF00, selectors[16])
        drawn = world.completed_grids(opening.packet(self.rom, 0x6FF20, selectors[17]), self.data)
        tiles = world.tile_pixels(self.rom, self.data)
        built = world.Blocks(self.world["defs"], tiles)
        kept = world.Blocks(self.world["defs"][: world.BLOCKS * 8] + original[2048:], tiles)
        for cell in range(world.LAYER):
            cover, ground = drawn[cell], world.LAYER + cell
            self.assertEqual(self.world["grids"][cell], cover)
            self.assertEqual(
                kept.seen(cover, drawn[ground]), built.seen(cover, self.world["grids"][ground])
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
        """C2:4533 refuses a landing when a cell under the Epoch has a mark or a wall."""
        marks = 7
        for left, top, width, height in self.data["trees"]:
            for y in range(top, top + height):
                for x in range(left, left + width):
                    self.assertTrue(self.cells[y * CELLS_W + x] & marks, (x, y))

    def test_the_party_is_never_inside_a_mountain_or_a_forest(self):
        blocks = world.Blocks(self.world["defs"], world.tile_pixels(self.rom, self.data))
        hidden = world.HiddenGround(self.world["grids"], blocks)
        for y in range(1, world.GRID_H * 2):
            for x in range(1, CELLS_W):
                above = self.cells[(y - 1) * CELLS_W + x - 1] | self.cells[(y - 1) * CELLS_W + x]
                if not above & world.BLOCKED:
                    self.assertFalse(hidden.covers(x, y), (x, y))

    def test_the_walls_close_off_only_small_clearings(self):
        """A larger one would keep a file saved in it: WAY_OUT in src/world/world_refuge.c."""
        way_out = 12
        with mock.patch.object(world, "close_hidden_ground", lambda *_: {}):
            before = world.build.__wrapped__(self.rom)
        doors = [world.door_foot(place) for place in self.data["places"]]
        now = set().union(*(self.reach(door) for door in doors))
        cells, self.cells = (
            self.cells,
            opening.world_property_cells(before["grids"], before["property_blocks"]),
        )
        reached = set().union(*(self.reach(door) for door in doors))
        self.cells = cells
        for spot in reached - now:
            if self.stands(*spot):
                self.assertLess(len(self.reach(spot)), way_out, spot)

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
        self.assertEqual(
            [room & 511 for room in rooms], list(range(1, len(self.data["places"]) + 1))
        )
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
        width, height, shape, plane, flags, _ = opening.maps.scene_props(self.maps, room["scene"])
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
                for edge in self.doorways(room):
                    ex, ey, width, height = edge["at"]
                    approaches = {
                        (x, y)
                        for y in range(ey - 1, ey + height + 1)
                        for x in range(ex - 1, ex + width + 1)
                    }
                    self.assertTrue(approaches & seen, (room["place"], edge))
                for item in room["objects"]:
                    with self.subTest(person=item["at"]):
                        self.assertTrue(self.speaking_places(item) & seen)

    @staticmethod
    def doorways(room):
        """A room without connections has only its way out to the overworld."""
        return room.get("exits") or [{"at": [*room["exit"], 1]}]

    def test_every_incoming_doorway_can_return_to_the_world(self):
        rooms = {room["place"]: room for room in self.rooms}
        starts = {(room["place"], tuple(room["arrival"])) for room in self.rooms}
        starts |= {
            (edge["to"], tuple(edge["arrival"]))
            for room in self.rooms
            for edge in room.get("exits", ())
            if edge.get("to")
        }
        graph, outside = {}, set()
        for name, start in starts:
            room = rooms[name]
            floor = self.floor(room)
            self.assertIn(start, floor, (name, start))
            blocked = set().union(
                *(self.body(item) for item in room["objects"] if "sprite" in item)
            )
            seen, queue = {start}, deque([start])
            while queue:
                x, y = queue.popleft()
                for step in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                    if step in floor and step not in blocked and step not in seen:
                        seen.add(step)
                        queue.append(step)
            node = (name, start)
            graph[node] = set()
            for edge in self.doorways(room):
                x, y, width, height = edge["at"]
                cells = {
                    (column, row) for row in range(y, y + height) for column in range(x, x + width)
                }
                approaches = cells | {
                    (cx + dx, cy + dy)
                    for cx, cy in cells
                    for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))
                }
                if not approaches & seen:
                    continue
                if edge.get("to") is None:
                    outside.add(node)
                else:
                    graph[node].add((edge["to"], tuple(edge["arrival"])))
        for start in starts:
            seen, queue = {start}, deque([start])
            while queue:
                for target in graph[queue.popleft()] - seen:
                    seen.add(target)
                    queue.append(target)
            self.assertTrue(seen & outside, start)
        reached, queue = {(room["place"], tuple(room["arrival"])) for room in self.hubs}, deque()
        queue.extend(reached)
        while queue:
            for target in graph[queue.popleft()] - reached:
                reached.add(target)
                queue.append(target)
        self.assertEqual({name for name, _ in reached}, set(rooms))

    def test_no_resident_stands_behind_the_furniture(self):
        for room in self.rooms:
            width, _, _, plane, _, _ = opening.maps.scene_props(self.maps, room["scene"])
            for item in room["objects"]:
                if "sprite" not in item or "counter" in item:
                    continue
                with self.subTest(place=room["place"], person=item["at"]):
                    # The Archive Dome's keeper stands on the lower floor of the map's two.
                    levels = {plane[y * width + x] for x, y in self.body(item)}
                    self.assertEqual(len(levels), 1)

    def test_beds_sleep_a_party_whose_members_rise_together(self):
        with_beds = [room for room in self.rooms if "beds" in room]
        offering = [room for room in self.rooms if any("rest" in item for item in room["objects"])]
        self.assertEqual(with_beds, offering)
        for room in with_beds:
            floor = self.floor(room)
            self.assertEqual(len(room["beds"]), visit_rooms.PARTY_SIZE)
            walks = {sum(frames for _, frames in bed["rise"]) for bed in room["beds"]}
            self.assertEqual(len(walks), 1, room["place"])
            x, y = room["beds"][0]["at"]
            for heading, frames in room["beds"][0]["rise"]:
                # A walk at the beds' speed covers three pixels in seven frames.
                step = frames * 3 // 7
                x += {0: step, 128: -step}.get(heading, 0)
                y += {64: step, 192: -step}.get(heading, 0)
            self.assertIn((x // 16, y // 16), floor, room["place"])

    def test_room_programs_are_complete_and_hubs_have_no_native_chests(self):
        for room in self.rooms:
            body, functions = room["program"].body, room["program"].functions
            self.assertFalse(
                room in self.hubs and opening.scene_treasures(self.maps, room["scene"])
            )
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

    def test_small_domes_wear_the_recolour_of_a_large_one(self):
        small = {place["name"] for place in self.data["places"] if place["dome"] == "small"}
        self.assertEqual(
            {room["place"] for room in self.rooms if room["scene"] == visit_maps.SCENE}, small
        )
        large = [
            [channel / sum(room["tone"]) for channel in room["tone"]]
            for room in self.rooms
            if room["scene"] != visit_maps.SCENE
        ]
        for room in self.rooms:
            if room["scene"] != visit_maps.SCENE:
                self.assertNotIn("shell_tone", room)
                continue
            shade = [channel / sum(room["shell_tone"]) for channel in room["shell_tone"]]
            nearest = min(max(abs(a - b) for a, b in zip(shade, tone)) for tone in large)
            self.assertLess(nearest, 0.02, room["place"])

    def test_small_domes_keep_out_of_each_others_pictures(self):
        view = 8  # tiles from the party to the side of the screen
        rooms = [
            (room["at"][0], room["at"][0] + room["width"] + 1, room["at"][1], room["place"])
            for room in visit_maps.load()["rooms"]
        ]
        for left, right, top, place in rooms:
            for other_left, other_right, other_top, _ in rooms:
                if other_top == top and other_left > left:
                    self.assertGreater(other_left, right - 1 + view - 1, place)
                    self.assertLess(right, other_left + 1 - view + 1, place)

    def test_the_composed_map_reads_back_from_the_rom_image(self):
        built = visit_maps.encoded(self.rom)
        again = visit_maps.source(self.maps, visit_maps.SCENE).map
        self.assertEqual([list(layer) for layer in again.layers[:2]], [*map(list, built.layers)])
        self.assertEqual(self.maps, visit_maps.image(self.maps))
        self.assertEqual(len(self.maps), len(self.rom))

    def wall_screens(self, room):
        """Where the map has a large screen: the pixel its picture hangs from."""
        corner, picture = visit_maps.load()["pieces"]["wall_screen"], (24, 48)
        if room["scene"] == visit_maps.SCENE:
            shell = next(r for r in visit_maps.load()["rooms"] if r["place"] == room["place"])
            left, top = shell["at"]
            cells = [
                (left + x, top + y)
                for name, *places in shell["pieces"]
                if name == "wall_screen"
                for x, y in places
            ]
        else:
            frame = self.seen(corner["scene"], *corner["at"][:2])
            exit_x, exit_y, _ = room["exit"]
            field_map = visit_maps.source(self.maps, room["scene"]).map
            cells = [
                (x, y)
                for y in range(max(0, exit_y - 16), min(exit_y, field_map.heights[1]))
                for x in range(max(0, exit_x - 14), min(exit_x + 15, field_map.widths[1]))
                if self.alike(self.seen(room["scene"], x, y), frame)
            ]
        return {(x * 16 + picture[0], y * 16 + picture[1]) for x, y in cells}

    def seen(self, scene, x, y):
        origin = visit_maps.source(self.maps, scene)
        layers = (origin.tiles(layer, x, y) for layer in (visit_maps.FRONT, visit_maps.BACK))
        return [
            colour for pixels, _ in visit_maps.over(*layers) for colour in pixels or [None] * 64
        ]

    @staticmethod
    def alike(cell, frame):
        """The maps' palettes differ in the wall's darkest shade only."""
        same = sum(a == b for a, b in zip(cell, frame))
        return cell != [None] * 256 and same > 256 * 3 // 4

    def test_every_display_is_lit(self):
        lit_rooms = set()
        for room in self.hubs:
            pictures = {tuple(item["screen"]) for item in room["objects"] if "screen" in item}
            pictures |= {tuple(screen) for screen in room.get("screens", ())}
            self.assertLessEqual(self.wall_screens(room), pictures, room["place"])
            if pictures:
                lit_rooms.add(room["place"])
        self.assertEqual(
            lit_rooms, {"Arris Dome", "Porre Dome", "Choras Dome", "Observatory", "Relay Station"}
        )
        for scene in {room["scene"] for room in self.hubs} - {360, 403}:
            self.assertTrue(visit_maps.display_colour(self.maps, scene), scene)

    def test_no_borrowed_chest_is_left(self):
        """A visit room shows only its own chests, never the borrowed map's others."""
        closed_chest = 510
        copies = json.loads(visit_rooms.DATA_PATH.read_text(encoding="utf-8"))["wall_copies"]
        for room in self.rooms[len(self.hubs) :]:
            field_map = visit_maps.source(self.maps, room["scene"]).map
            width, blocks = field_map.widths[0], list(field_map.layers[0])
            covers = visit_rooms.floor_copies(room, copies.get(str(room["scene"]), ()))
            own = [tuple(chest["at"]) for chest in room.get("chests", ())]
            for copy in covers:
                left, top, right, bottom = copy["from"]
                if (left, top) == (right, bottom) and copy["mask"] == 0x41:
                    x, y = copy["to"]
                    blocks[y * width + x] = field_map.layers[0][top * width + left]
            for chest in opening.scene_treasures(self.maps, room["scene"]):
                block = blocks[chest["y"] * width + chest["x"]]
                shown = (chest["x"], chest["y"]) in own
                self.assertEqual(block == closed_chest, shown, (room["place"], chest))

    def test_no_window_is_left(self):
        """The two castle maps hang a panel over each window (blocks 86-87 are its top)."""
        for room in self.hubs:
            if room["scene"] not in (360, 403):
                continue
            field_map = visit_maps.source(self.maps, room["scene"]).map
            width, blocks = field_map.widths[1], list(field_map.layers[1])
            before = list(blocks)
            for x, y, columns, rows, to_x, to_y in room.get("covers", ()):
                for dy in range(rows):
                    for dx in range(columns):
                        blocks[(to_y + dy) * width + to_x + dx] = before[(y + dy) * width + x + dx]
            x0, x1, y0, y1 = self.boxes[room["scene"]]
            for y in range(max(0, y0 - 6), y1 + 1):
                for x in range(max(0, x0 - 8), min(width, x1 + 9)):
                    if abs(x - room["exit"][0]) <= 12 and y >= room["exit"][1] - 30:
                        self.assertNotIn(blocks[y * width + x], (86, 87), (room["place"], x, y))

    def test_dressed_residents_have_whole_canvases_and_portraits(self):
        dressed = visit_sprite_assets.outfits(self.rom)
        residents = {
            int(item["sprite"], 16) + visit_sprite_assets.FIRST_NPC_SPRITE
            for room in self.rooms
            for item in room["objects"]
            if "sprite" in item
        }
        self.assertLessEqual(set(dressed), residents)
        rows = json.loads((ROOT / "data/dialogue-portraits.json").read_text())["speakers"]
        bank = f"{visit_rooms.TEXT_TABLE:06X}"
        faces = {
            sprite: row["portrait"]
            for row in rows
            if row.get("banks") == [bank]
            for sprite in row.get("sprites", ())
        }
        self.assertEqual(set(faces), set(dressed))
        self.assertEqual(len(set(faces.values())), len(faces))
        for name in faces.values():
            self.assertTrue((ROOT / f"portraits/{name}.png").exists(), name)

    def test_outfits_hold_only_what_differs_from_the_original_sprites(self):
        rows = json.loads(visit_sprite_assets.DATA.read_text(encoding="utf-8"))["sprites"]
        self.assertEqual([row["npc"] for row in rows if "frames" in row], ["24"])
        for row in rows:
            source = visit_sprite_assets.source_sprite(row)
            for facing, lines in enumerate(row.get("changes", ())):
                original = visit_sprite_assets.standing(self.rom, source, facing)
                for y, line in lines.items():
                    for x, colour in enumerate(line):
                        if colour != visit_sprite_assets.KEPT:
                            kept = original[int(y) * visit_sprite_assets.WIDTH + x]
                            self.assertNotEqual(int(colour, 16), kept, (row["npc"], facing, x, y))

    def test_portraits_chosen_by_message_name_the_room_that_says_it(self):
        spoken = {}
        for room in self.rooms:
            for text in (t for item in room["objects"] for t in item.get("text", ())):
                spoken.setdefault(text, room["scene"])
        rows = json.loads((ROOT / "data/dialogue-portraits.json").read_text())["speakers"]
        bank = f"{visit_rooms.TEXT_TABLE:06X}"
        for row in rows:
            if row.get("banks") != [bank] or "scenes" not in row:
                continue
            self.assertLessEqual(set(row["scenes"]), {room["scene"] for room in self.rooms}, row)
            for number in [row["message"]] if "message" in row else row["messages"]:
                message = self.messages[int(number, 16)]
                scenes = [scene for text, scene in spoken.items() if message.startswith(text)]
                self.assertTrue(set(scenes) <= set(row["scenes"]), row)

    def test_dialogue_is_plain_and_its_table_is_unused(self):
        for message in self.messages:
            self.assertRegex(message, r"^[ -~\n\f]+$")
        self.assertGreater(visit_rooms.TEXT_TABLE, 0x3F0000)
        self.assertEqual(len(visit_rooms.text_records()), len(self.messages))


if __name__ == "__main__":
    unittest.main()
