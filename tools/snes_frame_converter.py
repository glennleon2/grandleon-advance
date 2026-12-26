"""Convert original cutscene frames to a GBA hardware display stream.

Each frame's PPU state (VRAM, CGRAM, OAM, registers and HDMA tables), taken
from the pinned SNES9x oracle, is translated to the GBA's own tile backgrounds,
affine background, sprites, windows and blending. The result is tiles, maps,
palettes, OAM and per-scanline register rows, never rendered pixels.
tools/extract_sequence_streams.py runs the oracle and stores the stream.
"""

from __future__ import annotations

import ctypes as C
import struct
from collections import Counter

from cloud_seams import seamless_texture, source_texture, tile_pixels
import port_font
from snes_oracle import SnesOracle
from snes_ppu import BATTLE_ENGINES, Frame
from snes_state import SnesState

W, H = 240, 160
CROP_X = 8
ROW_WORDS = 22  # GBA I/O 0x00-0x57, rewritten every HBlank
SUB_BACKDROP_FLASH_MIN = 1  # GBA brightness steps; see line_effects
DISPSTAT = 0x0008  # VBlank IRQ enable, as platform.c sets it
CHUNK_OBJ = 0x10000 // 32  # first 32-byte chunk of OBJ VRAM
OBJ_SIZES = {
    0: ((8, 8), (16, 16)),
    1: ((8, 8), (32, 32)),
    2: ((8, 8), (64, 64)),
    3: ((16, 16), (32, 32)),
    4: ((16, 16), (64, 64)),
    5: ((32, 32), (64, 64)),
    6: ((16, 32), (32, 64)),
    7: ((16, 32), (32, 32)),
}
GBA_SHAPE = {
    (8, 8): (0, 0),
    (16, 16): (0, 1),
    (32, 32): (0, 2),
    (64, 64): (0, 3),
    (16, 8): (1, 0),
    (32, 8): (1, 1),
    (32, 16): (1, 2),
    (64, 32): (1, 3),
    (8, 16): (2, 0),
    (8, 32): (2, 1),
    (16, 32): (2, 2),
    (32, 64): (2, 3),
}
BPP = {
    0: (2, 2, 2, 2),
    1: (4, 4, 2, 0),
    2: (4, 4, 0, 0),
    3: (8, 4, 0, 0),
    4: (8, 2, 0, 0),
    7: (8, 0, 0, 0),
}
# Front-to-back SNES layer order: ('B', bg, tile priority) or ('O', OBJ priority).
ORDER = {
    0: [
        ("O", 3),
        ("B", 0, 1),
        ("B", 1, 1),
        ("O", 2),
        ("B", 0, 0),
        ("B", 1, 0),
        ("O", 1),
        ("B", 2, 1),
        ("B", 3, 1),
        ("O", 0),
        ("B", 2, 0),
        ("B", 3, 0),
    ],
    1: [
        ("O", 3),
        ("B", 0, 1),
        ("B", 1, 1),
        ("O", 2),
        ("B", 0, 0),
        ("B", 1, 0),
        ("O", 1),
        ("B", 2, 1),
        ("O", 0),
        ("B", 2, 0),
    ],
    2: [("O", 3), ("B", 0, 1), ("O", 2), ("B", 1, 1), ("O", 1), ("B", 0, 0), ("O", 0), ("B", 1, 0)],
    7: [("O", 3), ("O", 2), ("O", 1), ("B", 0, 0), ("O", 0)],
}
ORDER[3] = ORDER[4] = ORDER[2]
# Sound commands the native sequencer understands (original $1E00 values).
AUDIO_COMMANDS = {0x10, 0x11, 0x14, 0x15, 0x80, 0x81, 0x82, 0x83, 0x88, 0xF0, 0xF1}
OP_END, OP_CHUNKS, OP_PALETTE, OP_OAM, OP_RASTER, OP_AUDIO = 0, 1, 2, 3, 4, 5
# Mystic Mountains ($0100 = $112): the camera scrolls down behind the two
# dinosaurs leading at the very top, then stops with them at line 35 and the
# rest of the cast down to line 191, more than one fixed window can show
# well. Here the window follows the cast instead (see follow_cast).
FOLLOW_CAST_LOCATIONS = {0x112}
FIELD_ENGINE = 0xC0EA63  # field NMI; $0100 is stale under the credits
FOLLOW_LOOKAHEAD = 32  # frames: rise before a sprite reaches the top
# Field, battle and title/credit engines blank the bottom from a V-IRQ.
IRQ_BLANK = {0xC0ECCC, 0xD1FE97, 0xC30529}


def decode(raw: bytes, bpp: int):
    """64 pixel indices of one planar SNES tile (2 or 4 bpp)."""
    out = []
    for y in range(8):
        planes = [raw[y * 2 + (p >> 1) * 16 + (p & 1)] for p in range(bpp)]
        for x in range(8):
            bit = 7 - x
            v = 0
            for p in range(bpp):
                v |= (planes[p] >> bit & 1) << p
            out.append(v)
    return out


def gba4(pixels) -> bytes:
    return bytes(pixels[i] | pixels[i + 1] << 4 for i in range(0, 64, 2))


def gba8(pixels) -> bytes:
    """A 256-colour tile: one byte per pixel, indexing the whole BG palette, which
    in modes 3 and 7 is the SNES CGRAM unchanged."""
    return bytes(pixels)


def span(left, right):
    """GBA WINxH for an inclusive SNES window cropped to the GBA screen."""
    left -= CROP_X
    right -= CROP_X
    if left > right or right < 0 or left >= W:
        return 0
    return max(0, left) << 8 | (min(W - 1, right) + 1)


def window_masked(regs, layer, in1, in2):
    """SNES window function for BG1-4 (0-3), OBJ (4) or the colour window (5)."""
    sel = regs[0x23 + layer // 2] >> ((layer & 1) * 4) & 15
    logic = (regs[0x2A] >> (layer * 2) & 3) if layer < 4 else (regs[0x2B] >> ((layer - 4) * 2) & 3)
    a = (in1 != bool(sel & 1)) if sel & 2 else None
    b = (in2 != bool(sel & 4)) if sel & 8 else None
    if a is None:
        return bool(b)
    if b is None:
        return a
    return (a or b, a and b, a != b, a == b)[logic]


def objects_on_main(regs, in1, in2):
    """Whether the main screen shows sprites here."""
    return bool(regs[0x2C] & 0x10) and not (regs[0x2E] & 0x10 and window_masked(regs, 4, in1, in2))


def objects_added(regs):
    """Whether the math adds sub-screen sprites onto a background.

    Sprites the main screen leaves out still show this way: the ending's
    fireworks and staff letters are lit onto the picture."""
    return bool(
        regs[0x30] & 2
        and regs[0x2D] & 0x10
        and not regs[0x2F] & 0x10
        and regs[0x31] & 0x0F
        and not regs[0x31] & 0x90
    )


def object_added_at(regs, x):
    """Whether a sprite pixel at SNES column x shows only through the math."""
    inside = [regs[0x26 + 2 * n] <= x <= regs[0x27 + 2 * n] for n in (0, 1)]
    return objects_added(regs) and not objects_on_main(regs, *inside)


def black_row():
    # No layers, backdrop darkened to black: GBA forced blank would show white.
    return (
        0,
        DISPSTAT,
        0,
        0,
        0,
        0,
        0,
        0,
        0x0100,
        0x01000000,
        0,
        0,
        0x0100,
        0x01000000,
        0,
        0,
        0,
        0x00A000A0,
        0,
        0,
        0x00E0,
        16,
    )


def sprite_list(oam, obsel):
    small, large = OBJ_SIZES[obsel >> 5]
    out = []
    for i in range(128):
        hi = oam[512 + i // 4] >> ((i & 3) * 2)
        x = oam[i * 4] | (hi & 1) << 8
        if x >= 256:
            x -= 512
        w, h = large if hi & 2 else small
        attr = oam[i * 4 + 3]
        out.append(
            dict(
                x=x,
                y=oam[i * 4 + 1],
                tile=oam[i * 4 + 2] | (attr & 1) << 8,
                w=w,
                h=h,
                pal=(attr >> 1) & 7,
                prio=(attr >> 4) & 3,
                hflip=bool(attr & 0x40),
                vflip=bool(attr & 0x80),
            )
        )
    return out


# Recorded SNES sequences use ASCII only, so the accented glyph is left out.
PORT_FONT = port_font.glyphs()[:96]
CREDITS_ENGINE = 0xC308B3


def text_char(engine, mode, n, entry):
    """The character an original text tile shows, for the two demo fonts."""
    tile = entry & 0x3FF
    if engine == CREDITS_ENGINE and mode == 0 and n == 0 and 1 <= tile <= 26:
        return chr(64 + tile)  # staff credits: A-Z at tiles 1-26
    if engine in BATTLE_ENGINES and mode == 1 and n == 2:
        code = tile - 0x100  # battle windows: CT text encoding
        if 0xA0 <= code <= 0xB9:
            return chr(ord("A") + code - 0xA0)
        if 0xBA <= code <= 0xD3:
            return chr(ord("a") + code - 0xBA)
        if 0xD4 <= code <= 0xDD:
            return chr(ord("0") + code - 0xD4)
        if 0x73 <= code <= 0x7C:  # HP/MP digits
            return chr(ord("0") + code - 0x73)
        if code == 0x5F:
            return ":"
    return None


def port_glyph(char, original, colours):
    """An 8x8 tile of the port's 5x7 glyph with its down-right shadow.

    The body takes the brightest colour the original glyph used, the shadow
    the palette's darkest, as render.c draws window text."""

    def light(c):
        return (c & 31) + (c >> 5 & 31) + (c >> 10 & 31)

    used = {v for v in original if v}
    if not used:
        return original
    body = max(used, key=lambda v: light(colours[v]))
    darker = [v for v in range(1, len(colours)) if light(colours[v]) < light(colours[body])]
    shadow = min(darker, key=lambda v: light(colours[v])) if darker else 0
    columns = PORT_FONT[ord(char) - 32]
    out = [0] * 64
    for c, bits in enumerate(columns):
        for r in range(8):
            if bits >> r & 1:
                out[r * 8 + 1 + c] = body
    for r in range(7, -1, -1):
        for x in range(7, -1, -1):
            if not out[r * 8 + x] and r and x and out[(r - 1) * 8 + x - 1] == body:
                out[r * 8 + x] = shadow
    return out


def place(src, y, height):
    """GBA lines that show SNES OBJ rows y..y+height-1, and the GBA top line."""
    hits = [g for g in range(H) if (src[g] - y) & 0xFF < height]
    if not hits:
        return 0, []
    return (hits[0] - ((src[hits[0]] - y) & 0xFF)) & 0xFF, hits


def segments(src):
    """[[GBA line, SNES line, count]] runs of a line map."""
    out = []
    for g, s in enumerate(src):
        if out and out[-1][1] + out[-1][2] == s:
            out[-1][2] += 1
        else:
            out.append([g, s, 1])
    return out


def layer_order(mode, regs):
    order = ORDER.get(mode, ORDER[1])
    if mode == 1 and regs[5] & 8:
        order = [("B", 2, 1)] + [e for e in order if e != ("B", 2, 1)]
    return order


def blank_from(state: SnesState) -> int:
    w = state.wram
    irq = w[0x505] | w[0x506] << 8 | w[0x507] << 16 if w[0x504] == 0x5C else 0
    line = state.ppu["VTimerPosition"]
    return line if irq in IRQ_BLANK and 0 < line < 224 else 224


PAIR_TAIL = b"pair tail"  # slot_bytes value for the second slot of an 8bpp tile


class Pool:
    """Deduplicated 32-byte chunks referenced by the stream."""

    def __init__(self):
        self.index = {}
        self.data = []

    def id(self, chunk: bytes) -> int:
        found = self.index.get(chunk)
        if found is None:
            found = self.index[chunk] = len(self.data)
            self.data.append(chunk)
        return found


class Converter:
    """Translate SNES frames to a GBA display model and emit its deltas."""

    def __init__(self, ending_text=None):
        self.pool = Pool()
        self.ending_text = ending_text
        self.vram = {}  # 32-byte chunk -> pool id now in GBA VRAM
        self.slot_last = {}  # BG tile slot -> last frame it was shown
        self.slot_of = {}  # GBA tile bytes -> slot
        self.slot_bytes = {}
        self.layout = None
        self.palette = [0] * 512
        self.oam = [(0x0200, 0, 0)] * 128
        self.raster = None
        self.frame_index = 0
        self.decoded = {}
        self.cloud_texture = None
        self.issues = []
        self.stats = dict(
            map_conflicts=0,
            slot_overflow=0,
            obj_conflicts=0,
            opt_frames=0,
            subtract_frames=0,
            bands_merged=0,
            dropped_planes=0,
            max_slots=0,
            port_glyphs=0,
            obj_carved=0,
            obj_overflow=0,
        )

    def pixels(self, vram, address, bpp):
        raw = bytes(vram[(address + i) & 0xFFFF] for i in range(8 * bpp))
        key = (raw, bpp)
        found = self.decoded.get(key)
        if found is None:
            if len(self.decoded) > 300000:
                self.decoded.clear()
            found = self.decoded[key] = decode(raw, bpp)
        return found

    def slot_for(self, data: bytes, chunks, used):
        if not any(data):
            return 0
        slot = self.slot_of.get(data)
        if slot is None:
            limit = self.layout["slots"]
            slot = next((s for s in range(1, limit) if s not in self.slot_bytes), None)
            if slot is None:
                victims = [s for s in self.slot_bytes if s not in used]
                if not victims:
                    self.stats["slot_overflow"] += 1
                    return 0
                slot = min(victims, key=lambda s: self.slot_last.get(s, -1))
                self.release(slot)
            self.slot_bytes[slot] = data
            self.slot_of[data] = slot
        pid = self.pool.id(data)
        if self.vram.get(slot) != pid:
            chunks[slot] = pid
        used.add(slot)
        self.slot_last[slot] = self.frame_index
        return slot

    def release(self, slot):
        """Free a slot; a slot holding half of an 8bpp tile frees the whole pair."""
        head = slot - 1 if self.slot_bytes.get(slot) == PAIR_TAIL else slot
        data = self.slot_bytes.pop(head, None)
        if data is not None and self.slot_of.get(data) == head:
            del self.slot_of[data]
        if len(data or b"") == 64:
            self.slot_bytes.pop(head + 1, None)

    def slot_pair_for(self, data: bytes, chunks, used):
        """An 8bpp tile in two 32-byte slots at an even slot: with character base 0
        its tile number is slot / 2. Tile 0 overlaps slot 1, so even an empty
        cell gets a zero pair. Returns the tile number."""
        slot = self.slot_of.get(data)
        if slot is None:
            limit = self.layout["slots"]
            pairs = range(2, limit - 1, 2)
            slot = next(
                (s for s in pairs if s not in self.slot_bytes and s + 1 not in self.slot_bytes),
                None,
            )
            if slot is None:
                victims = [s for s in pairs if s not in used and s + 1 not in used]
                if not victims:
                    self.stats["slot_overflow"] += 1
                    return 0
                slot = min(
                    victims,
                    key=lambda s: max(self.slot_last.get(s, -1), self.slot_last.get(s + 1, -1)),
                )
                for s in (slot, slot + 1):
                    if s in self.slot_bytes:
                        self.release(s)
            self.slot_bytes[slot] = data
            self.slot_bytes[slot + 1] = PAIR_TAIL
            self.slot_of[data] = slot
        for s, half in ((slot, data[:32]), (slot + 1, data[32:])):
            pid = self.pool.id(half)
            if self.vram.get(s) != pid:
                chunks[s] = pid
            used.add(s)
            self.slot_last[s] = self.frame_index
        return slot // 2

    def set_layout(self, mode7):
        # Mode 7: affine chars at char block 2, map at SB 24; text tiles 0x0000-0x5FFF.
        # A blank screen block hides a background on lines that do not use it:
        # switching a BG's enable bit mid-frame costs three lines on the GBA.
        layout = (
            dict(
                name="m7", slots=704, maps=[12, 13, 14, 15], blank=11, affine_char=2, affine_map=24
            )
            if mode7
            else dict(name="text", slots=1024, maps=list(range(16, 31)), blank=31)
        )
        if self.layout and self.layout["name"] == layout["name"]:
            return
        self.layout = layout
        self.slot_of.clear()
        self.slot_bytes.clear()
        self.slot_last.clear()
        self.vram.clear()
        self.obj_blocks, self.obj_of, self.obj_owner = {}, {}, {}

    # -- one frame -----------------------------------------------------------
    def convert(self, fr: Frame, src, bottom: int, audio, offset=0, dark=()):
        """src[g]: the original displayed line shown on GBA line g."""
        before = dict(self.stats)
        self.offset = offset
        self.dark = dark
        out = self._convert(fr, src, bottom, audio)
        changed = {
            k: v - before[k] for k, v in self.stats.items() if v != before[k] and k != "max_slots"
        }
        if changed:
            self.issues.append([self.frame_index - 1, changed])
        return out

    def _convert(self, fr: Frame, src, bottom: int, audio):
        self.frame_index += 1
        # Displayed line n is PPU line n+1 (line 0 is never shown); OBJ Y is not offset.
        lines = [fr.lines[min(src[g] + 1, 223)] for g in range(H)]
        blank = [
            src[g] >= bottom or bool(l["regs"][0] & 0x80) or not l["regs"][0] & 15
            for g, l in enumerate(lines)
        ]
        self.set_layout(any(l["regs"][5] & 7 == 7 for l, b in zip(lines, blank) if not b))
        bands = self.bands(lines, blank)
        shown = [b for b in bands if not b["blank"]]
        main = max(shown, key=lambda b: len(b["lines"]), default=None)
        # Fixed-colour math that is the same on every shown line folds exactly
        # into the palette; otherwise each line gets GBA brightness steps.
        math = {
            (l["regs"][0x30] & 2, l["regs"][0x31], l["fixed"])
            for l, b in zip(lines, blank)
            if not b
        }
        fold = len(math) == 1 and next(iter(math))[0] == 0
        chunks, used, maps = {}, set(), {}
        self.map_blocks = list(self.layout["maps"])
        rows = [None] * H
        for band in bands:
            band_rows = (
                [black_row()] * len(band["lines"])
                if band["blank"]
                else self.band(fr, band, lines, src, chunks, used, maps, fold)
            )
            for g, row in zip(band["lines"], band_rows):
                rows[g] = row
        # Lines the original outputs as pure black stay black: the engines
        # sometimes force blank directly rather than through their shadows.
        for g in range(H):
            if src[g] in self.dark and lines[g] is fr.lines[min(src[g] + 1, 223)]:
                rows[g] = black_row()
        rows = self.steady_enables(rows)
        for sb, cells in maps.items():
            for i in range(0, 1024, 16):
                pid = self.pool.id(struct.pack("<16H", *cells[i : i + 16]))
                if self.vram.get(sb * 64 + i // 16) != pid:
                    chunks[sb * 64 + i // 16] = pid
        if main and any(b["mode"] == 7 for b in shown):
            vram = fr.vram
            for base, data in (
                (self.layout["affine_map"] * 64, vram[0:0x8000:2]),
                (self.layout["affine_char"] * 512, vram[1:0x8000:2]),
            ):
                for i in range(0, 0x4000, 32):
                    pid = self.pool.id(bytes(data[i : i + 32]))
                    if self.vram.get(base + i // 32) != pid:
                        chunks[base + i // 32] = pid
        oam = self.sprites(fr, src, shown, chunks)
        palette = self.palettes(fr, main, fold, lines)
        self.stats["max_slots"] = max(self.stats["max_slots"], len(used))
        return self.emit_frame(chunks, palette, oam, rows, audio)

    def emit_frame(self, chunks, palette, oam, rows, audio):
        out = bytearray()
        for command in audio:
            out.append(OP_AUDIO)
            out += bytes(command)
        self.vram.update(chunks)
        self.emit_chunks(out, chunks)
        if palette != self.palette:
            self.emit_palette(out, palette)
            self.palette = palette
        changes = [(i, e) for i, e in enumerate(oam) if self.oam[i] != e]
        if changes:
            out.append(OP_OAM)
            out.append(len(changes))
            for i, e in changes:
                out += struct.pack("<B3H", i, *e)
            self.oam = oam
        raster = rows + [rows[-1]]
        if raster != self.raster:
            self.emit_raster(out, raster)
            self.raster = raster
        out.append(OP_END)
        return bytes(out)

    def steady_enables(self, rows):
        """Keep every background used this frame enabled on all lines.

        A BG enabled mid-frame shows only from the third line on, so lines
        that do not use a background point it at a blank map instead, and
        black lines darken everything rather than turning layers off."""
        union = 0
        for row in rows:
            union |= row[0] & 0x0F00
        blank_cnt = 3 | self.layout["blank"] << 8
        out = []
        for row in rows:
            row = list(row)
            black = row == list(black_row())
            if black:
                row[0] = (row[0] & 7) | union
                row[20], row[21] = 0x00FF, 16  # everything a 1st target, darkened to black
            cnt = [row[2] & 0xFFFF, row[2] >> 16, row[3] & 0xFFFF, row[3] >> 16]
            for k in range(4):
                if union >> (8 + k) & 1 and (black or not row[0] >> (8 + k) & 1):
                    cnt[k] = blank_cnt
            row[0] |= union | 0x40  # OBJ tiles use 1D mapping
            row[2], row[3] = cnt[0] | cnt[1] << 16, cnt[2] | cnt[3] << 16
            out.append(tuple(row))
        return out

    def emit_chunks(self, out, chunks):
        runs = []
        for chunk, pid in sorted(chunks.items()):
            if runs and runs[-1][0] + runs[-1][2] == chunk and runs[-1][1] + runs[-1][2] == pid:
                runs[-1][2] += 1
            else:
                runs.append([chunk, pid, 1])
        for start in range(0, len(runs), 0xFFFF):
            part = runs[start : start + 0xFFFF]
            out.append(OP_CHUNKS)
            out += struct.pack("<H", len(part))
            for chunk, pid, count in part:
                out += struct.pack("<HIH", chunk, pid, count)

    def emit_palette(self, out, palette):
        i = 0
        while i < 512:
            if palette[i] == self.palette[i]:
                i += 1
                continue
            j = i + 1
            while j < 512 and any(palette[k] != self.palette[k] for k in range(j, min(j + 3, 512))):
                j += 1
            out.append(OP_PALETTE)
            out += struct.pack("<HH", i, j - i)
            out += struct.pack(f"<{j - i}H", *palette[i:j])
            i = j

    def emit_raster(self, out, raster):
        """Row 0 in full, then only the words that change down the screen.

        Word-aligned: [op, pad] u32 first|width<<8|segments<<16, 22 words of
        row 0, then per segment u32 count|mask<<8 and the words of the range
        that differ from the previous segment (mask bit i = word first+i)."""
        varying = [i for i in range(ROW_WORDS) if any(row[i] != raster[0][i] for row in raster[1:])]
        first = varying[0] if varying else 0
        width = varying[-1] + 1 - first if varying else 0
        segments = []
        if width:
            for row in raster[1:]:
                part = row[first : first + width]
                if segments and segments[-1][1] == part:
                    segments[-1][0] += 1
                else:
                    segments.append([1, part])
        out.append(OP_RASTER)
        while (self.offset + len(out)) % 4:
            out.append(0)
        out += struct.pack("<I", first | width << 8 | len(segments) << 16)
        out += struct.pack(f"<{ROW_WORDS}I", *(w & 0xFFFFFFFF for w in raster[0]))
        previous = raster[0][first : first + width]
        for count, part in segments:
            mask = sum(1 << i for i in range(width) if part[i] != previous[i])
            out += struct.pack("<I", count | mask << 8)
            out += b"".join(
                struct.pack("<I", part[i] & 0xFFFFFFFF) for i in range(width) if mask >> i & 1
            )
            previous = part

    # -- bands of lines that share one layer layout ----------------------------
    @staticmethod
    def band_key(line):
        # What decides GBA backgrounds, maps and tiles. Colour math, windows,
        # scroll and the fixed colour change per line inside a band.
        regs = line["regs"]
        return bytes(regs[i] for i in (1, 5, 7, 8, 9, 10, 11, 12, 0x1A, 0x2C, 0x2D)) + bytes(
            [regs[0x30] & 2]
        )

    def bands(self, lines, blank):
        bands = []
        for g, line in enumerate(lines):
            key = "blank" if blank[g] else self.band_key(line)
            if bands and bands[-1]["key"] == key:
                bands[-1]["lines"].append(g)
            else:
                bands.append(dict(key=key, lines=[g], blank=blank[g]))
        while sum(1 for b in bands if not b["blank"]) > 4:
            shown = [b for b in bands if not b["blank"]]
            smallest = min(shown, key=lambda b: len(b["lines"]))
            i = bands.index(smallest)
            neighbours = [
                b
                for b in (bands[i - 1] if i else None, bands[i + 1] if i + 1 < len(bands) else None)
                if b
            ]
            target = max(neighbours, key=lambda b: (not b["blank"], len(b["lines"])))
            target["lines"] = sorted(target["lines"] + smallest["lines"])
            if target["blank"]:
                target.update(key=smallest["key"], blank=False)
            bands.pop(i)
            self.stats["bands_merged"] += 1
        for b in bands:
            if not b["blank"]:
                b["regs"] = lines[b["lines"][0]]["regs"]
                b["mode"] = b["regs"][5] & 7
        return bands

    def band(self, fr, band, lines, src, chunks, used, maps, fold):
        regs, mode = band["regs"], band["mode"]
        tm, ts, cgwsel = regs[0x2C], regs[0x2D], regs[0x30]
        band_lines = band["lines"]
        if mode == 2:
            self.stats["opt_frames"] += 1
            lines = lines.copy()
            for g in band_lines:
                # The alternating BG1 HDMA write takes effect one line after
                # the table sample. BG3's offset-table phase is frame-wide.
                line = lines[g]
                lines[g] = dict(line, scroll=(fr.lines[src[g]]["scroll"][0], *line["scroll"][1:]))
        bpp = BPP.get(mode, BPP[1])
        main_layers = [n for n in range(4) if tm >> n & 1 and bpp[n] and not (mode == 7 and n)]
        adds = [lines[g]["regs"][0x31] for g in band_lines]
        math = {n for n in range(4) if any(a >> n & 1 for a in adds)}
        order = layer_order(mode, regs)
        # Sub-screen layers added onto lit main layers. CT's light/fog BG3 is only
        # on the sub screen; battle spells also put BG3 on the main screen but
        # behind every lit layer, so there only the math shows it.
        sub_only = []
        if cgwsel & 2 and mode != 7 and math & set(main_layers):
            lit = [n for n in main_layers if n in math]
            deepest = max(order.index(("B", n, 0)) for n in lit)
            sub_only = [
                n
                for n in range(4)
                if ts >> n & 1
                and bpp[n]
                and n not in math
                and (not tm >> n & 1 or order.index(("B", n, 1)) > deepest)
            ]
            if sub_only and all(a & 0x80 for a in adds):
                self.stats["subtract_frames"] += 1
                sub_only = []
        main_layers = [n for n in main_layers if n not in sub_only]
        text_layers = [] if mode == 7 else main_layers + sub_only
        groups = {
            n: self.layer_groups(fr, regs, mode, n, bpp[n], band_lines, lines, src)
            for n in text_layers
        }
        roll, roll_layer = {}, None
        if self.ending_text:
            roll_layer = self.ending_text.roll_layer(fr, mode)
        if roll_layer in groups:
            screen = regs[7 + roll_layer]
            roll = self.ending_text.roll(fr)
            for _, cells in groups[roll_layer]:
                for cell, (address, depth, _, cgbase) in cells.items():
                    entry = self.map_entry(fr.vram, screen, cell % 32, cell // 32)
                    cells[cell] = address, depth, entry if cell in roll else None, cgbase
        present = {
            (n, e >> 13 & 1)
            for n in groups
            for _, cells in groups[n]
            for (_, _, e, _) in cells.values()
            if e is not None
        }
        if mode == 7 and tm & 1:
            present.add((0, 0))
        obj_levels = self.obj_levels(fr, regs, band, src) if tm & 0x10 else set()
        text_budget = 2 if mode == 7 else 4
        planes = self.planes(
            order,
            [n for n in main_layers if n in groups or mode == 7],
            present,
            obj_levels,
            len(sub_only),
            groups,
            mode,
            text_budget,
        )
        sequence = [
            e
            for e in order
            if (e[0] == "O" and e[1] in obj_levels)
            or (e[0] == "B" and any((p["n"], p["prio"]) == (e[1], e[2]) for p in planes))
        ]
        ship_cloud_mask = (
            fr.state.wram[0x100:0x102] == b"\x6e\x01"
            and sub_only == [2]
            and math == {0}
            and len(groups[0]) == len(groups[2]) == 1
        )
        if ship_cloud_mask and self.cloud_texture is None:
            self.cloud_texture = seamless_texture(
                source_texture(fr, regs, self.map_entry, self.pixels)
            )
        # GBA blending only reaches the layer directly underneath. When every shown
        # main layer takes the math, the sub layer goes in front as the 1st target;
        # otherwise it goes behind everything as the 2nd target, so layers without
        # math are never lit (they only lose it where they cover a lit layer).
        sub_front = all(p["n"] in math for p in planes)
        for n in sub_only:
            targets = [i for i, e in enumerate(sequence) if e[0] == "B" and e[1] in math]
            at = targets[0] if targets and sub_front else len(sequence)
            if ship_cloud_mask and targets:
                at = targets[-1] + 1
            sequence.insert(at, ("S", n))
        group, has_bg = 0, False
        priority, obj_priority = {}, {}
        for e in sequence:
            if e[0] == "O":
                if has_bg:
                    group, has_bg = group + 1, False
                obj_priority[e[1]] = min(group, 3)
            else:
                priority[e] = min(group, 3)
                has_bg = True
        for level in range(4):
            if level not in obj_priority:
                behind = [obj_priority[l] for l in obj_priority if l > level]
                obj_priority[level] = max(behind) if behind else 0
        band["obj_priority"] = obj_priority
        # A sprite added by the math goes behind the backgrounds, where GBA
        # blending finds it as the second target.
        band["added_priority"] = min(max(priority.values(), default=0) + 1, 3)
        # GBA backgrounds front to back: equal priorities then keep the SNES order.
        # A layer whose lines need different maps (CT dithers clouds with two
        # scroll positions on alternate lines) gets one background per line group.
        backgrounds = []
        for e in sequence:
            if e[0] == "S":
                plane = dict(n=e[1], prio=0, every=True, sub=True)
            elif e[0] == "B" and not (mode == 7 and e[1] == 0):
                plane = next(p for p in planes if (p["n"], p["prio"]) == (e[1], e[2]))
            else:
                continue
            for line_set, cells in groups[plane["n"]]:
                backgrounds.append(dict(plane, key=e, lines=line_set, cells=cells))
        if len(backgrounds) > text_budget:
            self.stats["dropped_planes"] += len(backgrounds) - text_budget
            backgrounds = backgrounds[:text_budget]
        base = 1 if mode == 7 else 0
        bgcnt = [0] * 4
        line_bits = {g: 0 for g in band_lines}
        scroll = {g: [0] * 4 for g in band_lines}
        gba_bgs, sub_bits = {}, 0
        ship_tiles = (
            {
                cell: (self.pixels(fr.vram, address, depth), entry)
                for cell, (address, depth, entry, _) in groups[0][0][1].items()
                if entry is not None
            }
            if ship_cloud_mask
            else {}
        )
        layer_pixels = {}
        for k, bg in enumerate(backgrounds):
            n = bg["n"]
            sb = self.map_blocks.pop(0) if self.map_blocks else None
            if sb is None:
                self.stats["dropped_planes"] += 1
                continue
            bgcnt[k] = priority.get(bg["key"], 3) | sb << 8
            gba_bgs.setdefault(n, []).append(k)
            if bg.get("sub"):
                sub_bits |= 1 << k
            for g in bg["lines"]:
                line_bits[g] |= 0x100 << k
            entries = maps.setdefault(sb, [0] * 1024)
            if any(cell[1] == 8 for cell in bg["cells"].values()):
                # Tile 0 of a 256-colour BG spans slots 0 and 1; empty cells use a zero pair.
                entries[:] = [self.slot_pair_for(bytes(64), chunks, used)] * 1024
            clips = []
            if bg["every"] and not bg.get("sub"):
                original_rank = order.index(("B", n, 1 - bg["prio"]))
                for blocker in backgrounds[k + 1 :]:
                    other = blocker["n"]
                    if blocker.get("sub") or other == n or len(groups[other]) != 1:
                        continue
                    priorities = {
                        p
                        for p in (0, 1)
                        if ("B", other, p) in order
                        and order.index(("B", other, p)) < original_rank
                        and (blocker["every"] or p == blocker["prio"])
                    }
                    if not priorities:
                        continue
                    offsets = {
                        (
                            lines[g]["scroll"][other][0] - lines[g]["scroll"][n][0],
                            lines[g]["scroll"][other][1] - lines[g]["scroll"][n][1],
                        )
                        for g in bg["lines"]
                    }
                    if len(offsets) != 1:
                        continue
                    if other not in layer_pixels:
                        layer_pixels[other] = {
                            c: (self.pixels(fr.vram, address, bpp), e)
                            for c, (address, bpp, e, _) in groups[other][0][1].items()
                            if e is not None
                        }
                    clips.append((layer_pixels[other], offsets.pop(), priorities))
            for cell, (address, depth, entry, cgbase) in bg["cells"].items():
                if entry is None or (not bg["every"] and entry >> 13 & 1 != bg["prio"]):
                    continue
                pixels = self.pixels(fr.vram, address, depth)
                if ship_cloud_mask and n == 1:
                    pixels = tile_pixels(self.cloud_texture, cell, entry)
                if entry >> 13 & 1 != bg["prio"]:
                    # A collapsed high/low plane can move its low tiles
                    # ahead of another layer. Keep that layer's opaque
                    # pixels in front, as the SNES tile priorities do.
                    for cells, offset, priorities in clips:
                        pixels = self.mask_layer_tiles(
                            cells, cell, entry, pixels, offset, priorities, keep_inside=False
                        )
                if ship_cloud_mask and n == 2:
                    pixels = self.mask_ship_cloud(
                        ship_tiles,
                        cell=cell,
                        entry=entry,
                        pixels=pixels,
                        scroll=lines[band_lines[0]]["scroll"],
                    )
                char = text_char(fr.engine, mode, n, entry)
                if n == roll_layer:
                    pixels = roll[cell]
                elif char:
                    # The port's own UI font replaces the SNES credit and battle fonts.
                    pixels = port_glyph(
                        char, pixels, [fr.cgram[(cgbase + i) & 255] for i in range(1 << depth)]
                    )
                    entry &= 0x3FFF
                    self.stats["port_glyphs"] += 1
                if depth == 2:
                    sub = cgbase >> 2 & 3
                    pixels = [v and sub * 4 + v for v in pixels]
                if depth == 8:
                    # The GBA BG takes 256-colour tiles too (BGCNT bit 7).
                    bgcnt[k] |= 0x80
                    entries[cell] = (
                        self.slot_pair_for(gba8(pixels), chunks, used) | (entry & 0xC000) >> 4
                    )
                    continue
                slot = self.slot_for(gba4(pixels), chunks, used)
                palette_bank = cgbase >> 4
                entries[cell] = slot | (entry & 0xC000) >> 4 | palette_bank << 12
            for g in band_lines:
                h, v = lines[g]["scroll"][n]
                scroll[g][k] = ((CROP_X + h) & 0x1FF) | ((src[g] + 1 + v - g) & 0x1FF) << 16
        affine = {g: [0x0100, 0x01000000, 0, 0] for g in band_lines}
        if mode == 7 and tm & 1:
            repeat = not regs[0x1A] & 0x80
            bgcnt[2] = (
                priority.get(("B", 0, 0), 1)
                | self.layout["affine_char"] << 2
                | self.layout["affine_map"] << 8
                | 3 << 14
                | (0x2000 if repeat else 0)
            )
            gba_bgs.setdefault(0, []).append(2)
            for g in band_lines:
                line_bits[g] |= 0x400
                a, b, c, d, cx, cy, hofs, vofs = lines[g]["m7"]
                sy = src[g] + 1
                x = a * (CROP_X + hofs - cx) + b * (sy + vofs - cy) + (cx << 8)
                y = c * (CROP_X + hofs - cx) + d * (sy + vofs - cy) + (cy << 8)
                # Explicit per-line reference points: PB/PD increments never apply.
                affine[g] = [
                    (a & 0xFFFF) | (b & 0xFFFF) << 16,
                    (c & 0xFFFF) | (d & 0xFFFF) << 16,
                    x & 0x0FFFFFFF,
                    y & 0x0FFFFFFF,
                ]
        rows = []
        effects = {}
        for g in band_lines:
            r = lines[g]["regs"]
            key = (bytes(r[0x23:0x2C]), r[0x2E], r[0x30], r[0x31], lines[g]["fixed"])
            if key not in effects:
                effects[key] = self.line_effects(
                    r, lines[g]["fixed"], gba_bgs, sub_bits, sub_only, sub_front, fold, ts
                )
            windowed, windows, wins, bld, bldy, sub_solid = effects[key]
            dispcnt = (
                base | line_bits[g] | (0x1000 if tm & 0x10 or objects_added(r) else 0) | windowed
            )
            if sub_bits and bld & 0xC0 != 0x40 and not sub_solid:
                dispcnt &= ~(sub_bits << 8)  # a sub-screen layer shows only through math
            rows.append(
                (
                    dispcnt,
                    DISPSTAT,
                    bgcnt[0] | bgcnt[1] << 16,
                    bgcnt[2] | bgcnt[3] << 16,
                    *scroll[g],
                    *affine[g],
                    0x0100,
                    0x01000000,
                    0,
                    0,
                    windows,
                    0x00A000A0,
                    wins,
                    0,
                    bld,
                    bldy,
                )
            )
        return rows

    @staticmethod
    def mask_ship_cloud(cells, cell, entry, pixels, scroll):
        """The Blackbird's BG3 reflection is visible only through opaque BG1."""
        offset = tuple(scroll[0][axis] - scroll[2][axis] for axis in (0, 1))
        return Converter.mask_layer_tiles(
            cells, cell, entry, pixels, offset, {0, 1}, keep_inside=True
        )

    @staticmethod
    def mask_layer_tiles(cells, cell, entry, pixels, offset, priorities, keep_inside):
        """Clip to another background's opacity in the target tile's coordinates."""
        base_x = (cell % 32) * 8 + offset[0]
        base_y = (cell // 32) * 8 + offset[1]
        flip_x, flip_y = (7 if entry & bit else 0 for bit in (0x4000, 0x8000))
        clipped = []
        for index, pixel in enumerate(pixels):
            if not pixel:
                clipped.append(0)
                continue
            x = base_x + ((index % 8) ^ flip_x)
            y = base_y + ((index // 8) ^ flip_y)
            ship = cells.get(((y // 8) & 31) * 32 + ((x // 8) & 31))
            inside = False
            if ship is not None:
                ship_pixels, tile = ship
                px = (x & 7) ^ (7 if tile & 0x4000 else 0)
                py = (y & 7) ^ (7 if tile & 0x8000 else 0)
                inside = tile >> 13 & 1 in priorities and bool(ship_pixels[py * 8 + px])
            clipped.append(pixel if inside == keep_inside else 0)
        return clipped

    def line_effects(self, r, fixed, gba_bgs, sub_bits, sub_only, sub_front, fold, ts):
        """Per-line GBA window regions and blending from the SNES math/windows.

        Also returns whether sub-screen-only layers draw solid (a flash)."""
        cgwsel, cgadsub = r[0x30], r[0x31]
        bld = bldy = 0
        sub_solid = False
        behind = 0x10 if ts & 0x10 and not cgadsub & 0x10 else 0
        for n in range(4):
            if ts >> n & 1 and not cgadsub >> n & 1:
                for k in gba_bgs.get(n, []):
                    behind |= 1 << k
        # Where the sub-screen layers are transparent the fixed colour is
        # added instead (X Strike's flash). The GBA has one blend per line, so
        # a flash brightens the lit layers and the sub-screen layers draw
        # solid, rather than losing the flash. Adding f to a dark battle
        # field reaches what GBA brightness step f * 16 / 31 does.
        flash = round(sum(fixed) / 3 / (2 if cgadsub & 0x40 else 1) * 16 / 31)
        flash = flash if flash >= SUB_BACKDROP_FLASH_MIN else 0
        if not sub_bits and cgwsel & 2 and not cgadsub & 0x80 and behind:
            # Ordinary transparency: a lit layer in front of sub-screen layers.
            first = cgadsub & 0x30
            for n in range(4):
                if cgadsub >> n & 1:
                    for k in gba_bgs.get(n, []):
                        first |= 1 << k
            if first and flash:
                bld = first | 0x80
                bldy = min(16, flash)
            elif first:
                bld = first | 0x40 | behind << 8 | (0x0808 if cgadsub & 0x40 else 0x1010) << 16
        elif sub_bits and cgwsel & 2 and not cgadsub & 0x80:
            lit = 0
            for n in range(4):
                if cgadsub >> n & 1 and n not in sub_only:
                    for k in gba_bgs.get(n, []):
                        lit |= 1 << k
            if lit and flash:
                bld = lit | (cgadsub & 0x20) | 0x80
                bldy = min(16, flash)
                sub_solid = True
            elif lit or cgadsub & 0x20:
                alpha = 0x0808 if cgadsub & 0x40 else 0x1010
                if sub_front:
                    bld = sub_bits | 0x40 | (lit | (0x20 if cgadsub & 0x20 else 0)) << 8
                else:
                    bld = lit | 0x40 | sub_bits << 8
                bld |= alpha << 16
        elif (
            (not cgwsel & 2 or not (behind or sub_bits))
            and cgadsub & 0x3F
            and any(fixed)
            and not fold
        ):
            # The fixed colour, or an empty sub screen (its backdrop is the
            # fixed colour: Mode 7's horizon fade).
            # A fixed colour that changes down the screen (CT's window gradients):
            # GBA brightness steps on the layers the original adds it to.
            first = 0
            for n in range(4):
                if cgadsub >> n & 1:
                    for k in gba_bgs.get(n, []):
                        first |= 1 << k
            first |= cgadsub & 0x30
            # Adding or removing f from a mid-tone (about 16) is a step of f/16.
            amount = sum(fixed) / 3 / (2 if cgadsub & 0x40 else 1)
            bldy = min(16, round(amount))
            if first and bldy:
                bld = first | (0xC0 if cgadsub & 0x80 else 0x80)
        tmw, tsw = r[0x2E], r[0x2F]
        sub_masked = any(tsw >> n & 1 for n in sub_only)
        color_window = cgwsel >> 4 & 3
        if not (tmw & 0x1F or color_window or sub_masked):
            return 0, 0, 0, bld, bldy, sub_solid
        # GBA WIN0 wins over WIN1. Nested SNES windows put the inner one in
        # WIN0 (inside both) and the outer in WIN1. Overlapping ones (the Day
        # of Lavos wipe) put their intersection in WIN0 and their union in
        # WIN1, which then takes the wider of its two one-window pieces.
        # Disjoint ones map directly.
        w1, w2 = (r[0x26], r[0x27]), (r[0x28], r[0x29])

        def inside(a, b):
            return a[0] > a[1] or (b[0] <= b[1] and b[0] <= a[0] and a[1] <= b[1])

        if inside(w1, w2):
            spans, cases = (w1, w2), ((True, True), (False, True))
        elif inside(w2, w1):
            spans, cases = (w2, w1), ((True, True), (True, False))
        elif max(w1[0], w2[0]) <= min(w1[1], w2[1]):
            inter = (max(w1[0], w2[0]), min(w1[1], w2[1]))
            union = (min(w1[0], w2[0]), max(w1[1], w2[1]))
            left = (True, False) if w1[0] < w2[0] else (False, True)
            right = (True, False) if w1[1] > w2[1] else (False, True)
            piece = left if inter[0] - union[0] >= union[1] - inter[1] else right
            spans, cases = (inter, union), ((True, True), piece)
        else:
            spans, cases = (w1, w2), ((True, False), (False, True))
        windows = span(*spans[0]) | span(*spans[1]) << 16
        regions = []
        for in1, in2 in cases + ((False, False),):
            bits = 0
            for n, ks in gba_bgs.items():
                # Sub-screen layers follow the sub screen's window mask.
                mask = tsw if n in sub_only else tmw
                if not (mask >> n & 1 and window_masked(r, n, in1, in2)):
                    for k in ks:
                        bits |= 1 << k
            if objects_on_main(r, in1, in2) or objects_added(r):
                bits |= 0x10
            inside = window_masked(r, 5, in1, in2)
            if not (False, not inside, inside, True)[color_window]:
                bits |= 0x20
            regions.append(bits)
        return (
            0x6000,
            windows,
            regions[0] | regions[1] << 8 | regions[2] << 16,
            bld,
            bldy,
            sub_solid,
        )

    @staticmethod
    def map_entry(vram, screen, x, y):
        x &= 63 if screen & 1 else 31
        y &= 63 if screen & 2 else 31
        offset = ((screen & 0xFC) << 9) + 2 * ((y & 31) * 32 + (x & 31))
        if x >= 32:
            offset += 0x800
        if y >= 32:
            offset += 0x1000 if screen & 1 else 0x800
        return struct.unpack_from("<H", vram, offset & 0xFFFF)[0]

    def column_offset(self, fr, screen, x, scroll, active):
        """Mode 2 BG3 replaces the coarse horizontal offset on each BG1 column."""
        if x <= 0:
            return 0
        offset_h, offset_v = scroll[2]
        column = (offset_h + x - 1) >> 3
        horizontal = self.map_entry(fr.vram, screen, column, offset_v >> 3)
        vertical = self.map_entry(fr.vram, screen, column, (offset_v + 8) >> 3)
        if vertical & active:
            raise ValueError("Mode 2 vertical column offsets need sliced tiles")
        return (horizontal & ~7) - (scroll[0][0] & ~7) if horizontal & active else 0

    def layer_groups(self, fr, regs, mode, n, bpp, band_lines, lines, src):
        """[(lines, {GBA map cell: (tile address, bpp, SNES entry or None, CGRAM base)})].

        Lines whose visible cells collide in one 32x32 GBA map go to another
        group; at most two groups, later collisions keep the first cell."""
        sc = regs[7 + n]
        size = sc & 3
        char_base = (regs[0x0B + (n >> 1)] >> ((n & 1) * 4) & 15) << 13
        big = regs[5] >> (4 + n) & 1
        tile_px = 16 if big else 8
        cols, rows = (64 if size & 1 else 32), (64 if size & 2 else 32)
        map_w, map_h = cols * tile_px, rows * tile_px
        pal_offset = n * 32 if mode == 0 else 0
        groups = []
        line_cells = {}
        for g in band_lines:
            h, v = lines[g]["scroll"][n]
            my = (src[g] + 1 + v) % map_h
            first = (CROP_X + h) & ~7
            offsets = (h, lines[g]["scroll"][2]) if mode == 2 and n == 0 else None
            key = (first % map_w, my >> 3, offsets)
            if key in line_cells:
                cells = line_cells[key]
            else:
                cells = {}
                for col in range(31):
                    mx = first + col * 8
                    cell = ((my >> 3) & 31) * 32 + ((mx >> 3) & 31)
                    if offsets is not None:
                        mx += self.column_offset(
                            fr, lines[g]["regs"][9], mx - h, lines[g]["scroll"], 0x2000
                        )
                    cells[cell] = ((mx % map_w) >> 3, my >> 3)
                line_cells[key] = cells
            for group in groups:
                if all(group["keys"].get(c, k) == k for c, k in cells.items()):
                    break
            else:
                if len(groups) < 2:
                    group = dict(lines=[], keys={})
                    groups.append(group)
                else:
                    group = groups[0]
                    self.stats["map_conflicts"] += sum(
                        1 for c, k in cells.items() if group["keys"].get(c, k) != k
                    )
            for c, k in cells.items():
                group["keys"].setdefault(c, k)
            group["lines"].append(g)
        out = []
        for group in groups:
            cells = {}
            for cell, (cx, cy) in group["keys"].items():
                mx, my = cx * 8, cy * 8
                tx, ty = mx // tile_px, my // tile_px
                entry = self.map_entry(fr.vram, sc, tx, ty)
                tile = entry & 0x3FF
                if big:
                    sx, sy = cx & 1, cy & 1
                    tile = (tile + (sx ^ (entry >> 14 & 1)) + (sy ^ (entry >> 15 & 1)) * 16) & 0x3FF
                address = (char_base + tile * 8 * bpp) & 0xFFFF
                cgbase = pal_offset + (entry >> 10 & 7) * (4 if bpp == 2 else 16)
                opaque = any(self.pixels(fr.vram, address, bpp))
                cells[cell] = (address, bpp, entry if opaque else None, cgbase)
            out.append((group["lines"], cells))
        return out

    @staticmethod
    def planes(order, layers, present, obj_levels, reserved, groups, mode, budget):
        """Split a layer by tile priority only when that changes what is in front."""
        if mode == 7:
            return [dict(n=0, prio=0, every=True)]
        layers = [n for n in layers if (n, 0) in present or (n, 1) in present]
        elements = [
            e
            for e in order
            if (e[0] == "O" and e[1] in obj_levels) or (e[0] == "B" and (e[1], e[2]) in present)
        ]
        both = [n for n in layers if (n, 0) in present and (n, 1) in present]
        width = {n: len(groups[n]) for n in layers}
        best = None
        for mask in range(1 << len(both)):
            split = {both[i] for i in range(len(both)) if mask >> i & 1}
            if sum(width[n] * (2 if n in split else 1) for n in layers) + reserved > budget:
                continue
            cost = sum(
                elements.index(("B", n, 0)) - elements.index(("B", n, 1)) - 1
                for n in both
                if n not in split
            )
            if best is None or (cost, len(split)) < best[0]:
                best = ((cost, len(split)), split)
        split = best[1] if best else set()
        planes = []
        for n in layers:
            if n in split:
                planes += [dict(n=n, prio=1, every=False), dict(n=n, prio=0, every=False)]
            else:
                counts = [
                    sum(
                        1
                        for _, cells in groups[n]
                        for (_, _, e, _) in cells.values()
                        if e is not None and e >> 13 & 1 == p
                    )
                    for p in (0, 1)
                ]
                planes.append(dict(n=n, prio=int(counts[1] > counts[0]), every=True))
        return planes

    @staticmethod
    def obj_levels(fr, regs, band, src):
        band_lines = set(band["lines"])
        return {
            s["prio"]
            for s in sprite_list(fr.oam, regs[1])
            if band_lines.intersection(place(src, s["y"], s["h"])[1])
            and -s["w"] < s["x"] - CROP_X < W
        }

    # -- sprites ---------------------------------------------------------------
    def obj_block(self, data, used, chunks):
        """Tile index of a sprite's tiles (1D OBJ mapping), allocating on demand.

        Blocks are aligned to their size; blocks shown this frame stay, others
        are evicted least-recently-shown first."""
        count = len(data) // 32
        base = self.obj_of.get(data)
        if base is None:
            starts = range(0, 1025 - count, count)
            base = next(
                (t for t in starts if all(x not in self.obj_owner for x in range(t, t + count))),
                None,
            )
            if base is None:
                best = None
                for t in starts:
                    owners = {self.obj_owner[x] for x in range(t, t + count) if x in self.obj_owner}
                    if owners & used:
                        continue
                    age = max(self.obj_blocks[o]["last"] for o in owners)
                    if best is None or age < best[0]:
                        best = (age, t, owners)
                if best is None:
                    self.stats["obj_overflow"] += 1
                    return None
                base = best[1]
                for o in best[2]:
                    block = self.obj_blocks.pop(o)
                    del self.obj_of[block["data"]]
                    for x in range(o, o + block["count"]):
                        del self.obj_owner[x]
            self.obj_blocks[base] = dict(data=data, count=count, last=self.frame_index)
            self.obj_of[data] = base
            for x in range(base, base + count):
                self.obj_owner[x] = base
        self.obj_blocks[base]["last"] = self.frame_index
        used.add(base)
        for i in range(count):
            pid = self.pool.id(data[i * 32 : i * 32 + 32])
            if self.vram.get(CHUNK_OBJ + base + i) != pid:
                chunks[CHUNK_OBJ + base + i] = pid
        return base

    def sprite_tiles(self, fr, s, base, second):
        """The sprite's SNES tiles in row-major order (1D OBJ layout)."""
        table, r, c = s["tile"] >> 8, s["tile"] >> 4 & 15, s["tile"] & 15
        return [
            self.pixels(
                fr.vram,
                ((second if table else base) + (((r + dy) & 15) * 16 + ((c + dx) & 15)) * 32)
                & 0xFFFF,
                4,
            )
            for dy in range(s["h"] // 8)
            for dx in range(s["w"] // 8)
        ]

    def sprite_grid(self, fr, s, base, second):
        """The sprite's pixels as displayed (flips applied), rows of palette indices."""
        grid = [[0] * s["w"] for _ in range(s["h"])]
        across = s["w"] // 8
        for k, pixels in enumerate(self.sprite_tiles(fr, s, base, second)):
            dy, dx = divmod(k, across)
            for p, v in enumerate(pixels):
                x, y = dx * 8 + (p & 7), dy * 8 + (p >> 3)
                if s["hflip"]:
                    x = s["w"] - 1 - x
                if s["vflip"]:
                    y = s["h"] - 1 - y
                grid[y][x] = v
        return grid

    def sprites(self, fr, src, bands, chunks):
        """OAM for one frame in 1D OBJ mapping.

        The SNES takes each pixel from the lowest-numbered opaque sprite and
        only then compares its priority with the backgrounds; the GBA lets a
        higher-priority sprite win over lower-numbered ones. So a sprite is
        made transparent wherever a lower-numbered sprite of lower GBA
        priority is opaque (CT's burning crater hides a white mask that way),
        which reproduces the SNES result."""
        hidden = [(0x0200, 0, 0)] * 128
        if not bands:
            return hidden
        line_band = {g: b for b in bands for g in b["lines"]}

        def regs_at(line):
            return fr.lines[min(src[line] + 1, 223)]["regs"]

        obsel = bands[0]["regs"][1]
        base = (obsel & 7) << 14
        second = base + (((obsel >> 3 & 3) + 1) << 13)
        replaced, overlay = set(), ()
        if self.ending_text:
            replaced, overlay = self.ending_text.sprites(fr, obsel, src)
        shown = []
        for index, s in enumerate(sprite_list(fr.oam, obsel)):
            if index in replaced:
                continue
            top, hits = place(src, s["y"], s["h"])
            lines = [g for g in hits if g in line_band]
            if not lines or not -s["w"] < s["x"] - CROP_X < W:
                continue
            band = line_band[lines[len(lines) // 2]]
            if not (band["regs"][0x2C] & 0x10 or objects_added(band["regs"])):
                continue
            level = (
                band["added_priority"]
                if object_added_at(regs_at(lines[len(lines) // 2]), s["x"] + s["w"] // 2)
                else band["obj_priority"][s["prio"]]
            )
            shown.append(dict(s, index=index, top=top, gba=level))
        grids = {}

        def grid(s):
            if s["index"] not in grids:
                grids[s["index"]] = self.sprite_grid(fr, s, base, second)
            return grids[s["index"]]

        used, out = set(), []
        for x, y, width, height, bank, data in overlay:
            tile = self.obj_block(data, used, chunks)
            if tile is None:
                raise ValueError("Staff text exceeds OBJ tile capacity")
            shape, size = GBA_SHAPE[(width, height)]
            line = min(max(y + height // 2, 0), H - 1)
            level = (
                line_band[line]["added_priority"]
                if replaced
                and line in line_band
                and object_added_at(regs_at(line), x + width // 2 + CROP_X)
                else 0
            )
            out.append(
                (
                    level,
                    len(out),
                    (y | shape << 14, x | size << 14, tile | level << 10 | bank << 12),
                )
            )
        for k, s in enumerate(shown):
            covers = [
                o
                for o in shown[:k]
                if o["gba"] > s["gba"]
                and (((o["x"] - s["x"]) & 0x1FF) < s["w"] or ((s["x"] - o["x"]) & 0x1FF) < o["w"])
                and (((o["y"] - s["y"]) & 0xFF) < s["h"] or ((s["y"] - o["y"]) & 0xFF) < o["h"])
            ]
            carved = False
            if covers:
                mine = [row[:] for row in grid(s)]
                for o in covers:
                    theirs = grid(o)
                    for y in range(s["h"]):
                        oy = (s["y"] + y - o["y"]) & 0xFF
                        if oy >= o["h"]:
                            continue
                        for x in range(s["w"]):
                            ox = (s["x"] + x - o["x"]) & 0x1FF
                            if ox < o["w"] and mine[y][x] and theirs[oy][ox]:
                                mine[y][x] = 0
                                carved = True
            bank = s["pal"]
            if carved:
                self.stats["obj_carved"] += 1
                data = b"".join(
                    gba4([mine[ty * 8 + y][tx * 8 + x] for y in range(8) for x in range(8)])
                    for ty in range(s["h"] // 8)
                    for tx in range(s["w"] // 8)
                )
                flips = 0
            else:
                data = b"".join(gba4(p) for p in self.sprite_tiles(fr, s, base, second))
                flips = s["hflip"] << 12 | s["vflip"] << 13
            if not any(data):
                continue
            tile = self.obj_block(data, used, chunks)
            if tile is None:
                continue
            shape, size = GBA_SHAPE[(s["w"], s["h"])]
            out.append(
                (
                    s["gba"],
                    len(out),
                    (
                        s["top"] | shape << 14,
                        ((s["x"] - CROP_X) & 0x1FF) | flips | size << 14,
                        tile | s["gba"] << 10 | bank << 12,
                    ),
                )
            )
        oam = [e for _, _, e in sorted(out)][:128]
        return oam + hidden[len(oam) :]

    # -- palettes ----------------------------------------------------------------
    @staticmethod
    def palettes(fr, main, fold, lines):
        if main is None:
            return [0] * 512
        regs = main["regs"]
        bri = regs[0] & 15
        fixed = lines[main["lines"][0]]["fixed"]
        cgwsel, cgadsub = regs[0x30], regs[0x31]
        bg = list(fr.cgram)
        obj = list(fr.cgram[128:256])
        # Fixed-colour math applies uniformly: fold it into the colours.
        if fold and not cgwsel & 2 and cgadsub & 0x3F and any(fixed):

            def apply(c):
                parts = [(c >> s) & 31 for s in (0, 5, 10)]
                parts = (
                    [max(0, p - f) for p, f in zip(parts, fixed)]
                    if cgadsub & 0x80
                    else [min(31, p + f) for p, f in zip(parts, fixed)]
                )
                if cgadsub & 0x40:
                    parts = [p >> 1 for p in parts]
                return parts[0] | parts[1] << 5 | parts[2] << 10

            if cgadsub & 0x0F:
                bg = [bg[0]] + [apply(c) for c in bg[1:]]
            if cgadsub & 0x20:
                bg[0] = apply(bg[0])
            if cgadsub & 0x10:
                obj = obj[:64] + [apply(c) for c in obj[64:]]

        def scale(c):
            return sum(((((c >> s) & 31) * bri + 7) // 15) << s for s in (0, 5, 10))

        bg = [scale(c & 0x7FFF) for c in bg]
        if main["mode"] not in (3, 4, 7):  # the modes with a 256-colour layer
            bg = bg[:128] + [0] * 128
        return bg + [scale(c & 0x7FFF) for c in obj] + [0] * 128


def audio_commands(state, previous, last, allowed=AUDIO_COMMANDS):
    """Original sound requests visible in the $1E00 shadow or APU port 0."""
    shadow = bytes(state.wram[0x1E00:0x1E04])
    port = bytes(state.fill[0x2140:0x2144])
    found = []
    if previous is not None:
        old_shadow = bytes(previous.wram[0x1E00:0x1E04])
        old_port = bytes(previous.fill[0x2140:0x2144])
        if shadow[0] and shadow != old_shadow:
            found.append(shadow)
        if port[0] != old_port[0] and port[1:] == shadow[1:] and port[0]:
            found.append(bytes([port[0]]) + shadow[1:])
    out = []
    for command in found:
        if command[0] in allowed and command != last[0]:
            out.append(command)
            last[0] = command
    return out


def black_lines(video):
    """Displayed lines that are entirely black in the original's output."""
    width, height, pitch, raw = video
    zero = bytes(width * 2)
    return {y for y in range(height) if raw[y * pitch : y * pitch + width * 2] == zero}


class Run:
    """Power-on oracle run that serializes every frame, keeping timing identical."""

    def __init__(self, rom_path):
        self.oracle = SnesOracle(rom_path)
        self.size = self.oracle.lib.retro_serialize_size()
        self.buf = C.create_string_buffer(self.size)

    def step(self):
        self.oracle.lib.retro_run()
        self.oracle.frame += 1
        self.oracle.lib.retro_serialize(self.buf, self.size)
        return SnesState(self.buf.raw)

    def close(self):
        self.oracle.lib.retro_unload_game()
        self.oracle.lib.retro_deinit()


def analyse_frame(state, rom, video):
    """What one displayed frame needs from the line chooser."""
    fr = Frame(state, rom, None)
    bottom = blank_from(state)
    dark = black_lines(video)
    shown = [
        y
        for y in range(bottom)
        if y not in dark
        and not (
            fr.lines[min(y + 1, 223)]["regs"][0] & 0x80
            or not fr.lines[min(y + 1, 223)]["regs"][0] & 15
        )
    ]
    weights = [0.0] * 224
    for y in shown:
        weights[y] += 0.05
    sprite_rows = set()
    for s in sprite_list(state.oam, fr.lines[100]["regs"][1]):
        if -s["w"] < s["x"] < 256:
            for i in range(s["h"]):
                row = (s["y"] + i) & 0xFF
                if row < 224:
                    weights[row] += 1
                    if row < bottom:
                        sprite_rows.add(row)
    keys = {y: Converter.band_key(fr.lines[min(y + 1, 223)]) for y in shown}
    counts = {}
    for key in keys.values():
        counts[key] = counts.get(key, 0) + 1
    majority = max(counts, key=counts.get) if counts else None
    hud = {y for y, key in keys.items() if key != majority}
    return dict(
        bottom=bottom,
        dark=not shown,
        weights=weights,
        hud=hud,
        location=state.wram[0x100] | state.wram[0x101] << 8 if fr.engine == FIELD_ENGINE else None,
        sprite_top=min(sprite_rows, default=None),
        sprite_bottom=max(sprite_rows, default=None),
    )


def follow_cast(scene, rest, room):
    """Per-frame windows into `rest` that keep every sprite's top in view and
    otherwise sit as low as they can, moving at most one line per frame.

    The target looks FOLLOW_LOOKAHEAD frames ahead, so the window rises before
    a sprite reaches its top edge and only lowers once it may stay lowered."""
    limit = len(rest) - room
    wanted = []
    for f in scene:
        if f["sprite_top"] is None:
            wanted.append(limit)
            continue
        top = rest.index(f["sprite_top"]) if f["sprite_top"] in rest else 0
        wanted.append(max(0, min(limit, top)))
    firsts = []
    for i in range(len(scene)):
        target = min(wanted[i : i + FOLLOW_LOOKAHEAD])
        if not firsts:
            firsts.append(target)
        else:
            step = max(-1, min(1, target - firsts[-1]))
            firsts.append(firsts[-1] + step)
    return firsts


def choose_sources(frames):
    """Choose, per scene, which original lines to show.

    160 of the original lines fit. Lines in a minority band (battle windows,
    the race's sky) are kept whole; the rest is one contiguous window chosen
    where the sprites and content are."""
    sources, scene = [], []

    def close_scene():
        if not scene:
            return
        bottom = min(f["bottom"] for f in scene)
        totals = [sum(f["weights"][y] for f in scene) for y in range(224)]
        hud = {y for y in range(bottom) if sum(y in f["hud"] for f in scene) * 2 >= len(scene)}
        if len(hud) > 96:
            hud = set()
        rest = [y for y in range(bottom) if y not in hud]
        room = H - len(hud)
        if (
            not hud
            and len(rest) > room
            and Counter(f["location"] for f in scene).most_common(1)[0][0] in FOLLOW_CAST_LOCATIONS
        ):
            for first in follow_cast(scene, rest, room):
                kept = rest[first : first + room]
                sources.append(kept + list(range(bottom, bottom + H - len(kept))))
            scene.clear()
            return
        if len(rest) > room:
            limit = len(rest) - room
            first = max(
                range(limit + 1),
                key=lambda i: (
                    sum(totals[y] for y in rest[i : i + room]),
                    -abs(i - limit // 2),
                ),
            )
            rest = rest[first : first + room]
        kept = sorted(hud | set(rest))
        kept += list(range(bottom, bottom + H - len(kept)))  # past the IRQ: black
        for _ in scene:
            sources.append(kept)
        scene.clear()

    # A new scene also starts where a HUD band appears or goes away (a field
    # scene cutting to a battle); flags shorter than 8 frames are ignored.
    flags = [bool(f["hud"]) for f in frames]
    i = 0
    while i < len(flags):
        j = i
        while j < len(flags) and flags[j] == flags[i]:
            j += 1
        if j - i < 8 and i:
            for k in range(i, j):
                flags[k] = flags[i - 1]
        i = j
    for f, flag in zip(frames, flags):
        if f["dark"]:
            close_scene()
            sources.append(None)
            continue
        if scene and scene[-1]["flag"] != flag:
            close_scene()
        f["flag"] = flag
        scene.append(f)
    close_scene()
    previous = list(range(24, 24 + H))
    for i, s in enumerate(sources):
        if s is None:
            sources[i] = previous
        else:
            previous = s
    return sources, [f["bottom"] for f in frames]
