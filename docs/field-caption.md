# Original field captions and map pulse

The October29 pass adds the original field-caption command family and FF9E's
blocking map pulse. These are shared services used by original event programs,
including staff scenes. They do not establish a complete playable ending.

`tools/extract_field_caption.py` reads the unchanged USA image SHA256
`06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`.
It retains all47 text records at FD:A000 (2001bytes, followed by non-table
code). Extraction rejects lines wider than32cells and records outside that
table fault explicitly. The original font at FD:0000 is not carried: the
renderer sets each line in the port's 5x7 caption letters ([DIV-009](source-divergences.md)).
Letters use palette0 entry13, the lightest color of source2bpp palette3, so
palette fades still apply. They have no shadow: some endings load three equally
bright colors there, which would blur it into the letters.

The source writers remain distinct:29 selects a record and arms the detached
BG3 caption plane;2A/2B request independent clears of its two32-row pages;
32 requests one record;2C resets fraction accumulators and sets16-bit scroll
words from the literal operands times8;2F sets its row and column.2A/2B/2C/32
yield the original object visit. Main-loop text conversion publishes one line
per visit, preserving blank slash lines, final-record row spacing, the period
glyph and the fixed source attribute. One NMI arm then commits at most one
clear or line, with the source first-page/second-page/line priority.

The retained native plane uses2048tile-indexbytes and32linebytes. The original
attribute is constant, so storing another16-bit word per cell is unnecessary.
The renderer owns GBA layer placement and the adaptation to the smaller LCD.

`field_caption_compose` turns the plane's cells into proportional text: one
blank column between letters and five between words, each line starting at its
source column. It draws whole letters from an864-byte table that
`extract_field_caption.py` sets out from the caption letters, draws only the21 rows in
view, shares equal tiles through a hash and fits
the128 free tiles of character block3. The tiles are staged in the menu
scratch behind the map, so no buffer is added. It runs when the plane, the page
size or the scroll's eight-pixel step changes, not on every frame.

The plane keeps the source VRAM word order from 7000. Its page layout comes
from `$0BE9`: C0:0AF6 copies it to `$1D86` and C0:0670 ORs that into BG3SC.
The load default is size 1 (64x32, the second page to the right of the
first); 29 with bit 7 set stores 2 (32x64, the second page below). The GBA's
512x256 and 256x512 text screens use the same word order, so the renderer
only selects the size. The caption replaces the map's BG3, so it takes the
GBA layer that shows only that plane; the map's other planes keep their
layers. Only a map with no such layer gives the caption GBA BG3.

FF9E executes the original106-VBlank transfer ownership:33initial frames,
20growing circles,32held circles,20shrinking circles and one restored frame.
Actors, player and ordinary field services pause during that inner loop;
audio and rendering keep running. Its circle uses source mode80: rows outside
the current aperture persist. A conventional newly cleared circle on every
frame would discard that behavior. C0:75E9 copies BG1's tiles into BG2 from
the camera's eight-pixel origin. The aperture masks BG1 so the copied BG2 and
sprites show through it. The source's sixteen-line horizontal wave drives the
copy, which remains after the wave and aperture clear. The renderer uses the
shared layer layout and scanline scratch for the copy and wave. Its coordinates
follow the handheld field crop. FF9B is a separate
sequence, `src/sequence/portal.c`.

The related DD/DE correction mirrors the original live loader bytes0100..104;
DE also writes011E=1. These returning instructions stage the next engine's
location without immediately loading it. The credits/time-tunnel host can now
reboot through the exact original staged destination.

`tools/checks/test_field_caption_rom.py` executes original65816 instructions for all47
caption-plane hashes, literal request/scroll writers, page wrap, DD/DE loader
mirrors and FF9E's106waits. VRAM rebuild, frame housekeeping and VBlank calls
are explicit boundaries in the pulse fixture; their internals are not claimed
covered.72cumulative mode80 raster hashes separately execute the original
C3circle routine. Native ARM assertions in `tests/test_field_sequence.c` and
`tests/test_events.c` consume those independent fixtures. Their integrated ARM
and controller outcomes belong to the final build report, not to a source-only
test result.

The read-only source observations are retained in
`build/re/rea-field-caption-pulse-services-20261029.json`, Evidence
`ev_3c9fa426a1140ca9917b5aca7e5382c0c53171704ba904a691fdda849e8e9139`,
and the mode-bit observations in
`build/re/rea-field-caption-pulse-20261029.json`. Neither source-ROM inspection
nor prepared native fixtures establish uninterrupted earned story progression,
full ending support or physical-hardware behavior.
