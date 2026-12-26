# Additional original field screen services

The October28 pass ports the state writers and frame services for FF97–9A.
They use the unchanged USA source image, SHA256
`06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`.
They do not replace original scene scripts with scene-specific equivalents.

| Selector | Original writer / frame service | Native behavior |
| --- | --- | --- |
| FF92–95 | C0:405D / C0:22D8 and C3:01E4 | Opens or closes a curtain from either side over 32 field visits. The original edge accumulator drives the existing raster window. |
| FF97 | C0:4191 / 232A | Arms a growing circle color window from three literal center/radius operands. The final aperture persists after the service completes. |
| FF98 | C0:41B0 / 238A | Closes that color window one radius per visit, then disables its window and restores the original fixed-color selection on the next visit. |
| FF99 | C0:41B4 / 2514 | Publishes the original BG3 window, fixed scroll values and radius41 circle for two successive service visits. BG2 uses its independent vertical scroll while BG3 uses the aperture. |
| FF9A | C0:41B8 / 2589 | Publishes the radius39 circle and uses BG3 as the main screen and BG1/BG2/OBJ as the additive sub-screen. Only the main screen uses the layer window. BG1 and BG2 scroll independently. |

The circle builder now implements C3:0077's separate mode1, used by FF97/98.
Its lower half mirrors every second upper row; a conventional symmetrical
circle would give the wrong table. The existing mode0 gate-iris API retains
its original fixtures. Both modes preserve source carry, clipping and byte
edge cases, including FF97's zero-radius-limit underflow to a published255.

`FieldSequence` keeps four native bytes for the last published aperture. This
retained display state is separate from the active source frame service:
completion alone does not erase a window. Other field screen owners clear it.
The renderer can reuse its existing224-line scratch and double-buffered
160-line hardware-window output without allocating another scanline buffer.

Scenes 265 and 429 share source map packet 144. Its normal GBA layout
combines the low bands of BG1 and BG2. While FF99 or FF9A owns the display,
the renderer gives each its own slot by sharing one slot between BG3's
disjoint priority bands. In FF99 the source BG3 low band is transparent in
the fixed aperture. In FF9A both BG3 bands are above the sub screen. The
ordinary layout returns when the effect ends, using the same source tiles.

The curtain service keeps the source's 224 edge bytes between visits and
uses the same window output as the other field effects. It shows the
complement of the inclusive SNES Window 2 span, cropped from source (8,32)
to the GBA view. The GBA beam supplies the timing-dependent seed. The source
random table, per-row arithmetic, direction and completion visit are shared
by all four selectors.

## Evidence and validation

`build/re/rea-field-sequences-20261028.json` retains the complete read-only
REA observations. The key records are:

- `ev_deb9e87cb674e8793ed5680727360310fe9711d33d3daf8ac21d5d7c2c7b8320`
  observes FF's field/overlay split and screen jump dispatch.
- `ev_ae92877b38901336c83102f05dd7ca078ddf285043fae5694227b11da479a02f`
  observes FF96 reset and FF97–9E state writers.
- `ev_8987d508c3db32d5c26daaaaa80c753c5ca94787eeb1b1fe006bbe265aea298f`
  observes the new circle/window frame services and their original register
  and fixed-scroll writes.
- `ev_a019cde062b0c6c46c14558399ef281c5b714225a3201d36d7ecc71633ce6a56`
  observes mode1's distinct lower-half mirror.
- `ev_57f4aaf10d8bdc7e8654661771057787b397ccf607e47f86f9f7a325937a76a4`
  and `ev_3f0b8e1bf7d5c76e92c6d2e13eb085c7907081bc56939b7f396e0797ec914af2`
  observe the curtain accumulator and beam-derived seed. `python
  tools/checks/test_field_wipe_rom.py` executes all four selectors in the original
  ROM, checks their alternating HDMA pages and exit flags, and supplies the
  seed and edge-table fixtures for `tests/test_iris.c`.

`python tools/checks/test_field_sequence_rom.py` executes the original65816 leaves
in isolated scratch RAM. Its six suites cover command operands, opening and
closing deadlines, byte underflow, both two-visit fixed windows and ten
complete448-byte mode1 raster hashes. It also checks the original map tiles
that permit the FF99/9A layout. The existing three iris source suites
also pass. These tests do not patch an emulator, ROM or live save.

`tests/test_field_sequence.c` checks those independent raster fixtures and
the native lifecycle for every possible radius limit, including persistent
apertures and supersession. It reuses the completed world-test arena, avoiding
another permanent EventVm allocation. Its actual ARM result belongs to the
integrated build report; a passing original-ROM fixture alone does not establish
native execution or an earned story route.

## Remaining boundaries

FE and FF97/98 write both source screen-mask shadows. The shared
[field colour-window path](color-tint.md#field-events) reproduces fixed RGB
with spare background layers and palettes, and uses live color math targets
for additive room layouts with a separate subscreen. Cases that need more
GBA layers, a per-pixel fixed fallback behind a subscreen, or clipping through
an OBJ piece stay partial in the static audit.

FF96 is a cold-reset ownership transfer, separately handled by the main host.
FF9B transfers the current room to C3 entry 5. The
[sequence stream player](event-services.md#captured-sequences) runs its
portal overlay on the live room. The [caption and map-pulse update](field-caption.md)
adds FF9E's 106-VBlank ownership, handshake and mode 80 raster. FF9E's
live TM and window-mask shadows are separate from its script-visible layer
designation. Its copied BG2 uses the shared layer layout and wave raster.
