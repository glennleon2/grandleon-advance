# Menu font provenance

Source: `6x10.bdf` (`-Misc-Fixed-Medium-R-Normal--10-100-75-75-C-60-ISO10646-1`,
revision 1.35) from Markus Kuhn's
[Unicode fonts for X11](https://www.cl.cam.ac.uk/~mgk25/ucs-fonts.html).
SHA-256 `bb14d95828990eb3ada68a24d716ae640a674cd75ab6caca17c798e4cb385849`.
The file's own notice reads "Public domain terminal emulator font.  Share and
enjoy.", so no license text comes with it.

`src/render/ui_font.c` holds the glyphs of ASCII 32 to 126 and `é` as five
columns of ten rows with the font's own six-pixel advance. The full stop and the
colon are one row higher than in the source, so that they stand on the letters'
baseline; no other glyph is changed.
Character 127, a small house, is not in the source; it is the shape the port
already had.
