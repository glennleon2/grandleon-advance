"""Display-stream rasters coded against the previous raster's lines.

A stream raster (op 4, src/sequence/attract.c) stores 22 base register words and the
per-line words of a column window, run-length coded. Consecutive rasters of a
moving picture mostly change each line by the same amount, which the word
codec cannot see. Op 6 has the same layout, but each run says whether its
words are absolute or are added to the line the player expanded last time
(`lines[page]` before the page flips):

* run head bits 0-6: lines in the run (1-127); bit 7: absolute words;
  bits 8 up: the columns whose word changes from the previous run, as in op 4.
* The base row and perspective span records are unchanged.

The reference is known where the last expanded raster wrote a line from its
runs. Lines it did not write, and perspective cells its spans replaced
(registers 10 and 11, and 8 and 9 with a divisor), are unknown and must be
absolute. Words that the new raster's own spans will replace may hold
anything, so they never break a run.

`relative_rasters` rewrites a whole uncompressed stream, choosing op 6 for a
raster only when it is shorter, and checks each rewrite against `expand`.
tools/checks/test_relative_raster_arm.py runs the cartridge's decoder over every
raster both ways; that, not this model, is the proof.
"""

from __future__ import annotations

import json
from pathlib import Path
import struct

OP_END, OP_CHUNKS, OP_PALETTE, OP_OAM, OP_RASTER, OP_AUDIO, OP_RASTER_RELATIVE = 0, 1, 2, 3, 4, 5, 6
OP_OAM_FIELDS = 8
OAM_FIELDS = range(OP_OAM_FIELDS + 1, OP_OAM_FIELDS + 7)
OP_OAM_XOR = 16
OAM_XOR_FIELDS = range(OP_OAM_XOR + 1, OP_OAM_XOR + 8)
OP_OAM_MOTION = 24
OP_RASTER_PATCH = 7
RASTER_WORDS = 22
RASTER_FIRST_MASK = 31
RASTER_SPATIAL = 32
LINES = 160
PERSPECTIVE = 0x8000
MAX_RUN = 127
ABSOLUTE = 128
UNKNOWN = None
CATCH_UP = Path(__file__).resolve().parents[1] / "data/stream-catch-up.json"
# A relative word also reads the previous line back from EWRAM: measured as
# about 31,000 more cycles for a 160 x 22 raster on the attract demo, so
# about 9 a word; 10 keeps a margin.
RELATIVE_CYCLES_PER_WORD = 10
FRAME_CYCLES = 280896
# Work plus interrupt cycles a frame may reach with a relative raster; the
# rest of the frame is left for variation between builds.
SAFE_CYCLES = FRAME_CYCLES - 24576
MOST_RELATIVE_CYCLES = LINES * RASTER_WORDS * RELATIVE_CYCLES_PER_WORD


def playback_limits(stream):
    """(catch-up frames, {frame: measured cycles}) for one stream's
    selector, from data/stream-catch-up.json; both empty without it."""
    try:
        data = json.loads(CATCH_UP.read_text())["streams"].get(stream, {})
    except FileNotFoundError:
        return set(), {}
    frames = {frame for first, last in data.get("catch_up", []) for frame in range(first, last + 1)}
    return frames, {int(frame): cycles for frame, cycles in data.get("tight", {}).items()}


def _word(stream, at):
    return struct.unpack_from("<I", stream, at)[0]


def raster_end(stream, op_at):
    """End of the raster command whose op byte is at op_at."""
    at = (op_at + 1 + 3) & ~3
    header = _word(stream, at)
    at += 4 + RASTER_WORDS * 4
    for _ in range(header >> 16):
        at += 4 + (_word(stream, at) >> 8).bit_count() * 4
    return at


def parse(stream, op_at):
    """One raster: header, base row, spans, and the 160 or fewer run rows."""
    relative = stream[op_at] == OP_RASTER_RELATIVE
    at = (op_at + 1 + 3) & ~3
    header = _word(stream, at)
    base = list(struct.unpack_from("<%dI" % RASTER_WORDS, stream, at + 4))
    first, width = header & RASTER_FIRST_MASK, (header >> 8) & 0x3F
    at += 4 + RASTER_WORDS * 4
    spans = []
    runs = []
    for _ in range(header >> 16):
        head = _word(stream, at)
        values = list(struct.unpack_from("<%dI" % (head >> 8).bit_count(), stream, at + 4))
        if header & PERSPECTIVE and not head & 255:
            spans.append(stream[at : at + 28])
        else:
            runs.append((head, values))
        at += 4 + len(values) * 4
    return dict(
        relative=relative,
        header=header,
        base=base,
        first=first,
        width=width,
        spans=spans,
        runs=runs,
        end=at,
    )


def covered(raster):
    """(row, register) cells the perspective spans replace; row = line y - 1.

    A span writes registers 10 and 11 on each of its lines, and 8 and 9 too
    when it has a divisor (decode_perspective in src/sequence/attract.c).
    """
    cells = set()
    for record in raster["spans"]:
        h = _word(record, 4)
        start, length = h & 255, (h >> 8) & 255
        registers = (8, 9, 10, 11) if (h >> 16) & 0x3FFF else (10, 11)
        cells.update((y - 1, c) for y in range(start, start + length) if y >= 1 for c in registers)
    return cells


def expand(raster, reference):
    """Rows the player writes for this raster; None where they are unknown.

    `reference` is the previous expansion (list of row lists, entries may be
    None). Affine words the spans replace are returned as None.
    """
    first, width = raster["first"], raster["width"]
    part = raster["base"][first : first + width]
    rows = []
    for head, values in raster["runs"]:
        mask = head >> 8
        k = 0
        for c in range(width):
            if mask >> c & 1:
                part[c] = values[k]
                k += 1
        count = head & (MAX_RUN if raster["relative"] else 255)
        absolute = not raster["relative"] or head & ABSOLUTE
        for _ in range(count):
            line = len(rows)
            if absolute:
                rows.append(list(part))
            else:
                ref = reference[line] if line < len(reference) else [UNKNOWN] * width
                rows.append(
                    [UNKNOWN if r is UNKNOWN else (p + r) & 0xFFFFFFFF for p, r in zip(part, ref)]
                )
    if raster["header"] & PERSPECTIVE:
        for row, c in covered(raster):
            if row < len(rows) and first <= c < first + width:
                rows[row][c - first] = UNKNOWN
    return rows


def encode_relative(raster, rows, reference):
    """Op 6 bytes (from the op byte, unaligned) for `rows`, or None."""
    first, width = raster["first"], raster["width"]
    dont_care = set()
    if raster["header"] & PERSPECTIVE:
        dont_care = {(r, c - first) for r, c in covered(raster) if first <= c < first + width}
    lines = []
    for y, row in enumerate(rows):
        ref = reference[y] if y < len(reference) else None
        usable = ref is not None and all(
            ref[c] is not UNKNOWN or (y, c) in dont_care for c in range(width)
        )
        if usable:
            lines.append(
                (
                    False,
                    [
                        None if (y, c) in dont_care else (row[c] - ref[c]) & 0xFFFFFFFF
                        for c in range(width)
                    ],
                )
            )
        else:
            lines.append((True, [None if (y, c) in dont_care else row[c] for c in range(width)]))
    part = raster["base"][first : first + width]
    runs = []
    y = 0
    while y < len(lines):
        absolute, wanted = lines[y]
        values = [part[c] if wanted[c] is None else wanted[c] for c in range(width)]
        count = 1
        while (
            y + count < len(lines)
            and count < MAX_RUN
            and lines[y + count][0] == absolute
            and all(w is None or w == v for w, v in zip(lines[y + count][1], values))
        ):
            count += 1
        mask = 0
        changed = []
        for c in range(width):
            if values[c] != part[c]:
                mask |= 1 << c
                changed.append(values[c])
        runs.append(
            struct.pack("<I", count | (ABSOLUTE if absolute else 0) | mask << 8)
            + struct.pack("<%dI" % len(changed), *changed)
        )
        part = values
        y += count
    segments = len(raster["spans"]) + len(runs)
    if segments > 0xFFFF:
        return None
    body = (
        struct.pack("<I", (raster["header"] & 0xFFFF) | segments << 16)
        + struct.pack("<%dI" % RASTER_WORDS, *raster["base"])
        + b"".join(raster["spans"])
        + b"".join(runs)
    )
    return body


def _skip(stream, at):
    """End of the non-raster command at `at`."""
    op = stream[at]
    if op == OP_END:
        return at + 1
    if op == OP_CHUNKS:
        return at + 3 + struct.unpack_from("<H", stream, at + 1)[0] * 8
    if op == OP_PALETTE:
        return at + 5 + struct.unpack_from("<H", stream, at + 3)[0] * 2
    if op == OP_OAM:
        return at + 2 + stream[at + 1] * 7
    if op in OAM_FIELDS:
        return at + 2 + stream[at + 1] * (1 + 2 * (op - OP_OAM_FIELDS).bit_count())
    if op in OAM_XOR_FIELDS:
        return at + 2 + stream[at + 1] * (1 + (op - OP_OAM_XOR).bit_count())
    if op == OP_AUDIO:
        return at + 5
    if op == OP_OAM_MOTION:
        from stream_oam_motion import command_end

        return command_end(stream, at)
    if op == OP_RASTER_PATCH:
        from stream_raster_patch import command_end

        return command_end(stream, at)
    raise ValueError(f"Unknown stream command {op}")


def relative_rasters(stream, reset_at=(), keep_absolute=(), frame_cycles=None):
    """Rewrite op 4 rasters as op 6 where shorter; check each against `expand`.

    `reset_at` lists stream offsets where playback may begin with no previous
    raster (the player's stream start); the first raster after one stays op 4.
    `keep_absolute` lists stream frames (0-based) that keep op 4: where the
    player catches up and applies several frames in one call, a relative
    raster would make it expand the one before as well
    (data/stream-catch-up.json, tools/checks/stream_catch_up.py). `frame_cycles`
    gives measured cycles of frames near the limit; a raster stays op 4 where
    its extra cost would take the frame past SAFE_CYCLES.
    """
    out = bytearray()
    reference, window = [], None
    resets = set(reset_at) | {0}
    keep = set(keep_absolute)
    cycles = frame_cycles or {}
    at = frame = 0
    stats = dict(rasters=0, relative=0, saved=0, kept_absolute=0)
    while at < len(stream):
        if at in resets:
            reference, window = [], None
        op = stream[at]
        if op not in (OP_RASTER, OP_RASTER_RELATIVE):
            end = _skip(stream, at)
            out += stream[at:end]
            at = end
            frame += op == OP_END
            continue
        if op == OP_RASTER_RELATIVE:
            raise ValueError("Stream is already relative")
        raster = parse(stream, at)
        end = raster["end"]
        stats["rasters"] += 1
        rows = expand(raster, [])
        original = stream[at:end]
        chosen = bytes([OP_RASTER]) + bytes((-(len(out) + 1)) & 3) + stream[(at + 4) & ~3 : end]
        extra = len(rows) * raster["width"] * RELATIVE_CYCLES_PER_WORD
        if frame in keep or cycles.get(frame, 0) + extra > SAFE_CYCLES:
            stats["kept_absolute"] += 1
        elif reference and window == (raster["first"], raster["width"]):
            body = encode_relative(raster, rows, reference)
            if body is not None:
                candidate = bytes([OP_RASTER_RELATIVE]) + bytes((-(len(out) + 1)) & 3) + body
                if len(candidate) < len(chosen):
                    check = parse(bytes(len(out)) + candidate, len(out))
                    got = expand(check, reference)
                    if len(got) != len(rows) or any(
                        g is not w and g != w
                        for gr, wr in zip(got, rows)
                        for g, w in zip(gr, wr)
                        if w is not UNKNOWN
                    ):
                        raise AssertionError(
                            f"Relative raster at {at} does not reproduce its lines"
                        )
                    stats["relative"] += 1
                    stats["saved"] += len(original) - len(candidate)
                    chosen = candidate
        out += chosen
        reference = expand(
            parse(bytes(len(out) - len(chosen)) + chosen, len(out) - len(chosen)), reference
        )
        window = (raster["first"], raster["width"])
        at = end
    return bytes(out), stats
