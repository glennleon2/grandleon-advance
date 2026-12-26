"""Exact compact representation for perspective scanlines in C3 streams.

The SNES divides signed sine/cosine products by the line's distance. A GBA
raster contains those quotients and two reference coordinates derived from
them. Only use the predictor when it reproduces all four words verbatim.
"""

import struct
from functools import lru_cache

from stream_storage import stream_frames
from stream_relative_raster import ABSOLUTE, MAX_RUN, RASTER_FIRST_MASK, RASTER_SPATIAL, raster_end

PALETTE_RASTER = 0x4000


def signed(value, bits):
    sign = 1 << (bits - 1)
    return (value & (2 * sign - 1)) - (2 * sign if value & sign else 0)


def matrix(row):
    return signed(row[8], 16), signed(row[8] >> 16, 16)


def affine_rows(stream, at, previous=None):
    header, *base = struct.unpack_from("<23I", stream, at)
    first, width, count = header & RASTER_FIRST_MASK, (header >> 8) & 63, header >> 16
    at += 92
    rows = [base]
    spans = []
    part = list(base)
    for _ in range(count):
        (head,) = struct.unpack_from("<I", stream, at)
        at += 4
        if not head & 255 and header & 0x8000:
            if head != 63 << 8:
                raise ValueError("Invalid perspective span")
            spans.append(struct.unpack_from("<6I", stream, at))
            at += 24
            continue
        for i in range(width):
            if head >> (8 + i) & 1:
                column = first + i
                (value,) = struct.unpack_from("<I", stream, at)
                if header & RASTER_SPATIAL and 8 <= column <= 11:
                    value = (part[column] + value) & 0xFFFFFFFF
                part[column] = value
                at += 4
        length = head & (255 if previous is None else MAX_RUN)
        if previous is None or head & ABSOLUTE:
            rows.extend([list(part)] * length)
        else:
            for old in previous[len(rows) : len(rows) + length]:
                row = list(part)
                row[first : first + width] = [
                    (part[i] + old[i]) & 0xFFFFFFFF for i in range(first, first + width)
                ]
                rows.append(row)
    if not count:
        rows *= 161
    if len(rows) != 161:
        raise ValueError("Raster does not cover the whole display")
    if spans:
        rows = [row[:] for row in rows]
        for h, pa, pb, offset, x, y in spans:
            first, length, den = h & 255, h >> 8 & 255, (h >> 16) & 0x3FFF
            for line in range(length):
                row = rows[first + line]
                if den:
                    distance = line << ((h >> 30) & 1)
                    divisor = den - distance if h & 0x80000000 else den + distance
                    a, b = (signed(value, 32) for value in (pa, pb))
                    a = (-1 if a < 0 else 1) * (abs(a) // divisor)
                    b = (-1 if b < 0 else 1) * (abs(b) // divisor)
                    dx, dy = signed(offset & 65535, 16), signed(offset >> 16, 16) + line
                    row[8] = (a & 65535) | ((b & 65535) << 16)
                    row[9] = (-b & 65535) | ((a & 65535) << 16)
                    row[10] = (x + a * dx + b * dy) & 0xFFFFFFF
                    row[11] = (y - b * dx + a * dy) & 0xFFFFFFF
                else:
                    row[10] = (x + pb * line) & 0xFFFFFFF
                    row[11] = (y + offset * line) & 0xFFFFFFF
    return rows, at


@lru_cache(maxsize=32768)
def products(matrices):
    # Candidate divisor ranges intersect if every observed quotient agrees.
    if any(
        (a < 0) != (matrices[0][0] < 0) and a or (b < 0) != (matrices[0][1] < 0) and b
        for a, b in matrices
    ):
        return
    abs_values = [(abs(a), abs(b)) for a, b in matrices]
    low_start, high_start = 1, 256 - len(matrices)
    for i in (len(matrices) - 1, len(matrices) // 2, 1):
        for q0, qi in zip(abs_values[0], abs_values[i]):
            if q0 > qi:
                low_start = max(low_start, qi * i // (q0 - qi + 1) + 1)
                if q0 > qi + 1:
                    high_start = min(high_start, ((qi + 1) * i - 1) // (q0 - qi - 1))
    for start in range(low_start, high_start + 1):
        lo_a = lo_b = 0
        hi_a = hi_b = 65535
        for d, (a, b) in enumerate(abs_values, start):
            lo_a, hi_a = max(lo_a, a * d), min(hi_a, (a + 1) * d - 1)
            lo_b, hi_b = max(lo_b, b * d), min(hi_b, (b + 1) * d - 1)
            if lo_a > hi_a or lo_b > hi_b:
                break
        else:
            return (
                start,
                (-lo_a if matrices[0][0] < 0 else lo_a),
                (-lo_b if matrices[0][1] < 0 else lo_b),
            )


def prediction(rows, first, stop):
    data = rows[first:stop]
    coefficients = [matrix(r) for r in data]
    a, b = coefficients[0]
    x, y = (signed(n, 28) for n in data[0][10:12])
    if all(r[8:10] == data[0][8:10] for r in data):
        dx, dy = [signed(z - p, 28) for z, p in zip(data[1][10:12], (x, y))]
        if all(
            r[10:12] == [(x + dx * i) & 0xFFFFFFF, (y + dy * i) & 0xFFFFFFF]
            for i, r in enumerate(data)
        ):
            return (first | (stop - first) << 8, 0, dx, dy, x, y)
        return
    if any(r[9] != ((c & 65535) << 16) | ((-d) & 65535) for r, (c, d) in zip(data, coefficients)):
        return
    terms = products(tuple(coefficients))
    reverse = False
    double = False
    if terms is None:
        terms = products(tuple(reversed(coefficients)))
        reverse = terms is not None
    if terms is None:
        for step in (2, -2):
            terms = double_products(tuple(coefficients), step)
            if terms is not None:
                reverse = step < 0
                double = True
                break
    if terms is None:
        return
    den, pa, pb = terms
    if reverse and not double:
        den += len(data) - 1
    i = next(i for i in range(len(data) - 1, 0, -1) if coefficients[i] != (a, b))
    aa, bb = coefficients[i]
    da, db = aa - a, bb - b
    xx = signed(data[i][10] - x, 28) - bb * i
    yy = signed(data[i][11] - y, 28) - aa * i
    det = da * da + db * db
    dx, ex = divmod(da * xx - db * yy, det)
    dy, ey = divmod(db * xx + da * yy, det)
    if ex or ey or not (-32768 <= dx <= 32767 and -32768 <= dy <= 32767):
        return
    x -= a * dx + b * dy
    y -= -b * dx + a * dy
    for i, (r, (a, b)) in enumerate(zip(data, coefficients)):
        if r[10:12] != [
            (x + a * dx + b * (i + dy)) & 0xFFFFFFF,
            (y - b * dx + a * (i + dy)) & 0xFFFFFFF,
        ]:
            return
    return (
        first
        | (stop - first) << 8
        | den << 16
        | (0x80000000 if reverse else 0)
        | (0x40000000 if double else 0),
        pa,
        pb,
        (dx & 65535) | ((dy & 65535) << 16),
        x,
        y,
    )


@lru_cache(maxsize=32768)
def double_products(matrices, step):
    if any(
        (a < 0) != (matrices[0][0] < 0) and a or (b < 0) != (matrices[0][1] < 0) and b
        for a, b in matrices
    ):
        return
    for a, b in zip(matrices[0], matrices[-1]):
        if (step > 0 and abs(a) < abs(b)) or (step < 0 and abs(a) > abs(b)):
            return
    order = tuple(dict.fromkeys((0, len(matrices) - 1, len(matrices) // 2, *range(len(matrices)))))
    for start in range(
        max(1, 1 - step * (len(matrices) - 1)), min(255, 255 - step * (len(matrices) - 1)) + 1
    ):
        lo_a = lo_b = 0
        hi_a = hi_b = 65535
        for i in order:
            a, b = matrices[i]
            den = start + step * i
            a = abs(a)
            b = abs(b)
            lo_a = max(lo_a, a * den)
            hi_a = min(hi_a, (a + 1) * den - 1)
            lo_b = max(lo_b, b * den)
            hi_b = min(hi_b, (b + 1) * den - 1)
            if lo_a > hi_a or lo_b > hi_b:
                break
        else:
            return (
                start,
                (-lo_a if matrices[0][0] < 0 else lo_a),
                (-lo_b if matrices[0][1] < 0 else lo_b),
            )


def compact_raster(rows, out, base):
    """Emit one compatible raster packet, optionally with a zero-line preamble."""
    ranges = []
    start = None
    # The converter repeats line 159 for the last HBlank transfer.
    for y, row in enumerate(rows[:160] + [None]):
        if row and row[0] & 7 == 1 and row[0] & 0x400:
            if start is None:
                start = y
        elif start is not None:
            if y - start >= 16:
                ranges.append((start, y))
            start = None
    spans = []
    for first, stop in ranges:
        while stop - first >= 16:
            # Bound offline search on source effects that do not follow a
            # perspective ramp. Full spans get first choice, then 16-line
            # blocks; unmatched rows retain their exact recorded values.
            for end in [stop, *reversed(range(first + 16, stop, 16))]:
                params = prediction(rows, first, end)
                if params is not None:
                    spans.append(params)
                    first = end
                    break
            else:
                first += 1
    if not spans:
        return False
    stored = [r[:] for r in rows]
    for h, *_ in spans:
        first, length = h & 255, (h >> 8) & 255
        for r in stored[first : first + length]:
            r[8:12] = rows[first][8:12]
    varying = {i for i in range(22) if any(r[i] != stored[0][i] for r in stored[1:])}
    varying.update(range(8, 12))
    first, width = min(varying), max(varying) - min(varying) + 1
    chunks = []
    for r in stored[1:]:
        value = r[first : first + width]
        if chunks and chunks[-1][1] == value:
            chunks[-1][0] += 1
        else:
            chunks.append([1, value])
    out.append(4)
    out.extend(bytes((-(base + len(out))) & 3))
    out.extend(
        struct.pack(
            "<23I", first | ((width | 128) << 8) | ((len(chunks) + len(spans)) << 16), *stored[0]
        )
    )
    for span in spans:
        out.extend(struct.pack("<7I", 63 << 8, *(v & 0xFFFFFFFF for v in span)))
    previous = stored[0][first : first + width]
    for count, values in chunks:
        mask = sum(1 << i for i, (a, b) in enumerate(zip(previous, values)) if a != b)
        out.extend(struct.pack("<I", count | mask << 8))
        out.extend(b"".join(struct.pack("<I", v) for i, v in enumerate(values) if mask >> i & 1))
        previous = values
    return True


def compact_stream(stream, report=None):
    """Reconstruct exact perspective spans and keep the other commands."""
    output = bytearray()
    rewritten = 0
    for start, end in stream_frames(stream):
        at = start
        while at < end:
            begin = at
            op = stream[at]
            at += 1
            if op == 0:
                output.append(0)
                break
            if op == 1:
                at += 2 + struct.unpack_from("<H", stream, at)[0] * 8
            elif op == 2:
                at += 4 + struct.unpack_from("<H", stream, at + 2)[0] * 2
            elif op == 3:
                at += 1 + stream[at] * 7
            elif op == 5:
                at += 4
            elif op == 4:
                raster = (at + 3) & ~3
                at = raster_end(stream, begin)
                prefix = (-(len(output) + 1)) & 3
                candidate = bytearray()
                (header,) = struct.unpack_from("<I", stream, raster)
                if not header & PALETTE_RASTER:
                    rows, _ = affine_rows(stream, raster)
                    if compact_raster(rows, candidate, len(output)):
                        block = bytes(len(output) & 3) + candidate
                        block_start = ((len(output) & 3) + 4) & ~3
                        if affine_rows(block, block_start)[0] != rows:
                            raise ValueError(f"Perspective span at {begin} changes the raster")
                if candidate and len(candidate) < 1 + prefix + at - raster:
                    output.extend(candidate)
                    rewritten += 1
                else:
                    output.append(op)
                    output.extend(bytes(prefix))
                    output.extend(stream[raster:at])
                continue
            else:
                raise ValueError(f"Unknown stream command {op}")
            output.extend(stream[begin:at])
    if report is not None:
        report.update(
            rewritten_rasters=rewritten, raw_bytes_before=len(stream), raw_bytes_after=len(output)
        )
    return bytes(output)
