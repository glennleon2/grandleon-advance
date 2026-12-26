"""Shared access to the verified .sfc dump and helpers for generated C arrays.

Importing this module also makes the codecs in third_party/belthasar importable.
"""

from __future__ import annotations

import hashlib
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "third_party" / "belthasar" / "assets"))
from roms import SHA256, snes_rom

ROM_SHA256 = SHA256[".sfc"]
ROM_SHA1 = "de5822f4f2f7a55acb8926d4c0eaa63d5d989312"
ROM_SIZE = 4194304


def read_rom(path: Path | None = None) -> bytes:
    """Read and verify the .sfc dump, found by its hash unless a path is given."""
    data = (path or snes_rom()).read_bytes()
    if len(data) == ROM_SIZE + 512:
        data = data[512:]
    digest = hashlib.sha256(data).hexdigest()
    if len(data) != ROM_SIZE or digest != ROM_SHA256:
        raise ValueError(
            f"Unsupported ROM: expected headerless USA SHA256 {ROM_SHA256}; got {len(data)} bytes, {digest}"
        )
    if hashlib.sha1(data).hexdigest() != ROM_SHA1 or zlib.crc32(data) != 0x2D206BF7:
        raise ValueError("ROM verification disagrees with USA SHA1/CRC32")
    return data


def bgr555(rgb) -> int:
    return (rgb[0] >> 3) | ((rgb[1] >> 3) << 5) | ((rgb[2] >> 3) << 10)


def rgb555(word: int) -> tuple[int, int, int]:
    return tuple(((word >> shift) & 31) * 255 // 31 for shift in (0, 5, 10))


def preview_rgb(pixels, palette) -> bytes:
    return bytes(channel for index in pixels for channel in rgb555(palette[index]))


def c_array(name: str, c_type: str, dimensions: str, values, columns=24) -> str:
    words = list(map(str, values))
    rows = ["    " + ",".join(words[i : i + columns]) for i in range(0, len(words), columns)]
    return (
        f"const {c_type} {name}{dimensions} __attribute__((aligned(4))) = {{\n"
        + ",\n".join(rows)
        + "\n};\n"
    )
