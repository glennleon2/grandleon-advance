# Native cutscenes: display modes and conversion plan

Six C3 sequences play from streams of prepared picture commands that the build
records from the original: `FF2A`, `FF2B`, `FF2D`, `FF2E`, `FF2F` and `FF9B`.
Together the streams, their shared tile pool and the ending card take
1,277,292 bytes of the cartridge. `FF26`, `FF23`/`FF63` and `FF24` already run
from the original logic and ROM art. This page lists what the other six really
ask of the SNES, how the GBA can show it, and in which order to convert them.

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
- The haze is a fixed colour (15 values) added to the ground near the horizon.
- The Epoch is scaled in software from a 256-colour-index sheet: 1,024 or 2,048
  bytes of sprite tiles, sent when the main thread has finished one.
- At most 80 sprites and 240 sprite pixels on a line.

### FF2E and FF2F, the ending card and the field return (entries 14 and 15)

Both play the same frames up to 5,837.

| Frames | Mode | What is shown |
| --- | --- | --- |
| 0-53 | blank | loads |
| 54-1910 | 1 and 7 at brightness 0 | black while the song reaches its marker |
| 1911-3737 | 1 above, 7 below | the Epoch over the prehistoric plain |
| 3738-3767 | the same | white flash: fixed colour added to everything |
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
  `CGADSUB 42`: the room's BG2 and BG1 are mixed half and half, and BG3, the
  portal, lies over them.
- BG3 is a spiral. The main thread (`$7E:7441`) turns it: for each of 32x27
  cells it looks up the cell of a turned and scaled map in a 32x32 table, then
  sends the 2,048-byte map. The tiles never change.
- Per line: BG3 scroll (a travelling sine, 101 different values), windows 1 and
  2 (two circles from C3/0077). BG1's mosaic steps from 5 to 0.
- The flying party member and three more sprites use at most 14 16x16 sprites;
  one 16x32 frame is assembled from the ROM at a time (256 bytes).

## GBA technique for each feature

| SNES feature | GBA technique | Already in the port |
| --- | --- | --- |
| Mode 7 with a matrix per line | BG2 affine, `BG2PA`-`BG2Y` streamed by DMA0 at HBlank | `epoch_crash_display.c`, `lavos_rise_display.c` |
| Mode 7 with one matrix | the same registers, set once | the same |
| `BGMODE` split at the horizon | not needed: BG2 is cut by the per-line window or by pointing it outside its map | `epoch_crash_display.c` |
| Sub screen of sprites added to BG1 | semi-transparent sprites, `BLDALPHA` 16/16, targets BG2 and backdrop | recorded player |
| Window that keeps sprites solid | WIN0 per line with the effect bit off inside | recorded player |
| Fixed colour added to one layer | a solid-colour text layer below it as second blend target | `epoch_crash_display.c` uses blend rows |
| Fixed colour subtracted from text | `BLDY` darkening of that layer per line | recorded player |
| White flash | `BLDY` brightening | `epoch_crash_display.c` |
| Mode 4 8bpp picture with text | mode 0, 8bpp text layer and a 4bpp layer | `FF07`'s planet uses the same picture |
| "The End" on the sub screen with a window | first blend target, 16/16, cut by WIN0 per line | |
| Mosaic on one layer | `MOSAIC` and the layer's enable bit | field overlay of `FF9B` |
| Scroll per line | `BGxHOFS`/`VOFS` in the HBlank rows | field renderer |
| Turned spiral | the same table walk on the CPU: affine layers have no free slot in the room's mode 0 | |
| Software sprite scaler C3/0307 | `epoch_crash_scale.c`, the same routine | yes |
| Brightness | palette scaled on the CPU in the frames it changes | all native sequences |
| 8x16 staff letters | the port's 8x8 letters and shadows (DIV-009) | `tools/ending_text.py` |

## Limits that matter

- **One blend per pixel.** Letters over the Epoch, or two lights on one ground
  pixel, add only once. The SNES has the same rule for its sub screen, so the
  sprite cases match. The haze under a light is lost on both machines.
- **Tiles.** Mode 1 leaves 64 KB for backgrounds: the world takes 16 KB of
  characters and 16 KB of map, the haze layer under 3 KB.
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

- 240x160 of 256x224 pixels is shown, with the same crop as the recordings:
  8 columns from each side, and lines chosen per sequence.
- The subtraction that fades the roll becomes a proportional darkening. White
  letters match; their dark shadow fades a little later.
- Staff text is in the port's fonts (DIV-009), as it was in the recordings.
- `FF2A`, `FF2E` and `FF2F` were recorded at one picture for two or three source
  frames. Native, they move on every frame.

## Expected cost and saving

The art behind all six is about 38,000 bytes when packed: the world, its three
maps, the Epoch and balloon sheets, moon, clouds, planet, "The End" and stars.

| Sequence | Recording | Native art not shared | Frame cost expected |
| --- | --- | --- | --- |
| FF2D | 166,784 | 3,000 | under half a refresh |
| FF2B | 202,412 | 20,000 (world, Epoch) | matrix and rows, as `FF26` |
| FF2F | 107,892 | 0 beyond FF2B and the planet | as FF2B |
| FF2E | 36,288 + 22,892 card | 8,000 (planet) | under half after the planet |
| FF2A | 390,364 | 9,000 (balloons, moon, clouds) | as FF2B |
| FF9B | 108,580 | 6,000 (spiral) | room frame plus the table walk |
| Shared tile pool | 242,080 | | |

## Order

1. **FF2D.** Its logic (stars, roll, palette fades) exists in
   `ending_sequence.c`, and it needs the text, card and star parts all the
   other endings reuse.
2. **FF2B.** The world: per-line matrix, added sprites, windows, scaler, haze.
3. **FF2F, then FF2E.** The same world, then stars, planet, roll and card.
4. **FF2A.** The same parts with the balloons, moon and clouds.
5. **FF9B** on its own: it draws over the live room and shares only the script
   engine.

`FF2A`, `FF2B`, `FF2E` and `FF2F` share one setup, one task list and one
display. The shared tile pool and the ending card leave with the last stream
that uses them.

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
| Cartridge | 32,710,164 | 32,535,984 |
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
