# Native Epoch crash (FF26)

FF26 runs natively in the playable build. The original C3 entry 6 logic
drives it, the art comes from the ROM, and a GBA presentation converts the
logic's PPU state each frame. The 991,876-byte recorded stream it replaces
is no longer linked.

## Source

The authority is the headerless USA SNES ROM, SHA256
`06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`.
The shared sequence overlay is decompressed from ROM offset `0x31313`.
BelthasarProject revision `9dcdf6261fa1b85ad282bfa82222350008633032`
provided readable leads; its assumption of an instantaneous main thread does
not preserve the original Epoch scaler's timing.

## Structure

| File | Job |
| --- | --- |
| `src/sequence/epoch_crash.c` | C3 entry 6: setup (7966..79F7, the 7A68 tables), scripts, NMI tasks, fades, palettes, OAM lists, matrix arithmetic and the circular window |
| `src/sequence/epoch_crash_picture.c` | The C3/3A97 picture task and its helpers |
| `src/sequence/epoch_crash_scale.c` | The resumable ship scaler (C3/0307) |
| `src/sequence/epoch_crash_display.c` | The GBA presentation: HDMA tables, Mode 7, cockpit band, windows, colour math, palette, OAM and ship tiles |
| `src/sequence/sequence_host.c` | FF26 load, the per-refresh update, the staged field return |
| `tools/extract_epoch_crash_assets.py` | 26,368 bytes of ROM art (below) |
| `tools/extract_epoch_crash_samples.py` | The recovered timing samples (below) |

`epoch_crash_open` loads the art and runs the setup without its first NMI;
the first `epoch_crash_frame` runs the NMI, the STZ block and the first logic
pass, as the original does on its first refresh. The host waits 31 refreshes
(`EPOCH_SETUP_FRAME`) before that first frame, the original's load interval.

### Presentation

The original draws two Mode 7 planes over a Mode 1 cockpit band. HDMA sets
the Mode 7 matrix, scroll, windows and colour math per line from tables the
logic keeps in WRAM. Each frame `epoch_crash_display.c` walks those tables
for source lines 0..211 and records only the lines where a channel's value
changes. It then converts each shown line (source lines 51..210, x 8..247)
with the same rules `tools/snes_frame_converter.py` applies to captured lines:
window regions, the blend from CGWSEL/CGADSUB and the fixed colour, the
Mode 7 reference point and the palette fold.

- BG2 (affine) is the Mode 7 plane. BG0 and BG1 are the cockpit's high- and
  low-priority tiles; priority-2 sprites sit between them. WIN1 covers the
  cockpit band, so only the cockpit shows there.
- The per-line registers go out by HBlank DMA from a two-page raster of
  14-word rows. A run of lines with the same window and blend words is
  written once; above the band only BG2's reference point changes per line.
  The blend for each colour-math setting is cached per page.
- The OAM shadow at $380B converts to GBA OAM each frame. CGRAM converts only
  when a colour, the math or the brightness changed.
- The ship: the logic records which source row feeds each of the 64 scaled
  rows (`CtEpochScaleRecipe`). When the original uploads ($824A), the display
  builds the 32 uploaded rows straight into OBJ tile order from that recipe.

### IWRAM

Two overlay images, both inside windows that existing banks already size,
so reserved IWRAM is unchanged:

| Bank | Section | Bytes | Window set by |
| --- | --- | ---: | --- |
| Frame bank | `.fast_epoch` (`EPOCH_HOT`) | 7,440 | `.fast_field`, 7,736 |
| Work bank | `.work_epoch` (`EPOCH_WORK`) | 1,544 | `.work_battle`, 1,760 |

The frame bank holds the change-record walk, the blend conversion, the
raster writers, the OAM conversion, the ship image builder and the Mode 7
matrix loop ($357B's lines). The work bank holds the scaler row and the
picture task's inner loop, as ARM. Sequence display selects both when FF26
begins, and neither changes until it ends, so logic can call into either.
The window conversion (`line_windows`) runs only where a line's settings
change and stays in ROM; moving it out of the frame bank measured no
change in the raster's cost.

All four files are built at -O2; this was measured, since they run every
NMI of the sequence. `epoch_crash_display.c` also disables `-fipa-ra`: Thumb
functions built with `-mthumb-interwork` return through `pop {r0}; bx r0`,
which `-fipa-ra` does not see, so a caller kept a pointer in r0 across the
call and lost every PPU write after the first.

## Recovered timing samples

Two inputs of the original depend on timing that no native rule reproduces,
so they are stored as samples recovered from the original's execution:

| Table | Bytes | What it is |
| --- | ---: | --- |
| `ct_epoch_scale_progress` | 1,713 | Per update, how far the main-thread scaler had got when the NMI arrived (it runs between NMIs, over several frames) |
| `ct_epoch_beam_draws` | 7,146 | 2,382 lightning draws that read the H/V counters, 3 bytes each |

These are inputs, not positions, OAM or pictures. The WRAM-only lightning
RNG stays arithmetic. `tools/extract_epoch_crash_samples.py` replays the
original and records both; 493 frames had equivalent draws, which are
collapsed.

## Pacing

The original updates once per refresh. Two updates and a picture do not fit
one GBA refresh, so a pass that catches up (two updates) shows the previous
picture once more instead of drawing (`sequence_host_skip_render`); the
next pass then runs one update and draws in time. Catch-up updates also skip
the OAM and CGRAM snapshots that only the drawn update needs
(`CtSequenceDisplay.catching_up`).

Measured in mGBA over the whole sequence with the same harness on each
cartridge (song 50 staged to marker 3, as in the field; a refresh is
280,896 cycles; work includes interrupt time):

| | Recorded stream | Native, first port | Native, faster loops | Native, audio mixed ahead |
| --- | ---: | ---: | ---: | ---: |
| Pictures shown | 1,738 | 1,633 | 1,700 | 1,719 |
| Late pictures | 2 | 53 | 19 | 1 |
| Refreshes that repeat a picture | 2 | 92 | 25 | 5 |
| Work per picture, median / 90th percentile | 187,653 / 213,515 | 223,652 / 256,016 | 224,356 / 255,548 | 132,155 / 156,186 |
| Work per picture, largest | 271,710 | 406,293 | 304,574 | 213,519 |

In the last column the music is mixed after the picture is handed to
VBlank, in what is left of the refresh (see "Audio mixed ahead" below), so
the work no longer includes the VBlank mixer's 85,000–95,000 cycles.

### Where the time went

Cost accumulators around the logic's tasks and the picture's steps (in a
test build only) found two stretches:

- **Updates 616–712, after the first dive.** $8042 makes $82D1 redraw the
  Mode 7 matrix twice an update, about 152 lines, each two 16/8 divisions
  and four words. That was 70,900 cycles an update (444 elsewhere), and the
  picture then walked both new tables, 57,000 cycles against 25,000. Pictures
  showed every third refresh.
- **Updates 5–35, the opening fade.** The brightness changes every update,
  so every colour was rebuilt: 60,000 cycles a picture (600 elsewhere).

Three changes, each producing the same values as before:

- `matrix_lines` (`epoch_crash_picture.c`) runs $357B's line loop as ARM in
  the frame bank with halfword stores and one reciprocal per line for both
  quotients, when the tables stay below $10000 on even addresses (the
  generic loop remains for anything else). GCC does not inline a Thumb
  function into ARM code, so the first version still called
  `sequence_div16x8` through interworking veneers twice a line. $82D1 now
  costs 23,400 cycles an update (14,500 of it the loop) and an update
  62,000 instead of 109,000.
- `walk_matrix` skips the lines above the view, keeping only the last unit,
  and reads a repeat-mode run's units as halfwords: 35,000 cycles a picture
  in that stretch instead of 50,000.
- With no colour math folded in, `scale_palette` scales the 256 colours in
  one loop and copies the OBJ half, which then equals the BG half.

The changes add 832 cartridge bytes; RAM is unchanged.

### Audio mixed ahead

Field play and battles already mix the next audio page in the foreground
once the frame is handed to VBlank (the three-page mixer in `audio.md`).
Native sequences now do the same: after C3's main thread has built the
next picture, `audio_prepare_present` mixes the next page in the rest of
the refresh, and VBlank only publishes it. Over FF26 the mixer ran ahead
3,473 times, crossed into VBlank 25 times and never missed its DMA
deadline; 5 attempts were refused for lack of time and mixed in VBlank as
before.

The audio command log over the sequence is identical with and without it.
The rendered output is identical except for five refreshes near the end,
where neither build mixes ahead (the sequence presents through the plain
path there). In that stretch one 16-byte FIFO refill lands one refill
earlier or later in each build, at different moments, and the two outputs
are the same samples offset by 16 GBA samples until both have slipped.

### Late pictures left

- One, at update 1695: a 7-refresh hold, the black interval before the
  field returns.
- Before audio was mixed ahead, 18 more were one refresh late: 8 in the
  first dive (updates 459–518), 5 after it (617–694), 3 in the opening and
  single ones at updates 248 and 364.

The native sequence shows fewer pictures than the recording because
catch-up passes skip one and because it ends with the music, earlier.

## Art

`tools/extract_epoch_crash_assets.py` extracts **26,368 bytes** directly from
ROM packets.

| Asset | Bytes |
| --- | ---: |
| Mode-7 characters | 8,192 |
| One 64×64 map quadrant, repeated by the renderer | 4,096 |
| One packed tile set shared by backdrop and sprites | 9,216 |
| Seven backdrop map rows | 448 |
| Palette packet and tail | 320 |
| Ship and reachable static overflow pixels | 4,096 |

The written graphics regions and scaler source match all 1,713 original
setup and live snapshots, frames 31–1743. The source repeats the same
quadrant four times; storing one avoids a 12,288-byte duplicate map.

## Differences from the recording

Pictures were compared with the recorded stream update by update:

- **Row 116** (the first cockpit row) shows VRAM the sequence never
  writes, so it differs from the recording by 110 pixels on every picture.
- **Early ship** (updates 0–300): a further 22–45 pixels on some pictures
  around the small ship sprite.
- **The dives** (updates ~360–620 and ~800–1050): the recording shows the top
  5–37 rows black. The SNES draws the Mode 7 plane there, as the native
  picture does; the black rows came from the stream's conversion.
- **The bottom fade**: source lines 176–197 subtract a grey that ramps from
  10 to 31. The GBA has one brightness step per line, applied as the
  converter does (the grey's value, at most 16), so those rows go black
  where the SNES keeps the brightest lava lit. The recording has the same
  approximation.
- **The ending** follows song 50's marker as the original script does, about
  16 updates earlier than the recording.

## Size

Built from the same sources with and without the change:

| | Recorded stream | Native | Change |
| --- | ---: | ---: | ---: |
| Cartridge | 19,974,524 | 19,534,980 | -439,544 |
| EWRAM | 261,508 | 261,508 | 0 |
| IWRAM | 30,624 | 30,624 | 0 |

The stream section loses FF26's 434,404 bytes of commands and the 63,808
bytes of shared tile pool that only FF26 uploaded (498,236 bytes);
`tools/extract_sequence_streams.py` retires a selector that is no longer
admitted and renumbers the other streams' pool references, so their
commands keep their size. The native sequence adds 58,692 bytes: the four
source files, 26,368 bytes of art, 8,859 bytes of timing samples and the
two IWRAM images (9,016 bytes) stored in ROM.

## Verification

- `tools/checks/test_epoch_crash_logic.py --continuous --ship-pixels --timing`
  runs the native logic on emulated ARM through all 1,712 original updates
  to END against the original's WRAM, its six audio posts and their update
  numbers, and the ship tiles the original uploads, with the scaler driven
  by the recovered progress samples.
- Every remaining captured sequence (FF23, FF2B, FF2E, FF2F, FF2A, FF2D,
  FF9B; 45,297 video frames) shows identical pixels on every frame on both
  cartridges, with the same peak work and no repeated refreshes.
- All 106 checkpoint replay captures are byte-identical on both cartridges.
- `tools/checks/sequence_pacing.py 0x26 --check` passes (see "Sequence pacing
  gate" in `performance.md`).
- The matrix walk was checked against the previous walk on every call in a
  test build (76 calls over the sequence, no differing word); the logic
  harness covers `matrix_lines`. Pictures for the same update are identical
  between the builds except where presentation timing changed (the opening
  and the stretches above), where a picture used to be drawn late.
- `tools/checks/test_epoch_scale_rows.py` (966 rows, 49 cases) and
  `tools/checks/test_epoch_scale_work.py` (459 interruptions, 36 jobs) pass; the
  peak native scaler advance is 81,805 cycles.
- The ARM unit cartridge passes 888,928 assertions with zero failed suites,
  and the checkpoint replay passes all 663 checks.

## Reproduction

```powershell
python tools/checks/test_epoch_crash_logic.py --continuous --ship-pixels --timing
python tools/checks/test_epoch_scale_rows.py
python tools/checks/test_epoch_scale_work.py
python tools/extract_epoch_crash_assets.py --verify-source
python tools/extract_epoch_crash_samples.py --out build/generated
```
