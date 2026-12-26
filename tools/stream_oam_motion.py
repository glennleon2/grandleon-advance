"""Code a frame's sprite changes as motion along the previous frame's list.

Star fields and drifting sprites keep their order in OAM while each sprite
moves a pixel or two, and a slot can slide by one when a sprite ends or
starts. One OP_OAM_MOTION command covers consecutive slots:

    op, first slot, slot count, source slot | DESCENDING, codes...

Each code fills the next slot from the sprite at the source pointer and
advances both (DESCENDING walks both downwards):

    0-120     x and y move by (code % 11 - 5, code // 11 - 5)
    121-241   the same, then one byte XORed into attribute 2's low byte
    242-245   skip 1-4 source sprites; fills no slot
    246       a sprite given whole (three attributes); the source stays

The slots read lie at or above the slot written when walking upwards and
at or below it when walking downwards, so a command decodes in place
(src/sequence/attract_oam.c). A frame's commands come in an order that keeps every
slot readable until it has been read: downward commands from the highest,
then upward commands from the lowest.
"""

import struct

from stream_oam import HIDDEN, SLOT_MASK, apply_commands
from stream_relative_raster import (
    OAM_FIELDS,
    OAM_XOR_FIELDS,
    OP_END,
    OP_OAM,
    OP_OAM_MOTION,
    OP_RASTER,
    OP_RASTER_RELATIVE,
    _skip,
    raster_end,
)

MOVE_RANGE = 5
MOVE_SPAN = 2 * MOVE_RANGE + 1
MOVE_CODES = MOVE_SPAN * MOVE_SPAN
TILE_FLAG = MOVE_CODES
SKIP_FIRST = 2 * MOVE_CODES
SKIP_MOST = 4
WHOLE = SKIP_FIRST + SKIP_MOST
DESCENDING = 0x80
HEADER_BYTES = 4
SLOTS = SLOT_MASK + 1
SEARCH = 8
WHOLE_COST = 7


def command_end(stream, at):
    """End of the OP_OAM_MOTION command at `at`."""
    remaining = stream[at + 2]
    at += HEADER_BYTES
    while remaining:
        code = stream[at]
        at += 1
        if code < TILE_FLAG:
            remaining -= 1
        elif code < SKIP_FIRST:
            at += 1
            remaining -= 1
        elif code == WHOLE:
            at += 6
            remaining -= 1
        elif code > WHOLE:
            raise ValueError(f"Bad sprite motion code {code}")
    return at


def moved(source, dx, dy):
    y = (source[0] & 0xFF00) | ((source[0] + dy) & 0xFF)
    x = (source[1] & 0xFE00) | ((source[1] + dx) & 0x1FF)
    return y, x


def apply_motion(command, shadow):
    """Apply one OP_OAM_MOTION command to a 128-slot shadow, in place."""
    first, count, source = command[1], command[2], command[3]
    step = -1 if source & DESCENDING else 1
    source &= SLOT_MASK
    slot = first + count - 1 if step < 0 else first
    at = HEADER_BYTES
    while count:
        code = command[at]
        at += 1
        if code >= SKIP_FIRST and code < WHOLE:
            source += step * (code - SKIP_FIRST + 1)
            continue
        if code == WHOLE:
            shadow[slot] = struct.unpack_from("<3H", command, at)
            at += 6
        else:
            move = code % MOVE_CODES
            old = shadow[source]
            y, x = moved(old, move % MOVE_SPAN - MOVE_RANGE, move // MOVE_SPAN - MOVE_RANGE)
            tile = old[2]
            if code >= TILE_FLAG:
                tile ^= command[at]
                at += 1
            shadow[slot] = (y, x, tile)
            source += step
        slot += step
        count -= 1
    if at != len(command):
        raise ValueError("Incorrect sprite motion length")


def match_code(new, old):
    """The code that turns `old` into `new`, with its extra byte, or None."""
    if (new[0] ^ old[0]) & 0xFF00 or (new[1] ^ old[1]) & 0xFE00 or (new[2] ^ old[2]) & 0xFF00:
        return None
    dy = ((new[0] - old[0] + 128) & 0xFF) - 128
    dx = ((new[1] - old[1] + 256) & 0x1FF) - 256
    if abs(dx) > MOVE_RANGE or abs(dy) > MOVE_RANGE:
        return None
    move = (dy + MOVE_RANGE) * MOVE_SPAN + dx + MOVE_RANGE
    tile = (new[2] ^ old[2]) & 0xFF
    return (move + TILE_FLAG, tile) if tile else (move, None)


def align(old, new, low, high):
    """Cheapest monotone path pairing new slots low..high with old slots.

    Returns [(slot, source or None)], None for a sprite given whole."""
    first = max(0, low - SEARCH)
    last = min(SLOTS - 1, high + SEARCH)
    width = last - first + 2
    infinity = 1 << 30
    rows = high - low + 2
    cost = [[infinity] * width for _ in range(rows)]
    back = [[None] * width for _ in range(rows)]
    for column in range(width):
        cost[0][column] = 0
    codes = {}
    for row in range(rows):
        line, following = cost[row], back[row]
        for column in range(width):
            here = line[column]
            if here >= infinity:
                continue
            if column + 1 < width and here + 1 < line[column + 1]:
                line[column + 1] = here + 1
                following[column + 1] = (row, column, "skip")
            if row + 1 == rows:
                continue
            slot = low + row
            if here + WHOLE_COST < cost[row + 1][column]:
                cost[row + 1][column] = here + WHOLE_COST
                back[row + 1][column] = (row, column, "whole")
            if column + 1 < width:
                code = match_code(new[slot], old[first + column])
                if code is not None:
                    codes[slot, first + column] = code
                    price = here + (1 if code[1] is None else 2)
                    if price < cost[row + 1][column + 1]:
                        cost[row + 1][column + 1] = price
                        back[row + 1][column + 1] = (row, column, "match")
    column = min(range(width), key=lambda c: cost[rows - 1][c])
    row, path = rows - 1, []
    while back[row][column] is not None:
        row, column, kind = back[row][column]
        if kind == "match":
            path.append((low + row, first + column))
        elif kind == "whole":
            path.append((low + row, None))
    path.reverse()
    return path, codes


def segments(path):
    """Split the path where the slot shift changes sign. A sprite given whole
    joins the segment before it, so no command reads a slot another has
    already written (see the module notes)."""
    groups = []
    for slot, source in path:
        sign = None if source is None else source < slot
        if groups and (sign is None or groups[-1][0] is None or groups[-1][0] == sign):
            if groups[-1][0] is None:
                groups[-1][0] = sign
            groups[-1][1].append((slot, source))
        else:
            groups.append([sign, [(slot, source)]])
    return [(bool(sign), entries) for sign, entries in groups]


def encode_segment(descending, entries, new, codes):
    order = list(reversed(entries)) if descending else entries
    sources = [source for _, source in order if source is not None]
    start = sources[0] if sources else order[0][0]
    out = bytearray(
        (OP_OAM_MOTION, entries[0][0], len(entries), start | (DESCENDING if descending else 0))
    )
    pointer = start
    step = -1 if descending else 1
    for slot, source in order:
        if source is None:
            out.append(WHOLE)
            out.extend(struct.pack("<3H", *new[slot]))
            continue
        gap = (source - pointer) * step
        if gap < 0:
            raise ValueError("Sprite motion source moved backwards")
        while gap:
            skip = min(gap, SKIP_MOST)
            out.append(SKIP_FIRST + skip - 1)
            gap -= skip
        code, tile = codes[slot, source]
        out.append(code)
        if tile is not None:
            out.append(tile)
        pointer = source + step
    return out


def motion_commands(old, new):
    changed = [slot for slot in range(SLOTS) if old[slot] != new[slot]]
    if not changed:
        return None
    path, codes = align(old, new, changed[0], changed[-1])
    groups = segments(path)
    down = [
        encode_segment(True, entries, new, codes)
        for descending, entries in reversed(groups)
        if descending
    ]
    up = [
        encode_segment(False, entries, new, codes)
        for descending, entries in groups
        if not descending
    ]
    return b"".join(down + up)


def oam_motion(stream, keep_frames=()):
    """Replace each frame's sprite commands by motion commands where shorter.

    A frame's sprite commands move to its end, before OP_END: nothing else
    in a frame reads the shadow, and rasters keep their word alignment.
    Frames in `keep_frames` (playback catch-up and tight frames) keep their
    commands. Every replaced frame is checked to leave the same shadow."""
    keep_frames = set(keep_frames)
    shadow = [HIDDEN] * SLOTS
    output = bytearray()
    at = frame = 0
    pending = bytearray()
    while at < len(stream):
        op = stream[at]
        if op in (OP_RASTER, OP_RASTER_RELATIVE):
            end = raster_end(stream, at)
            output.append(op)
            output.extend(bytes(-len(output) & 3))
            output.extend(stream[(at + 4) & ~3 : end])
            at = end
            continue
        end = _skip(stream, at)
        if op == OP_OAM or op in OAM_FIELDS or op in OAM_XOR_FIELDS or op == OP_OAM_MOTION:
            pending.extend(stream[at:end])
        elif op == OP_END:
            if pending:
                before = list(shadow)
                apply_commands(bytes(pending), shadow)
                candidate = None if frame in keep_frames else motion_commands(before, shadow)
                if candidate is not None and len(candidate) < len(pending):
                    check = list(before)
                    apply_commands(candidate, check)
                    if check != shadow:
                        raise ValueError(f"Sprite motion changes frame {frame}")
                    chosen = candidate
                else:
                    chosen = pending
                output.extend(chosen)
            output.append(OP_END)
            pending = bytearray()
            frame += 1
        else:
            output.extend(stream[at:end])
        at = end
    return bytes(output)
