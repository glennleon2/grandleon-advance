"""The two field scripts share one byte-aligned Huffman catalog."""

from collections import Counter, defaultdict
import heapq
import re

from dialogue_layout import bounded_text, choice_layout, flow_text

# The Factory terminals read L/R as X/Y. Epoch uses R and the Control Pad.
INSTRUCTIONS = {
    (0x36A000, 0x3E): (("A B X Y", "A B L R"),),
    (0x36A000, 0x3F): (("XABY", "LABR"), ("X A B Y", "L A B R")),
    (0x36A000, 0x40): (("X A", "L A"),),
    (0x1EC000, 0x24): (("Y Button", "R Button"), ("L&R Buttons", "Control Pad")),
    (0x1EC000, 0x29): (("Y Button", "R Button"), ("L & R Buttons and Control", "Control")),
    (0x374900, 0x77): (("Press the Y Button", "Use the main menu"),),
}


def snes_message(key, value, choices):
    # C2:57E7 indents continuations with the break token itself. The window
    # supplies its own speaker indent after wrapping to the handheld width.
    value = value.replace("\x02", "").replace("NewMasamune", "New Masamune")
    if key == (0x370000, 0x5E):
        return "Dialogue and battle windows are positioned automatically."
    for old, new in INSTRUCTIONS.get(key, ()):
        if value.count(old) != 1:
            raise ValueError(f"Changed control instructions at {key}")
        value = value.replace(old, new)
    if choices:
        (flags,) = choices
        split = max(value.rfind("\f"), value.rfind("\v")) + 1
        lines = value[split:].split("\n")
        for row in range((flags >> 2) & 3, (flags & 3) + 1):
            lines[row] = "  " + lines[row].lstrip(" ")
        value = choice_layout(value[:split] + "\n".join(lines), flags, flags)
    return flow_text(value)


# Each preceding byte predicts the next. Small tables keep rare pairs cheap.
BITS = 4


def huffman(frequencies, lookup):
    heap = [(count, byte) for byte, count in frequencies.items()]
    heapq.heapify(heap)
    children = {}
    while len(heap) > 1:
        a, left = heapq.heappop(heap)
        b, right = heapq.heappop(heap)
        node = 256 + len(children)
        children[node] = (left, right)
        heapq.heappush(heap, (a + b, node))

    # A zero length continues in another table after consuming BITS bits.
    codes = {}

    def table(node, prefix):
        base = len(lookup)
        lookup.extend([0] * (1 << BITS))
        for index in range(1 << BITS):
            child = node
            bits = ""
            while child in children and len(bits) < BITS:
                bit = (index >> len(bits)) & 1
                child = children[child][bit]
                bits += str(bit)
            if child in children:
                lookup[base + index] = table(child, prefix + bits)
            else:
                codes[child] = prefix + bits
                lookup[base + index] = len(bits) << 12 | child
        return base >> BITS

    if not children:
        children[256] = (heap[0][1], heap[0][1])
        return table(256, ""), codes
    return table(heap[0][1], ""), codes


def catalog_c(ds, snes, display, array):
    def encoded(value):
        value = display(value)
        if len(value) >= 768 or any(
            len(bounded_text(page)) >= 512 for page in re.split("[\f\v]", value)
        ):
            raise ValueError("Message exceeds the VM source or page slot")
        return value.encode("latin1") + b"\0"

    pairs = {
        key: (encoded(value), encoded(snes.get(key, value))) for key, value in sorted(ds.items())
    }
    offsets = dict.fromkeys(message for pair in pairs.values() for message in pair)
    frequencies = defaultdict(Counter)
    for message in offsets:
        for previous, byte in zip(b"\0" + message, message):
            frequencies[previous][byte] += 1
    lookup, roots, codes = [], [0] * 256, {}
    for previous, counts in frequencies.items():
        roots[previous], codes[previous] = huffman(counts, lookup)
    if len(lookup) > 4096 << BITS:
        raise ValueError("Dialogue decoding table overflow")
    data = bytearray()
    for message in offsets:
        answers = message.startswith(b"\r") or (
            message.startswith(b"  ") and not message.startswith(b"   ")
        )
        offsets[message] = len(data) | (answers << 31)
        bits = "".join(codes[previous][c] for previous, c in zip(b"\0" + message, message))
        data.extend(int(bits[::-1], 2).to_bytes((len(bits) + 7) // 8, "little"))
    data.append(0)
    rows = [
        f"{{{table << 8 | index}u,{{{offsets[a]}u,{offsets[b]}u}}}}"
        for (table, index), (a, b) in pairs.items()
    ]
    return (
        array("event_text_data", "uint8_t", data).removeprefix("static ")
        + array("event_text_roots", "uint16_t", roots).removeprefix("static ")
        + array("event_text_lookup", "uint16_t", lookup).removeprefix("static ")
        + "const EventTextRecord event_texts[] = {\n"
        + ",\n".join(rows)
        + "\n};\nconst unsigned event_text_count=sizeof(event_texts)/sizeof(event_texts[0]);\n"
    )
