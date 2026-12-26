"""Original SNES display state for one frame, read from a SNES9x save state.

The oracle saves at the start of VBlank (V=225), before the next NMI. The CT
engines end each frame with an IRQ that forces blank and disables HDMA, so
INIDISP/HDMAEN come from each engine's WRAM shadow (found statically, see
docs/attract-demo.md). Everything else the PPU shows is in the register
shadow, OAM, CGRAM and VRAM. HDMA tables are walked here to give the value of
every register on every visible line.
"""

from __future__ import annotations

from snes_state import SnesState

# NMI vector trampoline target ($0500 JML) -> (INIDISP shadow, HDMAEN shadow).
# A shadow of 0 means forced blank. None: the register shadow is current.
ENGINE_SHADOWS = {
    0xC0EA63: (0x0119, 0x0128),  # field: C0/EC42..EC56 after the line-211 IRQ
    0xC308B3: (0x038D, 0x038C),  # title, credits, Mode 7/2 scenes: C3/08FD
    0xD1E77C: (0xBB00, "all"),  # battle: CD/0ABF enables all eight channels
    0xD1F4C0: (0x0045, None),  # battle transition: D1/F4E9
    0xC2015E: (None, None),  # world map/special scenes: no blanking IRQ
    0xC30548: ("blank", None),  # loader: C3/0529 forces blank every frame
}
BATTLE_ENGINES = (0xD1E77C, 0xD1F4C0)
BATTLE_NMI = 0xD1E77C
BATTLE_WINDOW_CHANNEL = 7
BATTLE_WINDOW_BUFFER_FLAG = 0x7C
BATTLE_WINDOW_TABLES = (0xC9A2, 0xC9CF)  # CD:0B0F and CD:0B08, by $7C bit 0

# Bytes written per HDMA unit for each transfer mode, as B-bus offsets.
_UNITS = {
    0: (0,),
    1: (0, 1),
    2: (0, 0),
    3: (0, 0, 1, 1),
    4: (0, 1, 2, 3),
    5: (0, 1, 0, 1),
    6: (0, 0),
    7: (0, 0, 1, 1),
}


def engine(state: SnesState) -> int:
    w = state.wram
    if w[0x500] != 0x5C:
        return 0
    return w[0x501] | w[0x502] << 8 | w[0x503] << 16


def read(state: SnesState, rom: bytes, bank: int, address: int) -> int:
    """One byte of the HiROM CPU address space (WRAM and ROM only)."""
    address &= 0xFFFF
    if bank in (0x7E, 0x7F):
        return state.wram[(bank - 0x7E) << 16 | address]
    if (bank & 0x7F) < 0x40 and address < 0x2000:
        return state.wram[address]
    if (bank & 0x7F) < 0x40 and address < 0x8000:
        return 0
    return rom[((bank & 0x3F) << 16 | address) % len(rom)]


class Frame:
    """Registers per line for lines 0..223 plus the frame's OAM/CGRAM/VRAM."""

    def __init__(self, state: SnesState, rom: bytes, previous: SnesState | None):
        self.state = state
        self.vram = state.vram
        self.cgram = list(state.cgram)
        self.oam = state.oam
        self.engine = engine(state)
        p = state.ppu
        fill = state.fill
        regs = bytearray(fill[0x2100:0x2140])
        shadows = ENGINE_SHADOWS.get(self.engine, (None, None))
        source = previous or state
        inidisp, hdmaen = shadows
        if previous and self.engine in BATTLE_ENGINES:
            # The vector changes after the last NMI. At the handoff the
            # displayed frame still has the outgoing engine's brightness.
            inidisp = ENGINE_SHADOWS.get(engine(previous), shadows)[0]
        if inidisp == "blank":
            regs[0] = 0x80
        elif inidisp is not None:
            value = source.wram[inidisp]
            regs[0] = value if value else 0x80
        else:
            regs[0] = (0x80 if p["ForcedBlanking"] else 0) | p["Brightness"]
        if hdmaen == "all":
            self.hdmaen = 0xFF
        elif hdmaen is not None:
            self.hdmaen = source.wram[hdmaen]
        else:
            self.hdmaen = fill[0x420C]
        # Scroll and Mode 7 registers are write-twice: use the PPU's decoded values.
        self.scroll = [[p[f"BG{n}.HOffset"], p[f"BG{n}.VOffset"]] for n in range(4)]
        self.m7 = [
            p["MatrixA"],
            p["MatrixB"],
            p["MatrixC"],
            p["MatrixD"],
            p["CentreX"],
            p["CentreY"],
            p["M7HOFS"],
            p["M7VOFS"],
        ]
        self.fixed = [p["FixedColourRed"], p["FixedColourGreen"], p["FixedColourBlue"]]
        self.battle_window_table = None
        if self.engine == BATTLE_NMI:
            # CD:0AEE, run by every battle NMI, makes channel 7 the window
            # HDMA. Main code may reuse channel 7 for a VRAM DMA before the
            # capture, so rebuild the NMI's setup from the $7C buffer bit
            # that NMI read.
            flip = source.wram[BATTLE_WINDOW_BUFFER_FLAG] & 1
            self.battle_window_table = BATTLE_WINDOW_TABLES[flip]
        self.lines = []
        self._hdma(rom, regs)

    def _hdma(self, rom, regs):
        """Walk every enabled HDMA table from the top of the frame."""
        state = self.state
        channels = []
        for n in range(8):
            if not self.hdmaen >> n & 1:
                continue
            # SNES9x keeps $43x0-$43x7 in its DMA structures, not the register shadow.
            d = state.dma[n]
            if n == BATTLE_WINDOW_CHANNEL and self.battle_window_table is not None:
                d = dict(
                    TransferMode=4,
                    HDMAIndirectAddressing=1,
                    BAddress=0x26,
                    ABank=0x7E,
                    AAddress=self.battle_window_table,
                    IndirectBank=0x7E,
                )
            channels.append(
                dict(
                    mode=d["TransferMode"],
                    indirect=bool(d["HDMAIndirectAddressing"]),
                    b=d["BAddress"],
                    bank=d["ABank"],
                    table=d["AAddress"],
                    ibank=d["IndirectBank"],
                    left=0,
                    repeat=False,
                    data=0,
                    done=False,
                    first=True,
                )
            )
        scroll = [list(s) for s in self.scroll]
        m7 = list(self.m7)
        fixed = list(self.fixed)
        latch = {"bg": 0, "m7": 0, "cg": None, "cgaddr": 0}
        cgram = self.cgram
        line_cgram = {}
        for y in range(224):
            for ch in channels:
                if ch["done"]:
                    continue
                if ch["left"] == 0:
                    count = read(state, rom, ch["bank"], ch["table"])
                    ch["table"] += 1
                    if count == 0:
                        ch["done"] = True
                        continue
                    ch["repeat"] = bool(count & 0x80)
                    ch["left"] = (count & 0x7F) or 0x80
                    if ch["indirect"]:
                        ch["data"] = (
                            read(state, rom, ch["bank"], ch["table"])
                            | read(state, rom, ch["bank"], ch["table"] + 1) << 8
                        )
                        ch["table"] += 2
                    ch["first"] = True
                if ch["first"] or ch["repeat"]:
                    for offset in _UNITS[ch["mode"]]:
                        if ch["indirect"]:
                            value = read(state, rom, ch["ibank"], ch["data"])
                            ch["data"] += 1
                        else:
                            value = read(state, rom, ch["bank"], ch["table"])
                            ch["table"] += 1
                        self._write(
                            0x2100 + ((ch["b"] + offset) & 0xFF),
                            value,
                            regs,
                            scroll,
                            m7,
                            fixed,
                            latch,
                            cgram,
                            line_cgram,
                            y,
                        )
                ch["first"] = False
                ch["left"] -= 1
            self.lines.append(
                dict(
                    regs=bytes(regs),
                    scroll=[tuple(s) for s in scroll],
                    m7=tuple(m7),
                    fixed=tuple(fixed),
                )
            )
        self.line_cgram = line_cgram

    @staticmethod
    def _write(address, value, regs, scroll, m7, fixed, latch, cgram, line_cgram, y):
        if 0x210D <= address <= 0x2114:
            index = address - 0x210D
            bg, axis = index >> 1, index & 1
            if address in (0x210D, 0x210E):
                # BG1 shares these with Mode 7 scroll.
                m7[6 + axis] = (value << 8 | latch["m7"]) & 0x1FFF
                if m7[6 + axis] & 0x1000:
                    m7[6 + axis] -= 0x2000
                latch["m7"] = value
            # Match the pinned SNES9x core's scroll latch for both axes.
            # Mixing in the old horizontal word drops the new pixel's low bits.
            scroll[bg][axis] = (value << 8 | latch["bg"]) & 0x3FF
            latch["bg"] = value
        elif 0x211B <= address <= 0x2120:
            index = address - 0x211B
            word = value << 8 | latch["m7"]
            latch["m7"] = value
            if index < 4:
                m7[index] = word - 0x10000 if word & 0x8000 else word
            else:
                word &= 0x1FFF
                m7[index] = word - 0x2000 if word & 0x1000 else word
        elif address == 0x2121:
            latch["cgaddr"] = value * 2
        elif address == 0x2122:
            a = latch["cgaddr"]
            if a & 1:
                index = a >> 1
                cgram[index] = (value << 8 | latch["cg"]) & 0x7FFF
                line_cgram.setdefault(y, {})[index] = cgram[index]
            else:
                latch["cg"] = value
            latch["cgaddr"] = (a + 1) & 0x1FF
        elif address == 0x2132:
            amount = value & 31
            for bit in range(3):
                if value & (0x20 << bit):
                    fixed[bit] = amount
        elif 0x2100 <= address < 0x2140:
            regs[address - 0x2100] = value
