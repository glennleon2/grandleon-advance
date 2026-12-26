# Native cutscenes

The C3 sequences `FF2A`, `FF2B`, `FF2D`, `FF2E`, `FF2F` and `FF9B` run the original's
scripts and tasks on the cartridge and draw them with art unpacked from the ROM. They
once played from recorded picture commands of 1,277,292 bytes. This page lists what the
six ask of the SNES, how the GBA shows it, and what the result costs. `FF26`,
`FF23`/`FF63` and `FF24` have their own pages.

Frame numbers count video frames from the first frame of the sequence. They
and every register value below were read from complete runs of the USA ROM. The
routines are in the overlay the ROM expands to `$7E:3000`.

## What each sequence uses

"Per line" means HDMA. `TM`/`TS` are the main and sub screens, `CGADSUB` the
colour math selection.

### FF2D, the Dream Team stars (entry 13, setup `$7E:8EA8`)

| Frames | Mode | What is shown |
| --- | --- | --- |
| 0-47 | blank | VRAM packets `$D5`, `$33`, `$AE`, `$8D` |
| 48-343 | 1, `TM 14` | staff roll on BG3 over up to 124 8x8 star sprites |
| 344-799 | 1, `TM 15` | "The End" on BG1 joins them; then the picture holds |

- Colour math `CGADSUB 84`: a fixed colour is subtracted from BG3 only, 32
  values per line, which fades the roll at the top and bottom.
- One 32-byte map row at most is uploaded in a frame (136 frames).
- "The End" is a palette fade of at most 14 colours (174 frames).
- At most 128 sprite pixels on a line. No Mode 7, no window, no mosaic.

### FF2B, the world after the fair (entry 11, setup `$7E:8538`)

| Frames | Mode | What is shown |
| --- | --- | --- |
| 0-48 | blank | world characters, two maps, sprites, palettes |
| 49-2584 | 1 above the horizon, 7 below | the fair at night, fireworks, staff pages |
| 2586-2636 | blank | second world map |
| 2637-4558 | as above | the Epoch over the plain, with a horizon haze |
| 4559-5533 | 7 | the world from above, one matrix for the whole picture |
| 5534-5564 | blank | return to the field |

- Per line: the matrix (`$211B`-`$211E`, up to 222 different lines), Mode 7
  scroll, `BGMODE`, `TM`, window 1, and in the second part `CGADSUB`.
- `TM 11 TS 10 CGWSEL 02 CGADSUB 05`: sprites are on both screens. Window 1
  keeps them on the main screen only around the Epoch, so everything else
  (town lights, fireworks, staff letters) is added to the ground.
- The haze list `$452B` subtracts a fixed colour near the horizon. Its lines fall
  outside the crop or on black, so the port does not draw it.
- The Epoch is scaled in software from a 256-colour-index sheet: 1,024 or 2,048
  bytes of sprite tiles, sent when the main thread has finished one.
- At most 80 sprites and 240 sprite pixels on a line.

### FF2E and FF2F, the ending card and the field return (entries 14 and 15)

Both play the same frames up to 5,837.

| Frames | Mode | What is shown |
| --- | --- | --- |
| 0-53 | blank | loads |
| 54-1910 | 1 and 7 at brightness 0 | black while the song reaches its marker |
| 1911-3767 | 1 above, 7 below | the Epoch over the prehistoric plain |
| 3768-4615 | 1, `TM 10` | stars; the pictures of up to 114 sprites, 304 pixels on a line |
| 4616-4639 | blank | the planet |
| 4640-5837 | 7, one matrix | the planet shrinks; staff letters added to it |
| 5838- (`FF2F`) | | fade, then the staged field |
| 5993-9594 (`FF2E`) | 4 | the planet as an 8bpp picture under the staff roll |
| 9595-10358 (`FF2E`) | 4 | "The End" revealed by a moving window, with sparkles |
| 10359- (`FF2E`) | 4 | the picture holds |

- `CGADSUB 21` adds the sub screen (letters, or "The End") to the planet and
  the backdrop. `CGADSUB 82` subtracts the roll's gradient from BG2.

### FF2A, the full credits (entry 10)

| Frames | Mode | What is shown |
| --- | --- | --- |
| 45-4538 | 1 above, 7 below | the fair, fireworks, then the balloons over the world |
| 4560-5597 | 7, one matrix | the world from above |
| 5607-7540 | 7, one matrix | the moon |
| 7543-9487 | 7 above, 1 below | the moon over a moving cloud bank |
| 9491-10272 | 1, `TM 10` | stars |
| 10297-16015 | 7, then 4 | planet, roll and "The End" as in `FF2E` |

- The cloud bank is one 4bpp background with its own scroll per band.
- At most 84 sprites and 272 sprite pixels on a line.

### FF9B, the portal over the live room (entry 5, setup `$7E:7092`)

- 1,181 frames in the room's own Mode 1. `TM 16 TS 01`, `CGWSEL 02`,
  `CGADSUB 42`: the room's BG2 and BG1 are mixed half and half. BG3, the whirl,
  repeats four characters and lies over them.
- BG1 turns. The main thread (`$7E:7441`) looks up, for each of 32x27 cells, the cell
  of the room's map its matrix points at, then sends the 2,048-byte map.
- Per line: BG3 scroll (a travelling sine, 101 different values), windows 1 and
  2 (two circles from C3/0077): BG1 shows only in the first, the whirl only in the
  second. BG1's mosaic changes in steps and at random.
- The three party members circle into the whirl round Magus, who stays in place. One
  pose is assembled from the ROM at a time.

## GBA technique for each feature

| SNES feature | GBA technique | Already in the port |
| --- | --- | --- |
| Mode 7 with a matrix per line | BG2 affine, `BG2PA`-`BG2Y` streamed by DMA0 at HBlank | `epoch_crash_display.c`, `lavos_rise_display.c` |
| Mode 7 with one matrix | the same registers, set once | the same |
| `BGMODE` split at the horizon | not needed: BG2 is cut by the per-line window or by pointing it outside its map | `epoch_crash_display.c` |
| Sub screen of sprites added to BG1 | semi-transparent sprites, `BLDALPHA` 16/16, targets BG2 and backdrop | `ending_display.c` |
| Window that keeps sprites solid | WIN0 per line with the effect bit off inside | `ending_display.c` |
| Fixed colour subtracted from text | `BLDY` darkening of that layer per line | `ending_display.c` |
| Mode 4 8bpp picture with text | mode 0, 8bpp text layer and a 4bpp layer | `FF07`'s planet uses the same picture |
| "The End" on the sub screen with a window | first blend target, 16/16, cut by WIN0 per line | |
| Mosaic on one layer | `MOSAIC` and the layer's enable bit | `portal.c` |
| Scroll per line | `BGxHOFS`/`VOFS` in the HBlank rows | field renderer |
| Turned room layer | the same table walk on the CPU: affine layers have no free slot in the room's mode 0 | `portal.c` |
| Software sprite scaler C3/0307 | `epoch_crash_scale.c`, the same routine | yes |
| Brightness | palette scaled on the CPU in the frames it changes | all native sequences |
| 8x16 staff letters | the port's 8x8 letters and shadows (DIV-009) | `ending_text.c` |

## Limits that matter

- **One blend per pixel.** Letters over the Epoch, or two lights on one ground
  pixel, add only once. The SNES has the same rule for its sub screen, so the
  sprite cases match.
- **Tiles.** Mode 1 leaves 64 KB for backgrounds: the world takes 16 KB of
  characters and 16 KB of map.
- **Sprites.** 128 slots. The GBA draws 1,210 sprite cycles a line; the worst
  line here is 304 pixels in 38 8x8 sprites. No affine sprite is needed, because
  the scaler makes the tiles.
- **VBlank.** 68 lines, about 83,000 cycles. The largest upload while a picture
  is shown is 2,048 bytes; larger loads happen in the original's own black
  frames.
- **IWRAM.** Per-line builders go in the Epoch's bank window. No resident bytes.
- **EWRAM.** The original 64 KB of low WRAM lives in the frozen field arena, and
  tables and expanded sheets in the frozen menu canvas (38,656 bytes).

## What will look different from the SNES

- 240x160 of 256x224 pixels is shown: 8 columns less on each side, and lines chosen
  per sequence.
- The subtraction that fades the roll becomes a proportional darkening. White
  letters match; their dark shadow fades a little later.
- Staff text is in the port's fonts (DIV-009).

## Results

### FF2D, the Dream Team stars

`stars_open()` in `src/sequence/ending_sequence.c` is entry 13's setup, and the
scripts, stars, roll and palette fades run on the endings' own machine.
`src/sequence/ending_display.c` shows them in mode 0: the card on BG0, the roll
on BG1, the stars as sprites. `src/sequence/ending_text.c` sets the roll in the
menu font. `tools/extract_ending_assets.py` packs the star tiles, the card and
its map from the ROM.

| | Recording | Native |
| --- | ---: | ---: |
| Cartridge | 32,710,164 | 32,535,984 (this scene alone) |
| Work per picture, median cycles (a refresh is 280,896) | see `data/sequence-pacing.json` | 58,832 |
| Late pictures while visible | 0 | 0 |

- **Saved:** 174,180 bytes. EWRAM and resident IWRAM are unchanged; the loops
  sit in a new 1,000-byte frame bank, `PLATFORM_BANK_ENDING`.
- **Loading:** the art and the setup take three and two refreshes, both in the
  black before the first picture (`data/sequence-pacing.json`).
- **Timing against the SNES,** in refreshes from the request: song `1B` starts at
  43 (the original finishes its upload at 42), the list at 103, the card at 344
  with the song's fade, song `03` at 600.
- **Different from the recording:** the stars keep moving after the card; the
  recording stopped at refresh 800. The roll's edge fades stand at the GBA's
  edges, and one crop is used throughout, so the picture does not jump when the
  card appears.
- **Different from the SNES:** the original draws star places from the beam
  position. The port draws them from the same generator without it.
- **Shared code:** `src/sequence/star_tunnel.h` is the star loop `$7E:579B` for
  this scene and `FF24`.
- **Leftovers:** `platform_video_clear()` empties VRAM, the palettes and OAM before
  the art loads and after the scene ends. `tools/checks/sequence_clean_switch.py`
  fills them with junk at both switches and compares every fifth picture with a
  clean run.

### FF2B, FF2F, FF2E and FF2A

One setup, one task list and one display serve all four: `ending_sequence.c` runs the
scripts, `ending_display.c` the frame, `ending_world.c`, `ending_sky.c`, `ending_space.c`
and `ending_stars.c` its scenes, and `ending_roll.c` the closing list. The world is BG2 with a matrix for
each line; lights, fireworks and letters are semi-transparent sprites added to it.

- **Framing of FF2A.** While the balloons rise over the world the view moves down from
  source line 16 to 62, so that the passengers stay in the picture, and the staff pages
  stand 88 pixels to the right beside the balloons. The recording cut Crono off there.
- **Sound.** Song `07` starts with the card in FF2A and FF2E. The port reaches it 92 of
  17,891 refreshes sooner than the original, whose loads and scaler overrun a refresh in
  places. The programmed waits are the original's.
- **Loading.** Every load falls in the original's own black. The original's black before
  the first picture, the stars and the planet lasts 51, 4 and 24 refreshes; the port's
  longest hold is 22.

### FF9B, the portal over the live room

`src/sequence/portal.c` runs entry 5's two scripts and writes its tasks out by address.
The room's tiles and colours stay in VRAM. `render_field_plane_map()` gives its second
layer whole and its first as the table the turned layer is looked up in, so no picture
of the room is stored. The party are the characters standing in the room, in their own
colours and weapons.

- **Compared with the SNES** at the end of a Magus fight won by a party of Crono, Marle
  and Frog: the scripts' registers, the orbit's angle and the whirl's wave are equal on
  every refresh sampled, and the turned map is equal cell for cell wherever the original
  had finished its slower pass. The whirl, its circle and the still room match pixel for
  pixel. Song `3A` starts at refresh 763 on both.
- **Different:** the mosaic's cells start at the GBA picture's corner, 8 pixels and 29
  lines from the original's, and its random steps come from the generator without the
  beam position the original mixes in. One traveller can stand a pixel off, because the
  port keeps where he stood in the room.
- **Memory:** the render scratch holds the script's memory and the raster scratch the
  rows. The world's state is not touched.

### Cost

| Sequence | Median work | Largest | Late pictures, all in black |
| --- | ---: | ---: | ---: |
| FF2D | 59,911 | 167,990 | 2 |
| FF2B | 78,458 | 225,731 | 4 |
| FF2F | 59,947 | 343,817 (a load) | 6 |
| FF2E | 58,348 | 343,817 (a load) | 5 |
| FF2A | 64,405 | 252,703 | 8 |
| FF9B | 66,980 | 166,568 | 0 |

Work is in cycles of a refresh of 280,896 (`tools/checks/sequence_pacing.py`).

| | Recordings | Native | Change |
| --- | ---: | ---: | ---: |
| Cartridge | 32,710,164 | 31,477,748 | -1,232,416 |
| EWRAM in use | 261,656 | 259,328 | -2,328 |
| Resident IWRAM | 21,144 | 21,144 | 0 |
| Largest frame bank | 7,776 | 7,776 | 0 |

The art takes about 36,000 bytes. The recording player, its 7,296-byte bank and its
encoders are gone; the endings' bank is 2,568 bytes and the portal's 636. The first
asset build no longer records or encodes these sequences.
