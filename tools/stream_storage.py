"""Frame walking, upload merging and word-LZ storage for recorded command streams."""

from __future__ import annotations

import struct

import storage_codec
from stream_relative_raster import OP_END, OP_RASTER, OP_RASTER_RELATIVE, _skip, raster_end


def stream_frames(stream):
    at = start = 0
    while at < len(stream):
        op = stream[at]
        at = raster_end(stream, at) if op in (OP_RASTER, OP_RASTER_RELATIVE) else _skip(stream, at)
        if op == OP_END:
            yield start, at
            start = at
        if at > len(stream):
            raise ValueError("Truncated source attract frame")
    if start != len(stream):
        raise ValueError("Incomplete source attract stream")


def upload_bytes(records):
    return struct.pack("<BH", 1, len(records)) + b"".join(
        struct.pack("<HIH", *row) for row in records
    )


def coalesce_uploads(stream, pool, upload_cap=16384, shared_runs=None):
    """Keep moderate scene uploads inside the existing VBlank job budget.

    Source-pool deduplication splits adjacent destinations into many jobs.
    Materialize contiguous sources for loads that would overflow 96 jobs,
    capped at 16 KiB so the queued DMA remains bounded. Command effects,
    register words and sound requests are otherwise copied exactly.
    """
    original_pool = pool
    pool = bytearray(pool)
    output = bytearray()
    changed = []
    chunks = [original_pool[i : i + 32] for i in range(0, len(original_pool), 32)]
    vram = [None] * 3072
    for index, (start, end) in enumerate(stream_frames(stream)):
        at = start
        while at < end:
            op = stream[at]
            at += 1
            output.append(op)
            if op == 0:
                break
            begin = at
            if op == 1:
                count = struct.unpack_from("<H", stream, at)[0]
                at += 2
                records = [struct.unpack_from("<HIH", stream, at + i * 8) for i in range(count)]
                at += count * 8
                for destination, source, length in records:
                    vram[destination : destination + length] = chunks[source : source + length]
                tiles = sum(n for _, _, n in records)
                if count > 92 and tiles * 32 <= upload_cap:
                    spans = []
                    for dest, _, length in records:
                        if spans and dest == spans[-1][1]:
                            spans[-1] = (spans[-1][0], dest + length)
                        else:
                            spans.append((dest, dest + length))
                    merged = []
                    for first, last in spans:
                        data = b"".join(vram[first:last])
                        address = shared_runs.get(data) if shared_runs is not None else None
                        if address is None:
                            address = len(pool) // 32
                            pool.extend(data)
                            if shared_runs is not None:
                                shared_runs[data] = address
                        merged.append((first, address, last - first))
                    changed.append(dict(frame=index, jobs_before=count, jobs_after=len(merged)))
                    records = merged
                output.extend(upload_bytes(records)[1:])
            elif op == 2:
                at += 4 + struct.unpack_from("<H", stream, at + 2)[0] * 2
                output += stream[begin:at]
            elif op == 3:
                at += 1 + stream[at] * 7
                output += stream[begin:at]
            elif op == 4:
                at = (at + 3) & ~3
                begin = at
                n = struct.unpack_from("<I", stream, at)[0] >> 16
                at += 92
                for _ in range(n):
                    head = struct.unpack_from("<I", stream, at)[0]
                    at += 4 + (head >> 8).bit_count() * 4
                output += bytes((-len(output)) & 3) + stream[begin:at]
            elif op == 5:
                at += 4
                output += stream[begin:at]
    return bytes(output), bytes(pool), changed


def encode_stream(stream, critical, max_frame=6140, frame_report=None):
    """Word-coded frames; `critical` frames stay raw, for slow scene handoffs."""
    spans = list(stream_frames(stream))
    words = []
    word_spans = []
    for start, end in spans:
        raw = bytes(start & 3) + stream[start:end]
        raw += bytes((-len(raw)) & 3)
        first = len(words)
        words.extend(struct.unpack("<" + "I" * (len(raw) // 4), raw))
        word_spans.append((first, len(words)))
    encoder = storage_codec.WordEncoder(words)
    output = bytearray()
    history = []
    for index, ((start, end), (word_start, word_end)) in enumerate(zip(spans, word_spans)):
        raw = stream[start:end]
        if len(raw) > max_frame:
            raise ValueError(f"Stream frame {index} has {len(raw)} bytes (budget {max_frame})")
        block = encoder.encode(word_start, word_end)
        mode = 1
        if index in critical:
            block = raw
            mode = 2
        elif len(block) >= len(raw):
            block = raw
            mode = 0
        if mode == 1:
            assert (
                storage_codec.decode_words(block, word_end - word_start, history)
                == words[word_start:word_end]
            )
        if mode == 2:
            history = []
            encoder.reset(word_end)
        else:
            history = (history + words[word_start:word_end])[-4096:]
        header = len(raw) | (len(block) << 13) | ((start & 3) << 26) | (mode << 28)
        output += struct.pack("<I", header) + (bytes(start & 3) if mode != 1 else b"") + block
        output += bytes((-len(output)) & 3)
        if frame_report is not None:
            frame_report.append(
                dict(source_offset=start, raw_bytes=len(raw), stored_bytes=len(block), mode=mode)
            )
    return bytes(output)
