"""Decode the retained FF24 display stream for differential verification only."""

import struct
from storage_codec import decode_words

PACKET_LENGTH_MASK = 8191
PACKET_IDLE_MODE = 3


def packet_end(header, start):
    """End of one packet, including the word alignment of the next header."""
    mode = header >> 28 & 3
    if mode == PACKET_IDLE_MODE:
        return start + 4
    payload = header >> 13 & PACKET_LENGTH_MASK
    if mode != 1:
        payload += header >> 26 & 3
    return (start + 4 + payload + 3) & ~3


def packets(data):
    at = 0
    history = []
    logical_offset = 0
    while at < len(data):
        head = struct.unpack_from("<I", data, at)[0]
        size = head & 8191
        n = head >> 13 & 8191
        offset = head >> 26 & 3
        mode = head >> 28 & 3
        at += 4
        if mode == PACKET_IDLE_MODE:
            if not size or n or offset:
                raise ValueError("Invalid idle-run packet")
            for _ in range(size):
                history = (history + [0])[-4096:]
                yield b"\0", logical_offset
                logical_offset = (logical_offset + 1) & 3
            continue
        if mode == 1:
            words = decode_words(data[at : at + n], (size + offset + 3) // 4, history)
            block = struct.pack("<" + "I" * len(words), *words)
        else:
            block = data[at : at + offset + size]
            block += bytes(-len(block) & 3)
            words = struct.unpack("<" + "I" * (len(block) // 4), block)
            at += offset
        history = [] if mode == 2 else (history + list(words))[-4096:]
        at = (at + n + 3) & ~3
        yield block[offset : offset + size], offset
        logical_offset = (offset + size) & 3


def frames(data):
    rows = None
    for raw, offset in packets(data):
        at = 0
        audio = []
        chunks = []
        oam = []
        while at < len(raw):
            op = raw[at]
            at += 1
            if op == 0:
                break
            if op == 1:
                n = struct.unpack_from("<H", raw, at)[0]
                at += 2
                chunks.extend(struct.unpack_from("<HIH", raw, at + i * 8) for i in range(n))
                at += n * 8
            elif op == 2:
                at += 4 + struct.unpack_from("<H", raw, at + 2)[0] * 2
            elif op == 3:
                n = raw[at]
                at += 1
                oam.extend(struct.unpack_from("<BHHH", raw, at + i * 7) for i in range(n))
                at += n * 7
            elif op == 5:
                audio.append(tuple(raw[at : at + 4]))
                at += 4
            elif op == 4:
                at = ((at + offset + 3) & ~3) - offset
                header, *base = struct.unpack_from("<23I", raw, at)
                at += 92
                first, width, count = header & 255, header >> 8 & 255, header >> 16
                rows = [base]
                for _ in range(count):
                    h = struct.unpack_from("<I", raw, at)[0]
                    at += 4
                    row = rows[-1][:]
                    for i in range(width):
                        if h >> (8 + i) & 1:
                            row[first + i] = struct.unpack_from("<I", raw, at)[0]
                            at += 4
                    rows.extend([row] * (h & 255))
                if not count:
                    rows *= 161
                assert len(rows) == 161
            else:
                raise ValueError(op)
        yield dict(rows=rows, audio=audio, chunks=chunks, oam=oam)


if __name__ == "__main__":
    from pathlib import Path

    data = Path("build/generated/seq_stream_24.bin").read_bytes()
    for i, f in enumerate(frames(data)):
        if i in (0, 22, 23, 28, 29, 100, 120, 300, 900, 1195, 1200, 1700, 1733, 1734):
            print(
                i,
                "raster",
                f["rows"][0],
                "chunks",
                len(f["chunks"]),
                "oam",
                len(f["oam"]),
                "audio",
                f["audio"],
            )
