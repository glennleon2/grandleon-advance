"""Applies recorded cutscene frames the way src/sequence/attract.c does.

The model keeps VRAM, palettes, OAM and the per-line display registers, so two
encodings of one stream can be compared frame by frame.
"""

from __future__ import annotations
import struct
import toolpath  # noqa: F401
from sequence_raster import affine_rows
from stream_oam import apply_command
from stream_relative_raster import (
    OAM_FIELDS,
    OAM_XOR_FIELDS,
    OP_OAM,
    OP_OAM_MOTION,
    OP_RASTER_PATCH,
    _skip,
)

W, H, ROW_WORDS = 240, 160, 22


class Gba:
    def __init__(self, pool: bytes):
        self.pool = pool
        self.vram = bytearray(0x18000)
        self.palette = [0] * 512
        self.oam = [(0x0200, 0, 0)] * 128
        self.raster = [[0] * ROW_WORDS for _ in range(161)]
        self.audio = []

    def apply(self, stream: bytes, pos: int) -> int:
        """Apply one frame's commands; return the next frame's offset."""
        while True:
            op = stream[pos]
            pos += 1
            if op == 0:
                return pos
            if op == 1:
                (count,) = struct.unpack_from("<H", stream, pos)
                pos += 2
                for _ in range(count):
                    chunk, pid, run = struct.unpack_from("<HIH", stream, pos)
                    pos += 8
                    for i in range(run):
                        self.vram[(chunk + i) * 32 : (chunk + i + 1) * 32] = self.pool[
                            (pid + i) * 32 : (pid + i + 1) * 32
                        ]
            elif op == 2:
                start, count = struct.unpack_from("<HH", stream, pos)
                pos += 4
                self.palette[start : start + count] = struct.unpack_from(f"<{count}H", stream, pos)
                pos += count * 2
            elif op == OP_OAM or op in OAM_FIELDS or op in OAM_XOR_FIELDS or op == OP_OAM_MOTION:
                stop = _skip(stream, pos - 1)
                apply_command(stream[pos - 1 : stop], self.oam)
                pos = stop
            elif op in (4, 6):
                previous = self.raster if op == 6 else None
                pos = (pos + 3) & ~3
                (header,) = struct.unpack_from("<I", stream, pos)
                self.raster, pos = affine_rows(stream, pos, previous)
            elif op == 5:
                self.audio.append(stream[pos : pos + 4])
                pos += 4
            elif op == OP_RASTER_PATCH:
                from stream_raster_patch import apply_patch, command_end

                kept = getattr(self, "kept_raster", [])
                apply_patch(stream, pos - 1, kept)
                self.kept_raster = kept
                record = struct.pack(f"<{len(kept)}I", *kept)
                (header,) = struct.unpack_from("<I", record, 0)
                self.raster, _ = affine_rows(record, 0, None)
                pos = command_end(stream, pos - 1)
            else:
                raise ValueError(f"bad attract opcode {op} at {pos - 1}")
