# Compact UI font provenance

Source: [Adafruit-GFX-Library glcdfont.c](https://github.com/adafruit/Adafruit-GFX-Library/blob/master/glcdfont.c),
reviewed 2026-10-21. Exact source Git blob SHA:
`535da3a396867b55e88dcee7c806ec83f43bd9f3`.
The upstream [BSD license](https://github.com/adafruit/Adafruit-GFX-Library/blob/master/license.txt)
is retained in `LICENSE.txt` (license Git blob
`7492e93a134119acae08098a6f7fe1e81d1b3122`). This is a BSD license, not MIT.

Only the 96 glyphs for ASCII32..127 are included in `caption_font.c`, beside this
file. `tools/port_font.py` reads it for the damage numbers, the place captions and the
staff's names; the menus have their own font (`third_party/x11-misc-fixed`).
Each glyph uses five columns, bit0 at the top and bit6 at the bottom,
with a fixed6-pixel advance. Lowercase letters are the upstream glyphs, so
dialogue shows the original mixed case; g, j, p, q and y keep their eighth
descender row. The comma is moved up one pixel to keep its complete mark inside
the seven-row cell. No image resizing, filtering or SNES-font shrinking is involved.

No upstream build scripts, platform headers, code or instructions were imported.
The original Chrono Trigger font remains available in generated assets; this
independent font is the user's chosen compact GBA UI presentation.
