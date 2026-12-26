"""Exact sequence packet decoding, removal of unreferenced upload tiles and
sharing of repeated tile stretches between upload runs."""

import struct
from lavos_stream_reference import PACKET_IDLE_MODE, PACKET_LENGTH_MASK, packet_end, packets
from stream_storage import stream_frames, encode_stream
from stream_relative_raster import OP_CHUNKS, OP_RASTER, OP_RASTER_RELATIVE, _skip, raster_end


def unpack(data):
    out = bytearray()
    for raw, offset in packets(data):
        assert len(out) & 3 == offset
        out.extend(raw)
    return bytes(out)


def compact_empty_packets(data):
    """Collapse consecutive no-op frames, keeping one history word per frame."""
    at = idle = 0
    output = bytearray()
    while at < len(data):
        (header,) = struct.unpack_from("<I", data, at)
        end = packet_end(header, at)
        mode = header >> 28 & 3
        size = header & PACKET_LENGTH_MASK
        stored = header >> 13 & PACKET_LENGTH_MASK
        offset = header >> 26 & 3
        if mode == 0 and size == stored == 1 and data[at + 4 + offset] == 0:
            idle += 1
            if idle == PACKET_LENGTH_MASK:
                output.extend(struct.pack("<I", PACKET_IDLE_MODE << 28 | idle))
                idle = 0
        else:
            if idle:
                output.extend(struct.pack("<I", PACKET_IDLE_MODE << 28 | idle))
                idle = 0
            output.extend(data[at:end])
        at = end
    if idle:
        output.extend(struct.pack("<I", PACKET_IDLE_MODE << 28 | idle))
    return bytes(output)


def uploads(data):
    """Yield byte offsets of pool indices without changing frame alignment."""
    for start, end in stream_frames(data):
        at = start
        while at < end:
            op = data[at]
            if op == 1:
                (count,) = struct.unpack_from("<H", data, at + 1)
                at += 3
                for _ in range(count):
                    _, index, length = struct.unpack_from("<HIH", data, at)
                    yield at + 2, index, length
                    at += 8
            elif op in (OP_RASTER, OP_RASTER_RELATIVE):
                at = raster_end(data, at)
            else:
                at = _skip(data, at)


def prune_pool(encoded, pool):
    raw = {key: unpack(data) for key, data in encoded.items()}
    used = set()
    for data in raw.values():
        for _, index, length in uploads(data):
            assert (index + length) * 32 <= len(pool)
            used.update(range(index, index + length))
    old_ids = sorted(used)
    mapping = {old: new for new, old in enumerate(old_ids)}
    compact = b"".join(pool[i * 32 : (i + 1) * 32] for i in old_ids)
    for key, data in raw.items():
        revised = bytearray(data)
        for at, index, length in uploads(data):
            target = mapping[index]
            assert all(mapping[index + i] == target + i for i in range(length))
            assert (
                pool[index * 32 : (index + length) * 32]
                == compact[target * 32 : (target + length) * 32]
            )
            struct.pack_into("<I", revised, at, target)
        packed = encode_stream(revised, set(), max_frame=8188)
        assert unpack(packed) == revised
        encoded[key] = packed
    return compact, dict(
        before_bytes=len(pool),
        after_bytes=len(compact),
        saved_bytes=len(pool) - len(compact),
        upload_bytes_exact=True,
    )


TILE_BYTES = 32
CHUNK_ENTRY = struct.Struct("<HIH")


class PoolSharing:
    """A pool in which a run of tiles may name stretches stored for other runs.

    A run that repeats at least `min_shared` tiles already stored elsewhere
    uploads them from there, as a run of its own; shorter repeats are stored
    again, since every extra run is one more VBlank copy. Runs in the frames
    of `whole` (playback catch-up and tight frames) stay one run each.
    """

    def __init__(self, pool, streams, whole, min_shared=16):
        tiles = [pool[at : at + TILE_BYTES] for at in range(0, len(pool), TILE_BYTES)]
        first = {}
        self.canonical = [first.setdefault(tile, index) for index, tile in enumerate(tiles)]
        runs, kept_whole = set(), set()
        for selector, data in streams.items():
            for frame, index, length in self.upload_runs(data):
                run = tuple(self.canonical[index : index + length])
                runs.add(run)
                if frame in whole.get(selector, ()):
                    kept_whole.add(run)
        self.layout, self.places, self.pieces = [], {}, {}
        order = sorted(kept_whole, key=lambda run: (-len(run), run))
        order += sorted(runs - kept_whole, key=lambda run: (-len(run), run))
        for run in order:
            self.pieces[run] = self.place(run, run in kept_whole, min_shared)
        self.pool = b"".join(tiles[index] for index in self.layout)

    @staticmethod
    def upload_runs(data):
        import bisect

        starts = [start for start, _ in stream_frames(data)]
        for at, index, length in uploads(data):
            yield bisect.bisect_right(starts, at) - 1, index, length

    def longest(self, run, at):
        best = (0, 0)
        for start in self.places.get(run[at], ()):
            length = 0
            while (
                at + length < len(run)
                and start + length < len(self.layout)
                and self.layout[start + length] == run[at + length]
            ):
                length += 1
            if length > best[0]:
                best = (length, start)
        return best

    def store(self, tiles):
        start = len(self.layout)
        for tile in tiles:
            self.places.setdefault(tile, []).append(len(self.layout))
            self.layout.append(tile)
        return start

    def place(self, run, whole, min_shared):
        length, start = self.longest(run, 0)
        if length == len(run):
            return [(start, length)]
        if whole:
            return [(self.store(run), len(run))]
        pieces, at = [], 0
        while at < len(run):
            length, start = self.longest(run, at)
            if length < min_shared:
                end = at + 1
                while end < len(run) and self.longest(run, end)[0] < min_shared:
                    end += 1
                start, length = self.store(run[at:end]), end - at
            if pieces and pieces[-1][0] + pieces[-1][1] == start:
                pieces[-1] = (pieces[-1][0], pieces[-1][1] + length)
            else:
                pieces.append((start, length))
            at += length
        return pieces

    def rewrite_chunks(self, command, _frame):
        (count,) = struct.unpack_from("<H", command, 1)
        entries = []
        for number in range(count):
            chunk, index, length = CHUNK_ENTRY.unpack_from(command, 3 + number * CHUNK_ENTRY.size)
            for start, size in self.pieces[tuple(self.canonical[index : index + length])]:
                entries.append(CHUNK_ENTRY.pack(chunk, start, size))
                chunk += size
        return bytes((OP_CHUNKS,)) + struct.pack("<H", len(entries)) + b"".join(entries)

    def apply(self, data, original_pool):
        """The stream with its uploads renamed to this pool; every run still
        writes the same bytes to the same VRAM chunks."""
        from stream_oam import rewrite

        revised = rewrite(data, self.rewrite_chunks, ops=(OP_CHUNKS,))
        before = [
            (chunk, original_pool[index * TILE_BYTES : (index + length) * TILE_BYTES])
            for chunk, index, length in chunk_runs(data)
        ]
        after = [
            (chunk, self.pool[index * TILE_BYTES : (index + length) * TILE_BYTES])
            for chunk, index, length in chunk_runs(revised)
        ]
        if joined_uploads(before) != joined_uploads(after):
            raise ValueError("Shared pool changes an upload")
        return revised

    def extra_runs(self, streams):
        return sum(
            len(self.pieces[tuple(self.canonical[index : index + length])]) - 1
            for data in streams
            for _, index, length in uploads(data)
        )


def chunk_runs(data):
    for at, index, length in uploads(data):
        (chunk,) = struct.unpack_from("<H", data, at - 2)
        yield chunk, index, length


def joined_uploads(runs):
    """Upload runs as (first chunk, bytes), joining runs that continue each other."""
    joined = []
    for chunk, payload in runs:
        if joined and joined[-1][0] + len(joined[-1][1]) // TILE_BYTES == chunk:
            joined[-1] = (joined[-1][0], joined[-1][1] + payload)
        else:
            joined.append((chunk, payload))
    return joined
