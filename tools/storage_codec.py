"""Deterministic LZ4 blocks, optionally referencing a preceding byte dictionary.

The block format follows lz4/lz4 doc/lz4_Block_format.md. No media conversion,
palette change or quantization is involved. The encoder is build-time only.
"""

from __future__ import annotations

from array import array
import struct
import zlib

# CT_PACKET_* in src/storage/storage_packet.h.
METHOD_LZ4 = 0x50
METHOD_LZ4_WORDS = 0x54
METHOD_DEFLATE = 0x60


class Encoder:
    def __init__(self, data, history=65535, attempts=64):
        self.data = bytes(data)
        self.history = history
        self.attempts = attempts
        self.heads = {}
        self.previous = array("i", [-1]) * len(data)
        self.floor = 0

    def reset(self, at):
        self.heads.clear()
        self.floor = at

    def encode(self, start=0, end=None):
        data = self.data
        end = len(data) if end is None else end
        out = bytearray()
        at = anchor = start

        def extension(length):
            while length >= 255:
                out.append(255)
                length -= 255
            out.append(length)

        def remember(position):
            if position + 4 <= len(data):
                key = data[position : position + 4]
                self.previous[position] = self.heads.get(key, -1)
                self.heads[key] = position

        while at <= end - 12:
            key = data[at : at + 4]
            candidate = self.heads.get(key, -1)
            floor = max(self.floor, start - self.history, at - 65535)
            count = distance = attempts = 0
            while candidate >= floor and attempts < self.attempts:
                length = 4
                # Keep the last five source bytes literal, as LZ4 requires.
                while at + length < end - 5 and data[candidate + length] == data[at + length]:
                    length += 1
                if length > count:
                    count, distance = length, at - candidate
                    if at + length == end - 5:
                        break
                candidate = self.previous[candidate]
                attempts += 1
            if count < 4:
                remember(at)
                at += 1
                continue
            literals = at - anchor
            out.append(min(literals, 15) << 4 | min(count - 4, 15))
            if literals >= 15:
                extension(literals - 15)
            out.extend(data[anchor:at])
            out.extend(distance.to_bytes(2, "little"))
            if count >= 19:
                extension(count - 19)
            for position in range(at, at + count):
                remember(position)
            at += count
            anchor = at
        literals = end - anchor
        out.append(min(literals, 15) << 4)
        if literals >= 15:
            extension(literals - 15)
        out.extend(data[anchor:end])
        for position in range(at, end):
            remember(position)
        return bytes(out)


def encode(data):
    return Encoder(data).encode()


def decode(block, size, history=b""):
    block = bytes(block)
    prefix = bytes(history)
    output = bytearray(prefix)
    at = 0

    def length(value):
        nonlocal at
        if value == 15:
            while True:
                if at >= len(block):
                    raise ValueError("Truncated LZ4 length")
                part = block[at]
                at += 1
                value += part
                if part != 255:
                    break
                if value > size:
                    raise ValueError("LZ4 length exceeds output")
        return value

    while at < len(block):
        token = block[at]
        at += 1
        count = length(token >> 4)
        if at + count > len(block) or len(output) - len(prefix) + count > size:
            raise ValueError("Invalid LZ4 literals")
        output.extend(block[at : at + count])
        at += count
        if at == len(block):
            if len(output) - len(prefix) != size:
                raise ValueError("Incomplete LZ4 output")
            return bytes(output[len(prefix) :])
        if at + 2 > len(block):
            raise ValueError("Truncated LZ4 offset")
        distance = int.from_bytes(block[at : at + 2], "little")
        at += 2
        count = length(token & 15) + 4
        if not distance or distance > len(output) or len(output) - len(prefix) + count > size:
            raise ValueError("Invalid LZ4 match")
        for _ in range(count):
            output.append(output[-distance])
    raise ValueError("Missing LZ4 final sequence")


class WordEncoder:
    """Sixteen decisions per flag word: literal u32 or 1..16-word reference.

    Both payload forms are halfword aligned. The runtime reconstructs aligned
    words directly, with a 4096-word preceding dictionary.
    """

    def __init__(self, words):
        self.words = words
        self.heads = {}
        self.previous = array("i", [-1]) * len(words)
        self.floor = 0

    def reset(self, at):
        self.heads.clear()
        self.floor = at

    def encode(self, start, end):
        out = bytearray()
        at = start
        while at < end:
            flag_at = len(out)
            out += b"\0\0"
            flags = 0
            for bit in range(16):
                if at == end:
                    break
                candidate = self.heads.get(self.words[at], -1)
                count = distance = attempts = 0
                while candidate >= max(self.floor, at - 4096) and attempts < 32:
                    length = 1
                    while (
                        length < 16
                        and at + length < end
                        and self.words[candidate + length] == self.words[at + length]
                    ):
                        length += 1
                    if length > count:
                        count, distance = length, at - candidate
                        if length == 16:
                            break
                    candidate = self.previous[candidate]
                    attempts += 1
                consumed = count if count else 1
                if count:
                    flags |= 1 << bit
                    out += (((count - 1) << 12) | (distance - 1)).to_bytes(2, "little")
                else:
                    out += self.words[at].to_bytes(4, "little")
                for i in range(at, at + consumed):
                    self.previous[i] = self.heads.get(self.words[i], -1)
                    self.heads[self.words[i]] = i
                at += consumed
            out[flag_at : flag_at + 2] = flags.to_bytes(2, "little")
        return bytes(out)


def decode_words(block, count, history=()):
    prefix = list(history)
    words = prefix[:]
    at = 0
    while len(words) - len(prefix) < count:
        if at + 2 > len(block):
            raise ValueError("Truncated word flags")
        flags = int.from_bytes(block[at : at + 2], "little")
        at += 2
        for bit in range(16):
            if len(words) - len(prefix) == count:
                break
            if flags & (1 << bit):
                if at + 2 > len(block):
                    raise ValueError("Truncated word reference")
                token = int.from_bytes(block[at : at + 2], "little")
                at += 2
                n = (token >> 12) + 1
                distance = (token & 4095) + 1
                if distance > len(words) or len(words) - len(prefix) + n > count:
                    raise ValueError("Invalid word reference")
                for _ in range(n):
                    words.append(words[-distance])
            else:
                if at + 4 > len(block):
                    raise ValueError("Truncated word literal")
                words.append(int.from_bytes(block[at : at + 4], "little"))
                at += 4
    if at != len(block):
        raise ValueError("Trailing word data")
    return words[len(prefix) :]


def frame_packet(body, size, method):
    """Prefix a payload with the header src/storage/storage_packet.h describes."""
    return struct.pack("<II", len(body) + 4, size << 8 | method) + body


def lz4_packet(raw):
    """Store bytes as one LZ4 block."""
    block = encode(raw)
    if decode(block, len(raw)) != raw:
        raise ValueError("LZ4 round trip failed")
    return frame_packet(block, len(raw), METHOD_LZ4)


def deflate_packet(raw):
    """Store bytes as one raw DEFLATE block."""
    body = zlib.compress(raw, 9, wbits=-15)
    if zlib.decompress(body, wbits=-15) != raw:
        raise ValueError("DEFLATE round trip failed")
    return frame_packet(body, len(raw), METHOD_DEFLATE)
