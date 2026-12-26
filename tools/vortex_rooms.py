"""The Dimensional Vortexes: DS rooms with a shorter way in.

The scenes, scripts, maps, chests and enemies are the DS ones. This file holds
what the port changes in them, and why is in docs/dimensional-vortex.md:

* each of the eight rolled chains crosses three rooms, one of them always new;
* a refuge once reached can be entered straight from the Vortex's mouth;
* fights won in the cliffs and the volcano stay won until the next entry;
* Gaspar speaks of the rifts while any is open;
* the Alabaster Shade lowers its guard before its stronger turn.
"""

from __future__ import annotations

import json

import sanctum_quests
from event_relink import Program, assemble
from extract_nds_assets import ROOT

ROOMS = ROOT / "data/dimensional-vortex.json"
# The dungeons whose fights stay won. The laboratory's are the price of being seen.
ENCOUNTER_SCENES = (602, 603, 605, 606, 607, 609, 610, 611, 614, 615, 655)
CHAINS = 8
END_OF_TIME_BANK = 16

# Dream service bytes. The source scripts leave these unused.
CHAIN_SERVICE, REFUGE_SERVICE, RUMOUR_SERVICE, ENCOUNTER_SERVICE = 0x20, 0x25, 0x26, 0x32
ENCOUNTER_BYTES = 8

TEST_SERVICE, CHANGE_SCENE = 0x6E, 0xE1
SCENE_MASK = 0x3FF
RUMOUR_BYTES = 11


def rooms():
    return json.loads(ROOMS.read_text(encoding="utf-8"))


def routes():
    return rooms()["routes"].items()


def message(name):
    row = rooms()["messages"][name]
    return "c0" + row["index"].to_bytes(2, "little").hex() + row["choice"]


def is_link(node):
    """The test of one rolled chain that comes before a change of room."""
    return node.raw[:2] == bytes((TEST_SERVICE, CHAIN_SERVICE))


def destination(node):
    return int.from_bytes(node.raw[1:3], "little") & SCENE_MASK


def arrivals(programs):
    """The scene-change instruction that enters each room, from the source links."""
    found = {}
    for program in programs.values():
        for node, following in zip(program.nodes, program.nodes[1:]):
            if is_link(node) and following.raw[:1] == bytes((CHANGE_SCENE,)):
                if found.setdefault(destination(following), following.raw) != following.raw:
                    raise ValueError(f"Room {destination(following)} has two arrival points")
    return found


def set_link(program, chain, change):
    """Send one rolled chain on to another room."""
    index = next(
        i for i, node in enumerate(program.nodes) if is_link(node) and node.raw[2] == 1 << chain
    )
    following = program.nodes[index + 1]
    if following.raw[:1] == bytes((CHANGE_SCENE,)):
        following.raw = change
    else:
        program.nodes[index + 1 : index + 1] = assemble([change.hex()])


def link_rooms(programs):
    """Rewrite every room's links to the chains in the data file."""
    enter = arrivals(programs)
    # The prison tower's own rooms lead into each other; the last one holds the links.
    leave = {637: 660}
    for _, route in routes():
        if len(route["chains"]) != CHAINS:
            raise ValueError("A route rolls one of eight chains")
        for chain, stops in enumerate(route["chains"]):
            path = [route["entrance"], *stops, route["refuge"]]
            for here, there in zip(path, path[1:]):
                set_link(programs[leave.get(here, here)], chain, enter[there])
    return enter


def function_start(program, index):
    """The first instruction of the function that holds a node."""
    starts = set(program.functions)
    return next(i for i in range(index, -1, -1) if starts & set(program.nodes[i].labels))


def insert_at(program, index, lines):
    """Insert before a source instruction, whose first label is its address."""
    program.insert(int(program.nodes[index].labels[0][1:], 16), lines)


def open_direct_way(program, bit, change):
    """Let the dungeon's enemies back in as the party leaves the mouth, and offer the refuge.

    The mouth's first function has to roll its chain within one visit of the
    script budget, so nothing may be added there.
    """
    way = function_start(program, next(i for i, node in enumerate(program.nodes) if is_link(node)))
    insert_at(
        program,
        way,
        [
            *(f"3a00{ENCOUNTER_SERVICE + index:02x}" for index in range(ENCOUNTER_BYTES)),
            f"6e{REFUGE_SERVICE:02x}{1 << bit:02x}06 @walk",
            "e300",
            message("direct"),
            "1a01 @walk",
            "e870",
            "f001",
            "f2",
            change.hex(),
            "00",
            "@walk",
        ],
    )


def remember_refuge(program, bit):
    first = function_start(program, 0)
    end = next(i for i in range(first, len(program.nodes)) if program.nodes[i].raw == b"\0")
    insert_at(program, end, [f"45{bit:02x}{REFUGE_SERVICE:02x}"])


def edited(source, decoded, scenes):
    """Every edited script as {scene: bytes}."""
    involved = {660}
    for _, route in routes():
        involved |= {route["entrance"], route["refuge"], *sum(route["chains"], [])}
    programs = {}
    for scene in sorted(involved):
        row = scenes[scene]
        programs[scene] = Program(
            source(row["script_source"]["path"]), decoded[row["script_id"]]["instructions"]
        )
    enter = link_rooms(programs)
    for bit, (_, route) in enumerate(routes()):
        open_direct_way(programs[route["entrance"]], bit, enter[route["refuge"]])
        remember_refuge(programs[route["refuge"]], bit)
    return {scene: program.link() for scene, program in programs.items()}


def encounters(source, decoded, scenes):
    rows = []
    for scene in ENCOUNTER_SCENES:
        data = source(scenes[scene]["script_source"]["path"])
        rows += sanctum_quests.scene_encounters(
            scene, data, decoded[scenes[scene]["script_id"]]["instructions"], shared=True
        )
    if len(rows) > ENCOUNTER_BYTES * 8:
        raise ValueError(f"{len(rows)} Vortex fights do not fit their saved bits")
    return rows


def gaspar_rumours():
    """What Gaspar says by the number of rifts already stilled. Each entry has one size."""
    code = b""
    for stilled, row in enumerate(rooms()["gaspar"]):
        entry = (
            bytes((0xE3, 0, 0xC1))
            + row["index"].to_bytes(2, "little")
            + bytes((0x3A, stilled + 1, RUMOUR_SERVICE, 0xE3, 1, 0))
        )
        if len(entry) != RUMOUR_BYTES:
            raise ValueError("Rumour entries changed size")
        code += entry
    return code


def message_records():
    """Added dialogue as (bank, index, text, choice flags)."""
    config = rooms()
    rows = [
        (bank, row["index"], row["text"], int(row["choice"], 16))
        for row in config["messages"].values()
        for bank in row["banks"]
    ]
    return rows + [(END_OF_TIME_BANK, row["index"], row["text"], None) for row in config["gaspar"]]


def check_layout(decoded, scripts):
    """The service bytes this file claims are not read or written by a source script of the Vortex."""
    claimed = {
        REFUGE_SERVICE,
        RUMOUR_SERVICE,
        *range(ENCOUNTER_SERVICE, ENCOUNTER_SERVICE + ENCOUNTER_BYTES),
    }
    operand = {TEST_SERVICE: 1, 0x45: 2, 0x46: 2, 0x3A: 2}
    for script in scripts:
        for row in decoded[script]["instructions"]:
            raw = bytes.fromhex(row["raw_hex"])
            if raw[0] in operand and raw[operand[raw[0]]] in claimed:
                raise ValueError(f"Script {script} uses service byte {raw[operand[raw[0]]]:02X}")
