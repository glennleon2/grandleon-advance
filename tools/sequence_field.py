"""Capture a C3 Mode 1 overlay while leaving the two room planes live."""

import struct

from snes_frame_converter import Converter, H, black_row, gba4, span, window_masked


class FieldOverlay(Converter):
    # Field chars are in blocks 0/1 and its maps are in screen blocks 28-31.
    # Keep the overlay and its colours in the field's effects/UI reserve.
    char_base, map_block, palette_bank = 0x8000, 27, 15

    def __init__(self):
        super().__init__()
        self.set_layout(False)
        self.bg3 = None

    def background(self, fr, regs):
        base = (regs[0x0C] & 15) << 13
        screen = (regs[9] & 0xFC) << 9
        if regs[9] & 3 or regs[5] & 0x40:
            raise ValueError("C3 overlay requires a 32x32 map of 8x8 tiles")
        # Cache the source bytes so unchanged art costs no map/tile work.
        key = fr.vram[base : base + 0x4000], fr.vram[screen : screen + 0x800]
        if key == self.bg3:
            return {}
        self.bg3 = key
        chunks, slots, cells = {}, {}, []
        palettes = sorted({entry >> 10 & 7 for (entry,) in struct.iter_unpack("<H", key[1])})
        if len(palettes) > 4:
            raise ValueError("C3 overlay exceeds the reserved palette bank")
        self.colors = palettes
        for (entry,) in struct.iter_unpack("<H", key[1]):
            tile = entry & 1023
            row = palettes.index(entry >> 10 & 7) * 4
            slot = slots.get((tile, row))
            if slot is None:
                slot = len(slots)
                slots[tile, row] = slot
                pixels = self.pixels(fr.vram, base + tile * 16, 2)
                chunks[self.char_base // 32 + slot] = self.pool.id(
                    gba4([color + row if color else 0 for color in pixels])
                )
            cells.append(slot | ((entry >> 14) << 10) | self.palette_bank << 12)
        if len(slots) * 32 > self.map_block * 2048 - self.char_base:
            raise ValueError("C3 overlay tiles overlap its map")
        for i in range(0, len(cells), 16):
            chunks[self.map_block * 64 + i // 16] = self.pool.id(
                struct.pack("<16H", *cells[i : i + 16])
            )
        return {chunk: pid for chunk, pid in chunks.items() if self.vram.get(chunk) != pid}

    @staticmethod
    def row(line, top):
        r = line["regs"]

        # Two room planes stay in place. These masks use SNES layer numbers
        # until the player maps them onto the native field's layer plan.
        def mask(in1, in2):
            shown = (r[0x2C] | r[0x2D]) & 0x17
            for layer in (0, 1, 2, 4):
                if (r[0x2E] | r[0x2F]) >> layer & 1 and window_masked(r, layer, in1, in2):
                    shown &= ~(1 << layer)
            return shown | 0x20

        x, y = line["scroll"][2]
        row = list(black_row())
        row[0] = 0x7840  # BG3, OBJ, both windows, 1D OBJ tiles.
        row[3] = (2 << 2 | FieldOverlay.map_block << 8) << 16
        row[7] = ((x + 8) & 255) | ((y + top) & 255) << 16
        # WIN0 wins overlaps. The source's second window masks the room
        # independently of window 1's distortion bounds.
        row[16] = span(r[0x28], r[0x29]) | span(r[0x26], r[0x27]) << 16
        row[18] = mask(True, True) | mask(True, False) << 8 | mask(False, False) << 16
        size = r[6] >> 4
        row[19] = (size * 0x11) if r[6] & 1 else 0
        row[20] = ((r[0x31] & 3) | 0x40 | (r[0x2D] & 3) << 8) | 0x08080000
        row[21] = 15 - (r[0] & 15)  # Room brightness for the player's palette.
        return tuple(row)

    def convert(self, fr, src, bottom, audio, offset=0, dark=()):
        self.offset = offset
        self.frame_index += 1
        lines = [fr.lines[y + 1] for y in src]
        regs = lines[H // 2]["regs"]
        chunks, palette, bands = {}, [0] * 512, []
        rows = [black_row()] * H
        if not regs[0] & 0x80 and regs[0] & 15 and regs[5] & 7 == 1:
            chunks = self.background(fr, regs)
            rows = [self.row(line, src[0]) for line in lines]
            bands = [
                dict(regs=regs, lines=range(H), obj_priority=(3, 2, 1, 0), added_priority=3, mode=1)
            ]
            colors = self.palettes(fr, bands[0], False, lines)
            for bank, source in enumerate(self.colors):
                start = self.palette_bank * 16 + bank * 4
                palette[start + 1 : start + 4] = colors[source * 4 + 1 : source * 4 + 4]
            palette[256:] = colors[256:]
            if any(row[18:] != rows[0][18:] for row in rows):
                raise ValueError("C3 field overlay changes layer masks within a frame")
        return self.emit_frame(chunks, palette, self.sprites(fr, src, bands, chunks), rows, audio)
