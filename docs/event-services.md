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

A won race was compared with the USA ROM in both variants, with Johnny set back
4,096 units on the last stretch of each. The ROM falls silent at the line and loads the victory song for 39 frames (FF00) or
37 (FF09); the bikes ride on, their pictures keep their size and the camera waits.
The song is heard 46 frames after the line. `RACE_SONG_FRAMES` holds both races for
38 frames, so the camera script starts within one frame of the ROM's, and
`RACE_SONG_LEAD` brings the song in on the 46th. From the script's first frame the
camera, lanes, brightness, script position and score agree on every one of the 1,139
frames to the field reload. `tools/checks/race_finish_test.py` rides each ending on the cartridge.

The overlay's scripts and code can start 107 tasks, hooks and script calls. Each one
that an admitted selector reaches has a native routine.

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

## Cutscene sequences

Every FF selector that plays a C3 sequence runs its original logic on the
cartridge; none plays a recording. The endings and FF9B are described in
[native-cutscenes.md](native-cutscenes.md), FF23 and FF63 with the demo
([attract-demo.md](attract-demo.md)), FF24 in
[native-lavos-fall.md](native-lavos-fall.md) and FF26 in
[native-epoch-crash.md](native-epoch-crash.md).

`tools/extract_sequence_streams.py` still plays a sequence on the SNES oracle for the
probes and checks, and records FF24's display for one asset: the lines the original
leaves black. `data/sequence-streams.json` lists what it can start.

FF2A and FF2E hold their last picture, and the original soft-reset chord works there.

```powershell
python tools/checks/sequence_route_test.py 0x2a --frames 18900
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
