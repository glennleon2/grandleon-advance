# Scene loading and naming performance

The October 25 update removes the resource rebuild when returning from a field
naming screen. Naming now uses native GBA background tiles and portrait, name
and cursor sprites. It borrows a bounded part of VRAM, saves it in the existing
menu scratch buffer, and restores it at VBlank. Field actor caches, palettes and
map rings remain resident. Cold startup naming still loads the following scene
normally.

The native naming backgrounds use the field dialogue borders and gradient.
Name letters and empty-slot underlines share the OBJ text palette. An empty
slot draws one reusable underline tile, and typing a letter replaces that OBJ
with the glyph. Both cursor triangles sit three pixels farther from the name.
The keyboard hand points at the middle of its key. Its inset cuff leaves the
preceding glyph clear.

Asset tests reconstruct all eight designs, seven portraits and both prompt
states. Separate checks cover all name glyphs, lowercase descenders and the 38,400-byte backup
budget.

Untouched field maps and packed collision properties now stay in cartridge ROM.
An original E4/E5 map-copy command acquires the existing writable RAM buffer for
the affected layer or collision properties before making its first change.
Returning to the scene starts from its original data. The bedroom curtain tests
still compare every map buffer with retained original-SNES hashes, including
offscreen cells. A native regression also checks the first collision copy,
subsequent writes and scene reload.

Initial GBA screen entries are composed during extraction. Rendering copies the
visible rows into the scrolling rings; changed metatiles retain the original
compositor. The smaller composite cache recovers about 22 KiB of EWRAM. DMA3
setup is protected against the VBlank upload queue interrupting its register
writes. Actors and source animation clocks retain their normal update cadence.

Dialogue layout uses direct small-font advances, bounded visible window copies
and an indexed lookup in the sorted source text catalog. Tests cover all 256
character advances and wrapping/pagination across all 663 extracted messages.
They also prove the reduced DMA spans cover every visible dialogue sprite word;
the larger battle HUD and world-label canvases keep their own full setup.

## Timing scope

The display commit counters were read while the controller route played with
music, through joining, candy, both Fair entries and the Telepod sequence up to
the arrival in Truce Canyon.

| Observed work | Maximum display interval |
| --- | --- |
| Ordinary Fair, joining and candy updates | 1 VBlank |
| Marle naming entry and return | 1 VBlank |
| Telepod cutscene, including dialogue and apparatus map changes | 1 VBlank |
| Cold Fair and Telepod scene changes | 2 VBlanks, about 33.5 ms |

Cold scene initialization still needs a two-frame interval in this route; this
is a bounded remaining loading cost, not a claim that every transition in the
game is instantaneous. The test requires every steady update and both naming
transitions to commit each VBlank, and limits the measured cold entries to two.
Physical GBA hardware and later scenes remain outside this timing claim.

`g_frame_costs[32][5]` records completed main work excluding IRQ time, raw logic,
render cost, preceding IRQ cost and scene/modal context, indexed by presentation
serial. This avoids confusing a partly prepared next frame with the one the
display just committed. `g_scene_load_profile` and `g_event_load_profile` split
cold initialization for further investigation.

