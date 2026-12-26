"""Bounded CT LZ decoder, adapted from BelthasarProject/CTViewer (MIT).

The format and overlapping-copy semantics follow the reviewed upstream decoder.
This version rejects invalid pointers, segment extents and output overflows.
"""


class LzError(ValueError):
    pass


def lz_decompress(data, start, max_output=262144):
    if not 0 <= start <= len(data) - 3:
        raise LzError("LZ header outside input")
    compressed_size = data[start] | (data[start + 1] << 8)
    pos = start + 2
    end = pos + compressed_size
    if end >= len(data):
        raise LzError("LZ first segment outside input")
    small = bool(data[end] & 0xC0)
    bits_count = 8
    out = bytearray()

    def append(value):
        if len(out) >= max_output:
            raise LzError("LZ output limit exceeded")
        out.append(value)

    while True:
        if pos > end:
            raise LzError("LZ token crosses segment boundary")
        if pos == end:
            bits_count = data[pos] & 0x3F
            if bits_count == 0:
                return bytes(out)
            if bits_count > 8 or pos + 2 >= len(data):
                raise LzError("Invalid LZ continuation")
            next_end = start + data[pos + 1] + (data[pos + 2] << 8)
            pos += 3
            if next_end < pos or next_end >= len(data):
                raise LzError("Invalid LZ continuation extent")
            end = next_end
            continue
        flags = data[pos]
        pos += 1
        if flags == 0:
            if pos + 8 > end:
                raise LzError("Truncated LZ literal group")
            for value in data[pos : pos + 8]:
                append(value)
            pos += 8
            continue
        for bit in range(bits_count):
            if flags & (1 << bit):
                if pos + 2 > end:
                    raise LzError("Truncated LZ reference")
                lo, hi = data[pos], data[pos + 1]
                pos += 2
                distance = (lo | (hi << 8)) & (0x7FF if small else 0xFFF)
                count = (hi >> (3 if small else 4)) + 3
                if not 0 < distance <= len(out):
                    raise LzError("Invalid LZ reference distance")
                for _ in range(count):
                    append(out[-distance])
            else:
                if pos >= end:
                    raise LzError("Truncated LZ literal")
                append(data[pos])
                pos += 1
        bits_count = 8
