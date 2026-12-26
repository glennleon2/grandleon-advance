"""Code a raster as changes to the previous one's record.

A turning perspective (the ending credits' planet) repeats its raster record
every frame except for a few words: the base row's affine words, a span's
angle and the last line's values, each moving by a small step. OP_RASTER_PATCH
keeps one record in the player (src/sequence/attract_raster_patch.c) and changes it:

    7, 0xFF, padding to 4, record words     the whole record (as op 4's)
    7, n, n entries                         change n words of the kept record

An entry is one byte, the word's index (0-63) in its low six bits and its
form in the top two, then the change:

    0   two signed bytes added to the word's high and low halfwords
    1   a signed halfword added to the whole word
    2   the new word, four bytes

The record is decoded exactly as op 4's. Op 4 and op 6 leave the kept record
alone, so a patch always changes the last record op 7 gave. This pass runs
last: a pass that moved bytes after it would misalign the whole records.
"""

import struct

from stream_relative_raster import (
    OP_END,
    OP_RASTER,
    OP_RASTER_RELATIVE,
    RASTER_WORDS,
    _skip,
    raster_end,
)

OP_RASTER_PATCH = 7
WHOLE = 0xFF
RECORD_WORDS = 64
INDEX_MASK = RECORD_WORDS - 1
HALVES, SHORT, LITERAL = 0, 1, 2
FORM_SHIFT = 6


def record_words(stream, at):
    """Words of the raster record starting at byte `at` (its header word)."""
    (header,) = struct.unpack_from("<I", stream, at)
    end = at + 4 + RASTER_WORDS * 4
    for _ in range(header >> 16):
        (head,) = struct.unpack_from("<I", stream, end)
        end += 4 + (head >> 8).bit_count() * 4
    return (end - at) // 4


def command_end(stream, at):
    """End of the OP_RASTER_PATCH command at `at`."""
    count = stream[at + 1]
    if count == WHOLE:
        start = (at + 2 + 3) & ~3
        return start + record_words(stream, start) * 4
    at += 2
    for _ in range(count):
        form = stream[at] >> FORM_SHIFT
        at += 1 + (4 if form == LITERAL else 2)
    return at


def apply_patch(stream, at, kept):
    """Apply the command at `at` to the kept record (a list of words)."""
    count = stream[at + 1]
    if count == WHOLE:
        start = (at + 2 + 3) & ~3
        size = record_words(stream, start)
        kept[:] = struct.unpack_from(f"<{size}I", stream, start)
        return
    at += 2
    for _ in range(count):
        entry = stream[at]
        index, form = entry & INDEX_MASK, entry >> FORM_SHIFT
        word = kept[index]
        if form == HALVES:
            high, low = struct.unpack_from("<bb", stream, at + 1)
            word = ((((word >> 16) + high) & 0xFFFF) << 16) | (((word & 0xFFFF) + low) & 0xFFFF)
            at += 3
        elif form == SHORT:
            (change,) = struct.unpack_from("<h", stream, at + 1)
            word = (word + change) & 0xFFFFFFFF
            at += 3
        else:
            (word,) = struct.unpack_from("<I", stream, at + 1)
            at += 5
        kept[index] = word


def entry(index, old, new):
    high = (((new >> 16) - (old >> 16) + 0x8000) & 0xFFFF) - 0x8000
    low = (((new & 0xFFFF) - (old & 0xFFFF) + 0x8000) & 0xFFFF) - 0x8000
    if -128 <= high < 128 and -128 <= low < 128:
        return struct.pack("<Bbb", index | HALVES << FORM_SHIFT, high, low)
    change = ((new - old + 0x80000000) & 0xFFFFFFFF) - 0x80000000
    if -0x8000 <= change < 0x8000:
        return struct.pack("<Bh", index | SHORT << FORM_SHIFT, change)
    return struct.pack("<BI", index | LITERAL << FORM_SHIFT, new)


def patch_rasters(stream):
    """Rewrite op 4 rasters of at most RECORD_WORDS words as op 7."""
    output = bytearray()
    kept = None
    at = 0
    while at < len(stream):
        op = stream[at]
        if op in (OP_RASTER, OP_RASTER_RELATIVE):
            end = raster_end(stream, at)
            start = (at + 4) & ~3
            words = list(struct.unpack_from(f"<{(end - start) // 4}I", stream, start))
            if op == OP_RASTER and len(words) <= RECORD_WORDS:
                changes = None
                if kept is not None and len(kept) == len(words):
                    changes = [
                        entry(i, a, b) for i, (a, b) in enumerate(zip(kept, words)) if a != b
                    ]
                if (
                    changes is not None
                    and len(changes) < WHOLE
                    and sum(map(len, changes)) + 2 < 4 * len(words)
                ):
                    output.extend((OP_RASTER_PATCH, len(changes)))
                    for change in changes:
                        output.extend(change)
                else:
                    output.extend((OP_RASTER_PATCH, WHOLE))
                    output.extend(bytes(-len(output) & 3))
                    output.extend(stream[start:end])
                kept = words
            else:
                output.append(op)
                output.extend(bytes(-len(output) & 3))
                output.extend(stream[start:end])
        else:
            end = _skip(stream, at)
            output.extend(stream[at:end])
        at = end
    return bytes(output)


def check(original, patched):
    """Each frame's rasters, expanded to records, are those of the original."""

    def records(stream, patching):
        kept, out, at = [], [], 0
        while at < len(stream):
            op = stream[at]
            if op in (OP_RASTER, OP_RASTER_RELATIVE):
                end = raster_end(stream, at)
                start = (at + 4) & ~3
                out.append((op, stream[start:end]))
            elif op == OP_RASTER_PATCH and patching:
                end = command_end(stream, at)
                apply_patch(stream, at, kept)
                out.append((OP_RASTER, struct.pack(f"<{len(kept)}I", *kept)))
            else:
                end = _skip(stream, at)
                if op == OP_END:
                    out.append(None)
            at = end
        return out

    if records(original, False) != records(patched, True):
        raise ValueError("Raster patches change a raster")
