"""Edit a decoded DS field script and lay it out again.

Every relative branch and every function pointer is held as a label, so code
can grow, shrink or gain objects without hand-computed displacements. Relinking
an unedited script gives back its original bytes.

Assembly is a list of lines. A line is one of
    @name                  a label
    jump @name             opcode 10 or 11, chosen by direction
    <hex> @name            a conditional whose last byte is its skip distance
    <hex>                  any other instruction
Labels written as four hex digits name addresses of the original script.
"""

from __future__ import annotations

from dataclasses import dataclass, field

HEADER_FUNCTIONS = 16
HEADER_BYTES = HEADER_FUNCTIONS * 2
JUMP_FORWARD, JUMP_BACK = 0x10, 0x11
# Conditionals whose last operand byte is the distance skipped when false.
CONDITIONALS = {
    0x12,
    0x13,
    0x14,
    0x15,
    0x16,
    0x18,
    0x1A,
    0x27,
    0x28,
    0x6E,
    0xA4,
    0xC9,
    0xCC,
    0xCF,
    0xD2,
}


@dataclass
class Node:
    raw: bytes = b""
    target: str | None = None
    labels: list[str] = field(default_factory=list)
    # Labels part-way into the instruction, as byte offsets.
    inner: dict[str, int] = field(default_factory=dict)


def original(pc):
    return f"@{pc:04X}"


def branch_target(pc, raw):
    if raw[0] == JUMP_FORWARD:
        return pc + 1 + raw[1]
    if raw[0] == JUMP_BACK:
        return pc + 1 - raw[1]
    if raw[0] in CONDITIONALS:
        return pc + len(raw) - 1 + raw[-1]
    return None


def assemble(lines):
    nodes, pending = [], []
    for line in lines:
        words = line.split("#")[0].split()
        if not words:
            continue
        if words[0].startswith("@"):
            pending.append(words[0])
            continue
        if words[0] == "jump":
            node = Node(bytes([JUMP_FORWARD, 0]), words[1])
        else:
            code = bytes.fromhex(words[0])
            node = Node(code + b"\0", words[1]) if len(words) > 1 else Node(code)
            if (node.target is not None) != (code[0] in CONDITIONALS):
                raise ValueError(f"Branch target does not fit the instruction: {line}")
        node.labels = pending
        pending = []
        nodes.append(node)
    if pending:
        nodes.append(Node(labels=pending))
    return nodes


class Program:
    def __init__(self, data, instructions):
        self.nodes = []
        count = data[0]
        position = 1 + count * HEADER_BYTES
        for row in instructions:
            raw = bytes.fromhex(row["raw_hex"])
            if row["file_offset"] != position or data[position : position + len(raw)] != raw:
                raise ValueError(f"Script is not decoded linearly at {position:04X}")
            target = branch_target(position, raw)
            self.nodes.append(
                Node(raw, None if target is None else original(target), [original(position)])
            )
            position += len(raw)
        if position != len(data):
            raise ValueError("Script decoding stops before its end")
        self.nodes.append(Node(labels=[original(position)]))
        # Stored function pointers count from the byte after the actor count.
        pointers = [
            1 + int.from_bytes(data[1 + i * 2 : 3 + i * 2], "little")
            for i in range(count * HEADER_FUNCTIONS)
        ]
        self.functions = [original(pointer) for pointer in pointers]
        self.bind_inner_targets()

    def bind_inner_targets(self):
        """The source holds a few unused pointers and branches into the middle of an instruction."""
        known = {label for node in self.nodes for label in node.labels}
        wanted = {node.target for node in self.nodes if node.target} | set(self.functions)
        for label in wanted - known:
            pc = int(label[1:], 16)
            for node in self.nodes:
                start = int(node.labels[0][1:], 16)
                if start < pc < start + len(node.raw):
                    node.inner[label] = pc - start
                    break
            else:
                raise ValueError(f"Target {label} is outside the script")

    def find(self, pc):
        label = original(pc)
        for index, node in enumerate(self.nodes):
            if label in node.labels:
                return index
        raise ValueError(f"No instruction at {pc:04X}")

    def replace(self, first, stop, lines, expected=None):
        """Replace the instructions in [first, stop); branches to first enter the new code."""
        begin, end = self.find(first), self.find(stop)
        old = b"".join(node.raw for node in self.nodes[begin:end])
        if expected is not None and not old.hex().startswith(expected):
            raise ValueError(f"Changed source at {first:04X}: {old.hex()}")
        nodes = assemble(lines) or [Node()]
        nodes[0].labels = [original(first), *nodes[0].labels]
        self.nodes[begin:end] = nodes

    def insert(self, pc, lines):
        """Insert before pc. Branches and functions that named pc now run the new code first."""
        index = self.find(pc)
        nodes = assemble(lines)
        nodes[0].labels += self.nodes[index].labels
        self.nodes[index].labels = []
        nodes_end = original(pc) + "+"
        self.nodes[index].labels.append(nodes_end)
        self.nodes[index:index] = nodes

    def append(self, lines, functions):
        """Add code at the end and point the named (object, function) pairs at it."""
        label = f"@added{len(self.nodes)}"
        nodes = assemble(lines)
        nodes[0].labels.append(label)
        self.nodes[-1:-1] = nodes
        for actor, function in functions:
            self.functions[actor * HEADER_FUNCTIONS + function] = label

    def add_object(self, functions):
        """Add an actor after the last one. Missing functions run its last given one."""
        actor = len(self.functions) // HEADER_FUNCTIONS
        self.functions += [""] * HEADER_FUNCTIONS
        last = max(functions)
        for index, lines in functions.items():
            covers = range(index, HEADER_FUNCTIONS) if index == last else [index]
            self.append(lines, [(actor, function) for function in covers])
        if "" in self.functions:
            raise ValueError("An added object needs every function")
        return actor

    def link(self):
        position = 1 + len(self.functions) * 2
        places = {}
        for node in self.nodes:
            for label in node.labels:
                if label in places:
                    raise ValueError(f"Label is defined twice: {label}")
                places[label] = position
            for label, offset in node.inner.items():
                places[label] = position + offset
            position += len(node.raw)
        out = bytearray([len(self.functions) // HEADER_FUNCTIONS])
        for label in self.functions:
            out += (places[label] - 1).to_bytes(2, "little")
        for node in self.nodes:
            raw = bytearray(node.raw)
            if node.target is not None:
                pc, target = len(out), places[node.target]
                if raw[0] in (JUMP_FORWARD, JUMP_BACK):
                    raw[0] = JUMP_FORWARD if target > pc else JUMP_BACK
                    distance = abs(target - pc - 1)
                else:
                    distance = target - (pc + len(raw) - 1)
                if not 0 <= distance <= 255:
                    raise ValueError(f"Branch at {pc:04X} cannot reach {node.target}")
                raw[-1] = distance
            out += raw
        if len(out) > 0xFFFF:
            raise ValueError("Script exceeds its 16-bit addresses")
        return bytes(out)
