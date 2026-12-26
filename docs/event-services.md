# Event service registry

`data/event-services.json` is the one place to admit a field service.
`tools/event_services.py` generates the VM's 256-byte `event_ff_actions` dispatch
table in ROM, and `tools/checks/event_audit.py` takes its status from the same rows.
A second admission list can no longer drift out of step with the VM.

## Adding a service

- **FF selector:** add a row naming its action. If an existing action fits, no C
  changes are needed. A new action goes in `FF_ACTIONS` and the matching `event_vm.h`
  enum, plus one `case` in the `FF` handler. Re-run `tools/extract_events.py`.
- **Engine address a script touches:** add a `memory` row. Status `native` or
  `partial` must cite code as `file:text`, and the test checks that text exists.
  `retained` means the byte is stored but has no consumer. `gap` means known missing work.

`python tools/checks/test_event_services.py` (run from `tools/`) fails if a literal script
address has no row, a cited consumer disappears, or rows overlap.
`check_generated_assets.py` rejects a stale table.

## Ported in this pass

| Behaviour | Source | Native |
| --- | --- | --- |
| Lab 32 race (FF00, FF09) | C3 overlay | `sequence_host` runs the interactive race and reads three 4 KiB source pages |
| Game-over planet (FF07) | C3 entry 7 | Button, fade and cold reset through boot |
| Player movement box | C0/7477, C0/9175, 1D1A..1D | Seeded from the source header or BG1 dimensions. Scripts can replace the box. |
| Layer designation | C0/A40B, C0/A509, 0BD7/0BD8 | Seeded from each original map. Layers in neither mask are hidden. |
| Color math defaults | C0/A40B, C0/3D6B, 0BDF/0BE0 | F1/00 restores the original room setting. FE and FF97/98 write both window-mask shadows. |
| Direct live-palette writes | 4A..4E to 7E:2200..23FF | Marked dirty for upload |
| Epoch crash (FF26) | C3 entry 6, ROM art | `epoch_crash.c` runs the original scripts and tasks; `epoch_crash_display.c` converts its PPU state each frame. See `native-epoch-crash.md`. |

## Dialogue timing

`03 nn` pauses typing for nn*15 frames at every text speed, and A does not skip it
(C0/21A8). `03 00` closes the box and `09`/`0A` turn the page with no press (C0/2096,
21D8). The renderer reports a finished page through `dialogue_shown`, so a self-turning
page is always seen first.

## Attract demo battles

7E:29AC selects the commands the three attract battles play by themselves. C1/B725 loads
them only when `D8`'s operand has bit 20, the same bit that skips rewards. Every such `D8`
(scenes 125, 134, 135, 173) runs behind a test of 7F:0057 bit 2, and only scenes 431 and 433
set that bit. The native battle plays the records when the attract demo runs natively
(`g_attract_native`); see "Step 2: demo battles" in `docs/attract-demo.md`.
`test_event_services.py` fails if a story path to them appears in the scripts.

## Byte search limits

The `retained` "no reader" rows come from absolute and long addressing searches. Direct-page
reads are not excluded: 7E:01FA looked unread until C0/1BC4's `LDA $FA` turned up.

## Verification and limits

`tools/checks/sequence_route_test.py <selector>` loads a checkpoint and posts the request
the `FF` handler posts. Both Lab 32 variants reached the staged field and the
game-over planet reached its reset. The Lab 32 HUD retains its upper and lower
rows in the GBA crop. The USA ROM's idle FF00 and FF09 replays take 2,846
video frames from C3 entry to field reload. The first race update is on frame
77 and the last is on frame 2,815. The native host preserves the lead-in and
return intervals. The race samples one controller state per VBlank. Its
scaler writes packed sprite pixels, and the next bike frame is prepared
after queuing the current picture. The scaler keeps its row counters and
original 16-bit arithmetic in ARM registers and publishes the WRAM scratch
values at the end of each pass. This gives the sprite preparation time to
finish without delaying the next visible update. The field renderer and
native sequence kernels share an IWRAM window, with audio and IRQ code resident.

Run `python tools/checks/sequence_route_test.py 0x09 --frames 3000 --compare-snes`
to compare the duration, update count, final race state and visible
presentation gaps. Both idle variants match 2,846 refreshes in mGBA.
The only repeated refreshes occur during the black load and return intervals.
The route harness uses prepared field entries and emulated hardware.

- The movement box starts with the original location header or BG1 dimensions
  when C0/7477 sees the high bit set. C0/9175 tests the current foot tile and
  rejects each outward direction independently.
- Original display masks also drive the color windows and the split FF99/9A
  composition. An ordinary layer baked from two source planes still shares a
  scroll and mask until an effect provides a separate layout.

## Captured sequences

`data/sequence-streams.json` configures the source oracle and display conversion.
To add a capture, define its source entry and give it action `SEQUENCE` and consumer
`captured sequence stream` in the registry. The build checks the admitted specs,
source ROM and generated file hashes before reusing a capture. A sequence that
depends on state left by another selector can name it with `after`. Branches
can share identical encoded frames with `share_prefix` and keep independent
endings. Playback preserves the decode history at the branch boundary.

| Selector | Frames | Stored bytes |
| --- | --- | --- |
| FF23 night panorama: native C3 entry 3 since its capture was retired | none | 0 |
| FF24 Lavos falls | 1,765 | 2,788,436 |
| FF2A full credits and ending card | 17,952, then hold | ~0.99 MB |
| FF2B ending world view | 5,565 | ~0.28 MB |
| FF2D Dream Team credits and ending card | 800, then hold | ~0.5 MiB |
| FF2E credits and ending card | 10,434 source frames, then hold | Shared opening with FF2F |
| FF2F credits and staged field return | 5,868 source frames | Shared opening with FF2E |
| FF9B Magus's summoning portal | 1,181 | ~0.27 MB |

FF2E and FF2F show every third source frame and keep the source running time.
FF2A, FF2D and FF2E hold the final captured image. The Dream Team
card holds its last star positions. The original soft-reset chord remains
available on all three. FF2A and FF2E share the original 15-bit card.
FF2A keeps the sound request that occurs after the card appears.
The staff text in these streams is set in the port's menu font
([DIV-009](source-divergences.md)). `tools/ending_text.py` decodes the original
pages and rolls and matches them against every captured frame, so an unknown
line stops the extraction.

Three converter rules make that text and its pictures visible:

- The fireworks, the large letters and part of the balloon are sub-screen
  sprites that the main screen's window hides and the color math adds onto the
  picture. The converter keeps such sprites enabled outside the window and puts
  them behind the backgrounds, as the second target of the GBA's blending.
- The fixed color folded into a palette is read from the first line shown on the
  GBA, not from source line 0, which the Dream Team roll's edge fade makes black.
- Mode 4 has a 256-color layer, so its upper 128 colors are kept. Without them the
  planet behind the roll lost its clouds and coasts.
Other 256-colour (mode 3) layers stay 256-colour: the converter stores them as GBA
8bpp tiles (BGCNT bit 7) in even-aligned slot pairs, indexing the SNES CGRAM, which
the GBA BG palette carries unchanged in that mode. It used to reduce each tile to its
most used 16-colour row, which left black and miscoloured squares in the planet
behind FF2A's and FF2E's credits.
The 8bpp tiles add 9,280 bytes to the shared chunk pool (565,248 to 574,528);
the encoded streams change by under 150 bytes, with no slot overflow in any stream.
The capture check covers the specs, ROM and outputs but not the converter, so a
converter change needs a full recapture (`extract()`), not the build's re-encode.

Use `compact_raster` when an affine stream has long perspective spans.
The packer encodes a span only when its equations reproduce every raster
word in that span. All other scanlines keep their literal values.

Use `live_field` for C3 Mode 1 overlays with the same layer allocation as
FF9B. The extractor starts in the source room and stores the BG3 tiles
used by the effect along with OAM, windows, scanline scroll and audio.
The player keeps the current room's BG1 and BG2 tilemaps,
including the port's composite layers. GBA compositing applies window and
mosaic state to each native composite as a unit.

```powershell
python tools/checks/sequence_route_test.py 0x2a --frames 18300
python tools/checks/sequence_route_test.py 0x9b --frames 1300 --checkpoint boss-magus --destination 0x10f
```

## Remaining gaps

- **Attract:** 60 and 63 run natively (C3 entries 0 and 3) when the native demo runs; see `docs/attract-demo.md`.
- **Tile animation:** the twelve source slots advance independently and read
  their writable rate words. Tracks 10 and 11 are inactive in scene 167's
  source tileset, so its writes there have no visible effect.
- **Packets:** 24 of the 513 event slots point to four unusable source packets.
  The eight location headers that reference them have no incoming literal
  field transfer, field exit or active world entrance in the admitted data.
- **Field colors:** FD:E39C map palette cycles and event ramps share the two
  source palette pages and service slots. BG colors and bound composite
  colors use the live page. Unbound composites and virtual sprite palettes
  still adapt the original ranges. Polygon color windows use GBA brightness.

Five additional field rooms use the original camera box over a wrapped tile
grid. The same grid lookup is used for properties and exits. The field
movement box is loaded separately and rejects individual directions using the
player's current source tile. Script velocity seeds the same candidate before
the controller adds movement, as in C0:88E5 and C0:9175.

Locations with an original event packet and disabled BG graphics selectors
share the field loader's blank stage. The stage retains its own camera bounds,
actors, text, palettes and transitions. Scene 433 uses this same path for its
title and attract handoffs. The native introduction retains its own host.

The Blackbird and Lavos world-map handoffs use the same original script call
and field loader as other world events. C2:7C48 and C2:7C4F write the saved
story bytes before the original branches exit to scenes 107 or 467. The
source also supplies the BG3 drift for the 2300 A.D. and Antiquity world maps
and the four-visit BG1 nudge in the world-5 flyover.

## Select map

Field maps draw a parchment outline of their floor from the collision words
when Select opens it (`src/render/render_area_map.inc`, described in
[field-menus.md](field-menus.md#area-map)); world maps draw from the live maps.
No Select pictures are stored; the field ones alone took 4.19 MB.
