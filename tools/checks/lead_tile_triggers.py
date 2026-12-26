"""Find the fights' polled lead-tile triggers that one object publishes for another.

Opcode 22 with slot 0 copies the lead's tile into two locals. In many fight
rooms object 0 does this in a loop while another object compares the local with
one row or column (12 .. 00) in a loop of its own. The two loops drift against
each other, and a running lead stays on a tile for only eight frames, so the
comparison can miss the tile altogether. The scenes listed here are the ones
where src/event/event_vm.c may keep the published tile live: nothing else writes the
locals, and the scripts only compare them.
"""

from __future__ import annotations

from collections import defaultdict

import toolpath  # noqa: F401
from event_audit import load_program, script

PUBLISH_LEAD_TILE = 0x22
COMPARE_BYTE = 0x12
COMPARE_LOCALS = 0x14
START_BATTLE = 0xD8
EQUAL = 0
# The Magus fight is redesigned and keeps its own timing.
EXCLUDED = {172}
# Operand positions that name a local, for every opcode that reads or writes one.
LOCAL_OPERANDS = {
    0x12: (1,),
    0x13: (1,),
    0x14: (1, 2),
    0x15: (1, 2),
    0x19: (1,),
    0x20: (1,),
    0x21: (2, 3),
    0x22: (2, 3),
    0x23: (2,),
    0x24: (2,),
    0x48: (4,),
    0x49: (4,),
    0x4C: (4,),
    0x4D: (4,),
    0x4F: (2,),
    0x50: (3,),
    0x51: (1, 2),
    0x52: (1, 2),
    0x53: (3,),
    0x54: (3,),
    0x55: (1,),
    0x58: (1,),
    0x59: (1,),
    0x5B: (2,),
    0x5D: (1, 2),
    0x5E: (1, 2),
    0x5F: (2,),
    0x60: (3,),
    0x61: (1, 2),
    0x63: (2,),
    0x64: (2,),
    0x67: (2,),
    0x69: (2,),
    0x6B: (2,),
    0x6F: (2,),
    0x71: (1,),
    0x72: (1,),
    0x73: (1,),
    0x75: (1,),
    0x76: (1,),
    0x77: (1,),
    0x7F: (1,),
    0x8A: (1,),
    0x8C: (1, 2),
    0x97: (1, 2),
    0x9D: (1, 2),
    0xA1: (1, 2),
    0xA7: (1,),
    0xC7: (1,),
    0xD7: (2,),
    0xE2: (1, 2, 3, 4),
}


def instructions(body):
    """Every encoded (address, bytes) instruction of a program body."""
    at = 0
    while at < len(body):
        size = script.op_len(body, at)
        yield at, body[at : at + size]
        at += size


def shared_triggers(functions, body):
    """[(address, local, tile)] of comparisons with a tile another object
    publishes, or [] when the scene's locals cannot safely be kept live."""
    starts = sorted((row[0], index) for index, row in enumerate(functions))

    def owner(address):
        return [index for start, index in starts if start <= address][-1]

    code = list(instructions(body))
    if not any(row[0] == START_BATTLE for _, row in code):
        return []
    publishers = defaultdict(set)
    for at, row in code:
        if row[0] == PUBLISH_LEAD_TILE and row[1] == 0:
            for local in row[2:4]:
                publishers[local].add(owner(at))
    for _, row in code:
        lead_read = row[0] == PUBLISH_LEAD_TILE and row[1] == 0
        if lead_read or row[0] in (COMPARE_BYTE, COMPARE_LOCALS):
            continue
        if any(row[at] in publishers for at in LOCAL_OPERANDS.get(row[0], ())):
            return []
    return [
        (at, row[1], row[2])
        for at, row in code
        if row[0] == COMPARE_BYTE
        and row[3] == EQUAL
        and row[1] in publishers
        and owner(at) not in publishers[row[1]]
    ]


def scenes(rom):
    """Scene id -> its shared triggers, for every original field program."""
    found = {}
    for scene in range(0x1F0):
        if scene in EXCLUDED:
            continue
        try:
            program = load_program(rom, scene)
        except (ValueError, IndexError):
            continue
        rows = shared_triggers(program[-2], program[-1])
        if rows:
            found[scene] = rows
    return found
