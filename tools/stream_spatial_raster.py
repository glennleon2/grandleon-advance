"""Code affine register changes against the preceding run of the same raster."""

import struct

from stream_storage import stream_frames
from sequence_raster import affine_rows
from stream_relative_raster import (
    OP_RASTER,
    OP_RASTER_RELATIVE,
    RASTER_SPATIAL,
    _skip,
    parse,
    raster_end,
)

AFFINE_FIRST = 8
AFFINE_LAST = 11
FULL_WIDTH = 22
U32_MASK = 0xFFFFFFFF


def spatial_rasters(stream):
    """Keep frame boundaries, independently rebuild each full-width absolute raster."""
    result = bytearray()
    for start, end in stream_frames(stream):
        at = start
        while at < end:
            op = stream[at]
            if op in (OP_RASTER, OP_RASTER_RELATIVE):
                following = raster_end(stream, at)
                result.append(op)
                result.extend(bytes(-len(result) & 3))
                body = (at + 4) & ~3
                raster = parse(stream, at)
                if (
                    op == OP_RASTER
                    and not raster["header"] & RASTER_SPATIAL
                    and raster["first"] == 0
                    and raster["width"] == FULL_WIDTH
                ):
                    result.extend(encode_raster(stream, body, raster))
                else:
                    result.extend(stream[body:following])
            else:
                following = _skip(stream, at)
                result.extend(stream[at:following])
            at = following
    return bytes(result)


def encode_raster(stream, body, raster):
    output = bytearray(struct.pack("<I", raster["header"] | RASTER_SPATIAL))
    previous = raster["base"].copy()
    output.extend(struct.pack(f"<{FULL_WIDTH}I", *previous))
    output.extend(b"".join(raster["spans"]))
    for head, values in raster["runs"]:
        output.extend(struct.pack("<I", head))
        changed = (column for column in range(FULL_WIDTH) if head >> (8 + column) & 1)
        for column, value in zip(changed, values, strict=True):
            delta = value
            if AFFINE_FIRST <= column <= AFFINE_LAST:
                delta = (value - previous[column]) & U32_MASK
            previous[column] = value
            output.extend(struct.pack("<I", delta))
    original, _ = affine_rows(stream, body)
    expanded, end = affine_rows(output, 0)
    if end != len(output) or expanded != original:
        raise ValueError("Spatial raster changes the expanded registers")
    return output
