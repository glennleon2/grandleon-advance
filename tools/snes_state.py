"""Read PPU, DMA and memory blocks from a SNES9x 1.63 libretro save state.

The layout follows snapshot.cpp at libretro/snes9x fae2fea (the pinned oracle):
each block is ``NAM:%06d:`` followed by its fields, with multibyte integers stored
big-endian. FIL is the core's register shadow ($2100-$21FF, $4200-$43FF writes).
"""

from __future__ import annotations

import struct

_BG = [("SCBase", 2), ("HOffset", 2), ("VOffset", 2), ("BGSize", 1), ("NameBase", 2), ("SCSize", 2)]
_PPU = (
    [
        ("VMA.High", 1),
        ("VMA.Increment", 1),
        ("VMA.Address", 2),
        ("VMA.Mask1", 2),
        ("VMA.FullGraphicCount", 2),
        ("VMA.Shift", 2),
        ("WRAM", 4),
    ]
    + [(f"BG{n}.{name}", size) for n in range(4) for name, size in _BG]
    + [
        ("BGMode", 1),
        ("BG3Priority", 1),
        ("CGFLIP", 1),
        ("CGFLIPRead", 1),
        ("CGADD", 1),
        ("CGSavedByte", 1),
        ("CGDATA", -512),
    ]
    + [
        (f"OBJ{n}.{name}", size)
        for n in range(128)
        for name, size in [
            ("HPos", 2),
            ("VPos", 2),
            ("HFlip", 1),
            ("VFlip", 1),
            ("Name", 2),
            ("Priority", 1),
            ("Palette", 1),
            ("Size", 1),
        ]
    ]
    + [
        ("OBJThroughMain", 1),
        ("OBJThroughSub", 1),
        ("OBJAddition", 1),
        ("OBJNameBase", 2),
        ("OBJNameSelect", 2),
        ("OBJSizeSelect", 1),
        ("OAMAddr", 2),
        ("SavedOAMAddr", 2),
        ("OAMPriorityRotation", 1),
        ("OAMFlip", 1),
        ("OAMReadFlip", 1),
        ("OAMTileAddress", 2),
        ("OAMWriteRegister", 2),
        ("OAMData", -544),
        ("FirstSprite", 1),
        ("LastSprite", 1),
        ("HTimerEnabled", 1),
        ("VTimerEnabled", 1),
        ("HTimerPosition", 2),
        ("VTimerPosition", 2),
        ("IRQHBeamPos", 2),
        ("IRQVBeamPos", 2),
        ("HBeamFlip", 1),
        ("VBeamFlip", 1),
        ("HBeamPosLatched", 2),
        ("VBeamPosLatched", 2),
        ("GunHLatch", 2),
        ("GunVLatch", 2),
        ("HVBeamCounterLatched", 1),
        ("Mode7HFlip", 1),
        ("Mode7VFlip", 1),
        ("Mode7Repeat", 1),
        ("MatrixA", 2),
        ("MatrixB", 2),
        ("MatrixC", 2),
        ("MatrixD", 2),
        ("CentreX", 2),
        ("CentreY", 2),
        ("M7HOFS", 2),
        ("M7VOFS", 2),
        ("Mosaic", 1),
        ("MosaicStart", 1),
        ("BGMosaic", -4),
        ("Window1Left", 1),
        ("Window1Right", 1),
        ("Window2Left", 1),
        ("Window2Right", 1),
        ("RecomputeClipWindows", 1),
    ]
    + [
        (f"Clip{n}.{name}", 1)
        for n in range(6)
        for name in ("Counts", "Logic", "W1Enable", "W2Enable", "W1Inside", "W2Inside")
    ]
    + [
        ("ForcedBlanking", 1),
        ("FixedColourRed", 1),
        ("FixedColourGreen", 1),
        ("FixedColourBlue", 1),
        ("Brightness", 1),
        ("ScreenHeight", 2),
        ("Need16x8Mulitply", 1),
        ("BGnxOFSbyte", 1),
        ("M7byte", 1),
        ("HDMA", 1),
        ("HDMAEnded", 1),
        ("OpenBus1", 1),
        ("OpenBus2", 1),
        ("VRAMReadBuffer", 2),
    ]
)
_DMA = [
    ("ReverseTransfer", 1),
    ("HDMAIndirectAddressing", 1),
    ("UnusedBit43x0", 1),
    ("AAddressFixed", 1),
    ("AAddressDecrement", 1),
    ("TransferMode", 1),
    ("BAddress", 1),
    ("AAddress", 2),
    ("ABank", 1),
    ("IndirectAddress", 2),
    ("IndirectBank", 1),
    ("Address", 2),
    ("Repeat", 1),
    ("LineCount", 1),
    ("UnknownByte", 1),
    ("DoTransfer", 1),
]
_SIGNED = {"MatrixA", "MatrixB", "MatrixC", "MatrixD", "CentreX", "CentreY", "M7HOFS", "M7VOFS"}


def blocks(state: bytes) -> dict[str, bytes]:
    """Split a serialized state into its named blocks."""
    if not state.startswith(b"#!s9xsnp:"):
        raise ValueError("not a SNES9x snapshot")
    pos = state.index(b"\n") + 1
    out = {}
    while pos + 11 <= len(state):
        name = state[pos : pos + 3].decode("ascii", "replace")
        if state[pos + 3 : pos + 4] != b":":
            break
        digits = state[pos + 4 : pos + 10]
        size = int.from_bytes(digits[2:6], "big") if digits.startswith(b"--") else int(digits)
        out[name] = state[pos + 11 : pos + 11 + size]
        pos += 11 + size
    return out


def _fields(data: bytes, layout) -> dict:
    values, pos = {}, 0
    for name, size in layout:
        if size < 0:
            values[name] = data[pos : pos - size]
            pos -= size
            continue
        raw = data[pos : pos + size]
        values[name] = int.from_bytes(raw, "big", signed=name.split(".")[-1] in _SIGNED)
        pos += size
    if pos != len(data):
        raise ValueError(f"snapshot layout mismatch: parsed {pos} of {len(data)} bytes")
    return values


class SnesState:
    """Decoded view of one frame's PPU, DMA, VRAM, WRAM and register shadow."""

    def __init__(self, state: bytes):
        b = blocks(state)
        self.ppu = _fields(b["PPU"], _PPU)
        dma = _fields(b["DMA"], [(f"{n}.{k}", s) for n in range(8) for k, s in _DMA])
        self.dma = [{k: dma[f"{n}.{k}"] for k, _ in _DMA} for n in range(8)]
        self.vram = b["VRA"]
        self.wram = b["RAM"]
        self.fill = b["FIL"]
        raw = self.ppu["CGDATA"]
        self.cgram = list(struct.unpack(">256H", raw))
        self.oam = self.ppu["OAMData"]

    def reg(self, address: int) -> int:
        """Last value written to an I/O register ($2100-$21FF or $4200-$43FF)."""
        return self.fill[address & 0x7FFF]
