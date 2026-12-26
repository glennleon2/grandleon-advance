"""Store scene palettes as sixteen row numbers into one table of 16-colour rows.

The SNES and DS scenes repeat many of the same 16-colour rows across their
256-colour palettes. Each distinct row is stored once in ct_palette_rows and a
palette becomes sixteen row numbers. The cartridge reads colour i as
ct_palette_rows[rows[i >> 4]][i & 15] (src/storage/palette_rows.h). Palettes are copied
into RAM on scene entry and afterwards read a few colours at a time, outside
the frame's drawing loops.
"""

from __future__ import annotations

from extract_assets import c_array

ROWS_NAME = "ct_palette_rows"
COLOURS = 256
ROW_COLOURS = 16
MAX_ROWS = 1 << 16


class PaletteRows:
    """The shared row table and the row-number arrays that refer to it."""

    def __init__(self):
        self.rows = []
        self.lookup = {}
        self.arrays = {}  # (linkage, numbers) -> C name
        self.sources = {}  # (linkage, source array) -> C name
        self.palettes = 0
        self.raw_bytes = 0
        self.index_bytes = 0

    def numbers(self, colours, name, linkage=""):
        """Row-number array for the palette array `name`: (C name, its
        definition, or None when the same numbers are already defined with
        this linkage)."""
        if (linkage, name) in self.sources:
            return self.sources[linkage, name], None
        if len(colours) != COLOURS:
            raise ValueError(f"Scene palette {name} has {len(colours)} colours")
        numbers = []
        for at in range(0, COLOURS, ROW_COLOURS):
            row = tuple(colours[at : at + ROW_COLOURS])
            if row not in self.lookup:
                self.lookup[row] = len(self.rows)
                self.rows.append(row)
            numbers.append(self.lookup[row])
        if len(self.rows) > MAX_ROWS:
            raise ValueError("Palette row table exceeds 16-bit row numbers")
        if self.expand(numbers) != list(colours):
            raise ValueError(f"Row numbers do not reproduce palette {name}")
        self.palettes += 1
        self.raw_bytes += COLOURS * 2
        key = linkage, tuple(numbers)
        if key in self.arrays:
            self.sources[linkage, name] = self.arrays[key]
            return self.arrays[key], None
        ref = name + "_rows"
        self.arrays[key] = self.sources[linkage, name] = ref
        self.index_bytes += ROW_COLOURS * 2
        return ref, linkage + c_array(ref, "uint16_t", f"[{ROW_COLOURS}]", numbers, ROW_COLOURS)

    def expand(self, numbers):
        return [colour for number in numbers for colour in self.rows[number]]

    def table(self):
        """The shared row table, defined once in opening_runtime.c."""
        body = ",\n".join("    {" + ",".join(map(str, row)) + "}" for row in self.rows)
        return f"const uint16_t {ROWS_NAME}[{len(self.rows)}][{ROW_COLOURS}] __attribute__((aligned(4))) = {{\n{body}\n}};\n"

    def report(self):
        return dict(
            palettes=self.palettes,
            distinct_rows=len(self.rows),
            raw_bytes=self.raw_bytes,
            stored_bytes=len(self.rows) * ROW_COLOURS * 2 + self.index_bytes,
        )
