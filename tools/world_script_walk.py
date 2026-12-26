"""Static walk of the overworld object scripts (C2:0F63, opcodes C2:0F91).

Follows every era script from its start and from each event entry point,
and the bank C2 scripts the engine starts, through jumps, calls, branches
and spawns. It reports what the scripts reach without running them:

* the absolute addresses their operands name (the engine's registers);
* the native routines (op 34) and object classes (ops 35, 42) they ask for;
* the map layers op 07 writes, and every map edit of ops 07 and 4F;
* the span of bank C2 that scripts and the engine's tables occupy.

``check_native_window`` is the extractor's proof that the part of bank C2
the cartridge keeps holds all of it. Run the module for the full report.
See docs/snes-memory-translation.md.
"""

from __future__ import annotations

from collections import defaultdict
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

ERA_SCRIPT_BASE = 0x0400
NATIVE_BANK = 0xC2
ERA_BANK = 0x7F
NATIVE_BANK_OFFSET = 0x20000
MAP_COLUMNS, MAP_CELLS = 96, 96 * 64
# Scripts the vehicle code starts by address (src/world/world_vehicle.inc), and
# C2:2EC1, the fade-and-release script the unit cartridge runs.
NATIVE_ROOTS = (0x2EC1, 0x31A8, 0x4A9B, 0x4C8F, 0x4B8C, 0x4AAD)
# Tables the vehicle code reads from bank C2: address and length in bytes.
NATIVE_TABLES = (
    (0x324C, 24),
    (0x4899, 16),
    (0x48C5, 8),
    (0x4946, 16),
    (0x5037, 21),
    (0x508F, 8),
    (0x543C, 32),
    (0x548C, 8),
    (0x6C97, 14),
    (0x6CA5, 14),
    (0x6CB3, 14),
)
# Operand lengths of the opcodes that fall through, as op() in src/world/world_ambient.c steps them.
LENGTH = {
    0x00: 1,
    0x01: 2,
    0x02: 2,
    0x03: 10,
    0x04: 6,
    0x05: 5,
    0x07: 5,
    0x08: 4,
    0x09: 4,
    0x0A: 2,
    0x0B: 2,
    0x0C: 2,
    0x0D: 3,
    0x0E: 3,
    0x0F: 3,
    0x10: 3,
    0x11: 3,
    0x12: 3,
    0x13: 4,
    0x14: 4,
    0x15: 4,
    0x16: 4,
    0x17: 4,
    0x18: 3,
    0x19: 5,
    0x28: 2,
    0x29: 2,
    0x2A: 3,
    0x2B: 3,
    0x2C: 5,
    0x2D: 2,
    0x2E: 5,
    0x2F: 5,
    0x30: 2,
    0x31: 2,
    0x32: 2,
    0x51: 3,
    0x33: 8,
    0x34: 3,
    0x35: 3,
    0x42: 3,
    0x38: 2,
    0x39: 2,
    0x3A: 3,
    0x3B: 3,
    0x3C: 3,
    0x3D: 2,
    0x4A: 2,
    0x4B: 5,
    0x3E: 2,
    0x3F: 5,
    0x40: 5,
    0x43: 4,
    0x44: 3,
    0x45: 3,
    0x46: 3,
    0x47: 3,
    0x48: 4,
    0x49: 4,
    0x4E: 4,
    0x4F: 9,
    0x50: 5,
}
# Conditional branches: offset of the signed displacement, and the length when not taken.
BRANCH = {
    0x1B: (2, 3),
    0x1C: (2, 3),
    0x1D: (2, 3),
    0x1E: (3, 4),
    0x1F: (3, 4),
    0x20: (3, 4),
    0x21: (3, 4),
    0x22: (3, 4),
    0x23: (3, 4),
    0x24: (4, 5),
    0x25: (4, 5),
    0x26: (4, 5),
    0x27: (4, 5),
    0x4C: (4, 5),
    0x4D: (4, 5),
}
# Offsets of the absolute address operands.
ABSOLUTE = {
    0x10: (1,),
    0x11: (1,),
    0x12: (1,),
    0x13: (1,),
    0x14: (1,),
    0x15: (1,),
    0x16: (2,),
    0x17: (2,),
    0x19: (1, 3),
    0x22: (1,),
    0x23: (1,),
    0x24: (1,),
    0x25: (1,),
    0x26: (1,),
    0x27: (1,),
    0x4C: (1,),
    0x4D: (1,),
    0x48: (1,),
    0x49: (1,),
}
SET_BLOCK, COPY_BLOCKS = MAP_EDIT = (0x07, 0x4F)
JUMP, CALL, RETURN, YIELD_FOREVER, DELETE = 0x1A, 0x36, 0x37, (0x06, 0x41), 0x52
SPAWN_SCRIPT = (0x09, 0x43)


class Walk:
    """What one set of scripts reaches."""

    def __init__(self):
        self.addresses = defaultdict(set)
        self.natives = defaultdict(set)
        self.classes = defaultdict(set)
        self.map_layers = defaultdict(set)
        self.map_edits = {}
        # Bits op 15 clears, by absolute address: the one-shot world triggers
        # a field program sets and the era script consumes.
        self.cleared = defaultdict(int)
        self.native_roots = list(NATIVE_ROOTS)
        self.problems = []

    def follow(self, read, roots, tag):
        """Visit every instruction reachable from roots; return the bytes they occupy."""
        seen, todo, covered = set(), list(roots), set()
        while todo:
            pc = todo.pop()
            while pc not in seen:
                seen.add(pc)
                op = read(pc)
                if op is None:
                    self.problems.append((tag, pc, "leaves the script"))
                    break

                def word(offset, at=pc):
                    return read(at + offset) | read(at + offset + 1) << 8

                length = LENGTH.get(op) or (
                    BRANCH[op][1] if op in BRANCH else 3 if op in (JUMP, CALL) else 1
                )
                covered.update(range(pc, pc + length))
                for offset in ABSOLUTE.get(op, ()):
                    self.addresses[word(offset)].add(tag)
                if op == 0x34:
                    self.natives[word(1)].add(tag)
                if op in (0x35, 0x42):
                    self.classes[word(1)].add(tag)
                if op == 0x07:
                    self.map_layers[read(pc + 1)].add(tag)
                if op in MAP_EDIT:
                    self.map_edits[tag, pc] = tuple(read(pc + k) for k in range(length))
                if op == 0x15:
                    self.cleared[word(1)] |= read(pc + 3)
                if op == 0x08:
                    todo.append(word(1))
                if op in SPAWN_SCRIPT:
                    bank = read(pc + 3)
                    if bank == NATIVE_BANK:
                        self.native_roots.append(word(1))
                    elif bank == ERA_BANK:
                        todo.append(word(1))
                    else:
                        self.problems.append((tag, pc, f"spawns into bank {bank:02X}"))
                if op == JUMP:
                    pc = (word(1) + 1) & 0xFFFF
                elif op == CALL:
                    todo.append((pc + 3) & 0xFFFF)
                    pc = word(1)
                elif op in (RETURN, DELETE) or op in YIELD_FOREVER:
                    break
                elif op in BRANCH:
                    offset, length = BRANCH[op]
                    displacement = read(pc + offset)
                    todo.append((pc + displacement - (256 if displacement > 127 else 0)) & 0xFFFF)
                    pc += length
                elif op not in LENGTH:
                    self.problems.append((tag, pc, f"opcode {op:02X}"))
                    break
                else:
                    pc += LENGTH[op]
        return covered


def follow_era(walk, rom, era):
    """Walk one era's script from its start and its event entry points."""
    import extract_world_ambient
    import extract_world_travel

    script = extract_world_ambient.era_data(rom, era)["script"]
    end = ERA_SCRIPT_BASE + len(script)
    entries = [
        p for p in extract_world_travel.era_data(rom, era)["pointers"] if ERA_SCRIPT_BASE <= p < end
    ]
    walk.follow(
        lambda address: (
            script[address - ERA_SCRIPT_BASE] if ERA_SCRIPT_BASE <= address < end else None
        ),
        [ERA_SCRIPT_BASE] + entries,
        f"era {era}",
    )


def era_map_states(rom, era, grids):
    """The era's BG1 and BG2 maps with its script's edits made, as complete map states.

    Edits are made in script order. One that changes an already edited cell
    opens a new state, so every block a script places stands in some state.
    """
    walk = Walk()
    follow_era(walk, rom, era)
    states, layers, edited = [], None, {}
    for _, edit in sorted(walk.map_edits.items()):
        base = layers or [list(grids[bg * MAP_CELLS : (bg + 1) * MAP_CELLS]) for bg in (0, 1)]
        if edit[0] == SET_BLOCK:
            layer, x, y, block = edit[1:]
            cells = {(layer - 1, y * MAP_COLUMNS + x): block} if layer in (1, 2) else {}
        else:
            source, from_x, from_y, target, to_x, to_y, width, height = edit[1:]
            cells = {
                (target - 1, (to_y + row) * MAP_COLUMNS + to_x + column): base[source - 1][
                    (from_y + row) * MAP_COLUMNS + from_x + column
                ]
                for row in range(height)
                for column in range(width)
            }
        if any(edited.get(cell, block) != block for cell, block in cells.items()):
            states.append(layers + [[]])
            base, edited = [list(layer) for layer in layers], {}
        for (bg, cell), block in cells.items():
            base[bg][cell] = block
        edited.update(cells)
        layers = base
    return tuple(states + [layers + [[]]]) if layers else ()


def walk_rom(rom):
    """Walk all eight era scripts and the bank C2 scripts; returns (Walk, native bytes)."""
    from opening_content import WORLD_ERAS

    walk = Walk()
    for era in WORLD_ERAS:
        follow_era(walk, rom, era)
    bank = rom[NATIVE_BANK_OFFSET : NATIVE_BANK_OFFSET + 0x10000]
    native = walk.follow(lambda address: bank[address & 0xFFFF], walk.native_roots, "C2")
    for address, length in NATIVE_TABLES:
        native.update(range(address, address + length))
    return walk, native


def check_native_window(rom, first, size):
    """Raise unless every bank C2 byte the engine reads lies in [first, first + size)."""
    _walk, native = walk_rom(rom)
    outside = sorted(address for address in native if not first <= address < first + size)
    if outside:
        raise ValueError(
            f"bank C2 reads outside the kept window: {outside[0]:04X}..{outside[-1]:04X}"
        )
    return min(native), max(native)


def main():
    from extract_assets import read_rom

    rom = read_rom()
    walk, native = walk_rom(rom)
    print("absolute addresses:", " ".join(f"{a:04X}" for a in sorted(walk.addresses)))
    print("native routines:   ", " ".join(f"{a:04X}" for a in sorted(walk.natives)))
    print("object classes:    ", " ".join(f"{a:04X}" for a in sorted(walk.classes)))
    print("op 07 map layers:  ", " ".join(str(layer) for layer in sorted(walk.map_layers)))
    print(f"bank C2 bytes read: {len(native)} in {min(native):04X}..{max(native):04X}")
    for problem in walk.problems:
        print("problem:", problem)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
