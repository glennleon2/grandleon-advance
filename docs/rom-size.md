# ROM storage

## Two story translations

The debug build grew from 33,432,652 to 33,532,988 bytes with both scripts,
leaving 21,444 bytes of the 32 MiB cartridge. The 4,449 field message keys
take 53,388 bytes including both offsets. Each offset has one flag for an
answer-only message so the next prompt can be checked without decoding it.
The two scripts share 240,209 bytes of compressed strings and 17,280 bytes
of decoding tables. The previous byte selects the Huffman tree for the next
one. A four-bit lookup either emits a byte or continues to another table.

The VM decodes only when an event opens a message. Its existing 2,048-byte
buffer holds a 512-byte substituted page and two alternating 768-byte source
slots. Alternating preserves the change of source pointer that resets the
window between messages. The extractor checks the sizes before packing.
There is no new scene-entry work or RAM allocation.

At the boss-magus checkpoint, the first spoken frame after the scene load
used 196,718 net cycles with DS and 197,034 with SNES, including 57,406 and
57,995 logic cycles respectively, within the 280,896-cycle frame. The
settings redraw on changing translation took four refreshes in either
direction. The story text test decodes every linked record against the
generated scripts. All 130 default checkpoint captures matched pixel for
pixel. The SNES wrapping replay checked 4,960 narrow pages and 4,937 pages
beside portraits with no layout failures.

## Earlier cartridge measurements

The earlier cartridge was **32,710,164 bytes (31.20 MiB)**, 844,268 bytes under the
32 MiB limit. The ten Theater movies take 14,781,532 of them and the movie
tables 262,144. Without the Theater the cartridge is about 17.7 MB.
The [survey of console techniques](console-memory-techniques.md) gives the
background and lists the storage techniques in use.

The earlier prepared-stage-window pass added 1,032 ROM bytes against its audio
control. Prepared stage window pages remove the measured Fire Whirl and
Luminaire action misses; the 18-action comparison saves 30 slow updates and
43 refreshes. That pass left 956 EWRAM bytes and 48 IWRAM bytes of headroom, with the
application stack reserve unchanged. See [effect timing and further work](performance.md#shared-layer-tech-effects-and-prepared-stage-windows).

## Effect layer pair tables

The [prepared tile pairs](color-tint.md#prepared-tile-pairs) add 77,352 bytes against a
build of the same sources without them: 60,696 of pair keys and values (10,116 pairs in
82 tables, shared by 180 rooms), and the rest for colour maps, the room index and code.
They stay directly readable because they are searched while a map is merged. Initialized
EWRAM grows by 8 bytes; BSS, IWRAM and every overlay bank keep their size, and scene
entry does no new work.

The added colours, the shared composite pool and the early loans add 20,344 bytes: 10,932
for the 5,466 added colours, and the rest for further colour maps, wider room records and
code. EWRAM grows by 440 bytes for the pool's keys, rows and lookup; IWRAM and the overlay
banks keep their size. The colours are set when a fight starts, not on scene entry.
Choosing them by the colour error left in each room's fights takes 5,595 colours instead
of 5,466, and more colour maps. Rooms of two layers never lend one, so they have no table:
78 tables of 9,774 pairs remain, for 128 rooms. Together the cartridge is 2,056 bytes
smaller. RAM and code are unchanged.

## The Lost Sanctum

The [Lost Sanctum](lost-sanctum.md)'s rooms, scripts, text, sprites and tables
add 596,864 bytes, from 32,530,480 to 33,127,344 (31.59 MiB). 427,088 bytes
remain. It uses the scene format, loader and renderer of the other DS rooms and
adds no RAM: EWRAM and IWRAM use are the same as before.

Scene entry, in cycles of `g_scene_load_profile[0]`:

| Scene | Before | After |
| --- | ---: | ---: |
| `cathedral` | 283,674 | 283,714 |
| `bangor-dome` | 162,109 | 162,203 |
| `cathedral-dungeon` | 305,844 | 305,927 |
| `vortex-present` | 255,950 | 258,009 |
| `sanctum-tower` | | 258,655 |
| `sanctum-fortress` | | 322,284 |
| `sanctum-builder` | | 427,112 |

Original scenes gain under 100 cycles. A DS scene gains about 2,000 for the
won-fight test of each enemy it loads, under one percent of the entry.
The checkpoint replay's 117 earlier captures match the build without the
Sanctum, apart from the entry count in the checkpoint menu and one scanline of
`dream-warning` affected by [scroll wave timing](performance.md#end-of-time-scroll-wave).

## The Vortex chests and restored items

The 29 [Vortex chests](lost-sanctum.md#the-vortex-chests), their eight pieces of
gear, the [weapon effects and accessory flags](battle-math.md#weapon-effects) and
the [restored items](restored-items.md) add 2,400 bytes, from 33,204,952 to
33,207,352, leaving 347,080 below the 32 MiB limit. EWRAM and IWRAM use are
unchanged. Three saved bytes that were unused hold the new chest bits.

Scene entry, in cycles of `g_scene_load_profile[0]`:

| Scene | Before | After |
| --- | ---: | ---: |
| `cathedral` | 284,383 | 284,342 |
| `vortex-present` | 258,788 | 258,762 |
| `sanctum-tower` | 259,218 | 259,266 |
| 598 (four chests) | 610,670 | 611,255 |
| 606 (three chests) | 692,050 | 692,476 |
| 650 (five chests) | 367,745 | 368,408 |

A room with chests pays 0.1 to 0.2 percent for drawing them open or closed.

## Theater movies

The [Theater movies](movie-playback.md) add 14,781,532 bytes of pictures and
sound, 131,072 of colour table, 131,072 of patterns and about 40 KB of player,
its IWRAM copy and menu. Three-bit predictive sound saves 993,800 bytes over 4-bit
ADPCM; the video uses 480,000 of them, and the cartridge is 504,428 bytes smaller
than the same sources with the former movies and player. The game loses no RAM: the player's sections overlay
the game's own. EWRAM grows by 24 bytes for the record that survives a movie.

The movies are read in place and never expanded outside a movie. The
checkpoint replay's 106 captured frames are identical to those of the cartridge
without the Theater. No scene entry or frame of the game does any work for it.

## Battle rendering acceptance

The same-assets renderer control is 16,836,328 bytes; the final cartridge is
17,430,520 bytes (+594,192). Shared source-opacity rows replace first-use RAM
construction. EWRAM falls from 261,732 to 259,580 bytes and allocated IWRAM from
30,712 to 30,648 bytes. The stack reserve is unchanged. Both new work banks fit
under the existing 1,760-byte maximum work bank.

All 40 non-Magus boss checkpoints and both complete tech sweeps pass the
missed-refresh and cycle-budget gates. All 372 paired action traces and all
106 checkpoint captures preserve the control images. The measured Mega Mutant
scene-entry profile decreases by 2,665 cycles. See [boss verification](boss-parity-testing.md)
for hashes, measurements and coverage limits, and [the opacity layout](battle-renderer-performance.md)
for the generated byte counts and lossless checks.

## Native FF23

The story's FF23 (location 107's object 0, story $D3) now runs C3 entry 3
natively, as the attract demo's FF63 already did, and its captured stream is
retired. The cartridge goes from **17,613,288 to 17,429,784 bytes**
(-183,504): the FF23 stream (65,464 bytes) and the sequence-pool tiles only
it uploaded (346,080 to 226,528 bytes, after the shared-tile layout) leave,
and so does the stored location palette (256 bytes). EWRAM and IWRAM are
unchanged: the Lavos overlay bank grows from 3,200 to 4,584 bytes, still
inside the overlay window that the field bank sets.

Three changes make the native entry show what the original shows:

- **Lower window.** The GBA shows 160 of the original lines: 0-68 and 73-163
  for FF63, as its recording did, and 0-68 and 94-184 for FF23, where the
  story's capture of the original showed Lavos climbing into the lower
  lines. `src/sequence/lavos_rise_display.c` picks the window from the operand's
  attract bit ($40).
- **Render speed.** Entry 3's raster build (`lavos_rise_render`,
  `line_words`, `build_bg1`, `shimmer_map`) ran from the cartridge, up to
  270,768 cycles a frame, and repeated 212 pictures in FF23 (160 in FF63).
  It now runs from the Lavos bank (`LAVOS_HOT`), which entry 3 selects as
  entry 4 does: at most 209,069 cycles, 13 repeated pictures in FF23 and
  46 in FF63.
- **Palette.** Entry 3 loads no colours: it shows location 107's palette as
  the field left it in $7E:2200, whose five-colour ramp (colours 107-111)
  the field turns every two frames until the sequence starts. The setup now
  keeps that page instead of reloading the ROM's palette.

Measured against the SNES oracle's own pictures (story entry at $D3 by
`E0`, the original's lines mapped as the capture maps them, the native
pictures two frames later): the retired stream matched to 12 pixels a frame
on average, and the native entry now matches to 10, with 475 of 570 frames
identical and none of the difference in the ramp. In the attract demo the
port reaches FF63 six frames after entering, before the ramp's first step,
as the original does.

### Room timing before FF23

Location 107's object 0 runs `E7 00 00` (seek the view to 0,0), stages its
exit (`DD`) and runs `FF 23`. The field counter $0158 gives each machine's
frames from the room's first field frame:

| Frame | Original | Port before | Port now |
| --- | --- | --- | --- |
| E7 completes, exit staged | 6 | 17 | 6 |
| Brightness when FF23 runs | 4 | 15 | 4 |
| C3 fade-out | 4 frames | 16 frames | 4 frames |
| Ramp steps during the fade | 2 | 0 | 2 |

Three rules made the difference, each now as the ROM has it:

- **E7 completes when the source view arrives.** C0/91AC moves the SNES
  view a pixel a frame; the port also held E7 until the 240x160 crop had
  crossed its own, longer distance at a pixel a frame. The crop now covers
  its remaining distance in the frames the source view has left
  (`camera_seek_step` in `src/world/world_camera.inc`), at least a pixel a frame, and
  where the source view is already there it finishes after E7 at a pixel a
  frame instead of cutting.
- **The field keeps running through the C3 fade.** C0:3FBB fades the field
  a step a frame before C3 takes over, and $0158 keeps counting meanwhile,
  so the map palette animation keeps turning: the ramp steps twice more.
  `c3_handoff_fading` in `src/core/main.c` now turns it on each fade step, for
  the sequences (FF with a C3 entry) and the credits.
- **The hand-off frame has no brightness step.** C0:3FE0 resets the stack
  when FF hands the field to C3, and the main loop's brightness steps
  (C0:2829's arrival fade and C0/1F24 at C0:0C7E) come after the object
  scripts that C0:00C4 runs, so in that frame they never happen. The port
  ran them before its scripts; the world tick now restores that frame's
  brightness when the scripts hand off.

In the checkpoint replay three captures change, all by animation phase
(`boss-heckran`, `boss-mammon-machine`, `boss-queen-zeal-final`): their
scripts pass an `E7` earlier, as on the SNES. The other 103 are identical.
In location 107 the source view arrives in one frame, so the crop moves its
8 by 14 pixels in one frame, at brightness 2 of 15.

## Native attract demo only, shared sequence tiles and sprite motion

Three changes take the cartridge from **19,604,088 to 17,263,632 bytes**
(-2,340,456). EWRAM falls by 8 bytes (261,740 to 261,732); IWRAM is
unchanged (30,712): the recorded-scene bank grows from 6,808 to 7,168 bytes
inside the 7,680-byte overlay window.

| Storage | Before, bytes | After, bytes |
| --- | ---: | ---: |
| Recorded attract command stream | 924,752 | 0 |
| Recorded attract private pool | 867,616 | 0 |
| Sequence tile pool | 574,528 | 346,080 |
| Sequence command streams (seven) | 1,648,236 | 1,327,952 |

- **The attract demo is native only.** The idle title always enters
  location 433 ([attract demo](attract-demo.md)); `attract_begin`, the
  stream and its pool are gone. `tools/snes_frame_converter.py` stays as the
  converter the sequence captures use.
- **Sequence uploads share repeated tile stretches.** The captured pool
  stores a tile again in every upload run that contains it (8,342 of
  17,664 tiles were copies). `PoolSharing` in `tools/sequence_storage.py`
  lays the cartridge pool out so that a run repeating at least 16 tiles
  already stored uploads them from there, as a run of its own. A layout
  in which every run stays whole saves only 112 tiles, because the copies
  sit inside runs, not at their ends; sharing shorter stretches saves
  little more and adds thousands of runs. The pool shrinks by 228,448
  bytes for 48 more upload runs across all seven sequences. No frame's
  run count exceeds its sequence's previous peak, and runs in the
  playback catch-up and tight frames stay whole. The captures and their
  tools keep the captured pool; `tools/pack_sequence_playback.py` shares
  it when packing the cartridge streams.
- **Sprites move along the previous frame's list.** Sprite command `18`
  (`tools/stream_oam_motion.py`, `attract_apply_oam_motion` in
  `src/sequence/attract_oam.c`) fills a run of slots from the previous frame's
  sprites with one byte each: an x/y step of up to five pixels, an
  optional tile byte, skips for sprites that ended and whole entries for
  new ones. The Dream Team stars (FF2D) and the credits' sprites (FF2A)
  keep their order while sliding a slot when one ends or starts. The
  packer pairs slots by a cheapest monotone alignment, and decodes in
  place: stretches that slide down a slot walk downwards and run first,
  so no slot is written before it is read. It keeps a frame's previous
  commands where they are shorter, and in catch-up and tight frames.
  FF2D falls from 302,924 to 161,652 bytes and FF2A from 720,056 to
  610,428; FF2F, FF2B and FF9B gain 69,640 bytes together.

### Cost

Scene entry is unchanged. Sequence playback decodes one byte per moved
sprite instead of a slot byte and a byte per changed attribute; the shared
pool adds 48 VBlank copies over 31,562 sequence frames. The player's
`decode_perspective`, `attract_frame` and `relative_raster_command` compile
to the same instructions; `apply_frame` gains the one dispatch branch.

### Verification

- Every frame of all seven sequences decodes to the same VRAM, palette,
  OAM, raster and audio from the cartridge streams and pool as from the
  captures (31,562 frames, offline).
- On the cartridge, the seven sequences staged from the bedroom checkpoint
  show identical pictures on every video frame before and after (43,075
  frames), with the same refresh gaps and no new late pictures.
- All 106 checkpoint replay captures are byte-identical; the replay passes
  all 663 checks; the ARM unit cartridge passes 1,118,380 assertions with
  zero failed suites; `tools/checks/attract_native_route.py` matches all 36
  location steps of the demo.

## Native Epoch crash

FF26 now runs from the original C3 entry 6 logic and ROM art instead of a
recorded stream ([native Epoch crash](native-epoch-crash.md)). The
cartridge goes from **19,974,524 to 19,534,980 bytes** (-439,544). EWRAM
(261,508 bytes) and IWRAM (30,624 bytes) are unchanged: the sequence's two
IWRAM images (7,440 and 1,544 bytes) fit windows that `.fast_field` and
`.work_battle` already set.

| Storage | Before, bytes | After, bytes |
| --- | ---: | ---: |
| FF26 recorded commands | 434,404 | 0 |
| Shared sequence tile pool | 629,056 | 565,248 |
| Native FF26 code, art, samples and IWRAM images | 0 | 58,692 |

- The extractor retires a selector that is no longer admitted: it drops
  its stream, keeps every other stream as captured, and prunes the tile
  pool to what the remaining streams upload, renumbering their references.
- The art is 26,368 bytes extracted from ROM packets; the recovered timing
  samples are 8,859 bytes (scaler progress and beam-dependent draws).
- Scene entry is unaffected; FF26 loads its art once, in the original's
  31-refresh load interval.

Verification against the cartridge built before:

- Every frame of the seven remaining captured sequences (45,297 video
  frames) is pixel-identical, with the same peak work.
- All 106 checkpoint replay captures are byte-identical.
- The ARM unit cartridge passes 888,928 assertions with zero failed suites,
  and the checkpoint replay passes all 663 checks.

## DS tiles, world-map markers, palette rows and mirrored tiles

Four storage changes take the cartridge from **20,585,488 to 19,956,264
bytes** (-629,224). EWRAM (261,812 bytes) and IWRAM (30,696 bytes) are
unchanged. The 16 MiB target now needs another **3,179,048 bytes**.

| Storage | Before, bytes | After, bytes |
| --- | ---: | ---: |
| Shared background tile pool | 1,131,776 | 855,040 |
| DS scene tiles and their tile numbers | 329,568 | 89,984 |
| World-map property grids (eight) | 196,608 | 1 |
| Scene palettes (517) | 264,704 | 105,440 |
| Entry group dictionary and tables | 740,520 | 743,376 |
| Attract private pool / command stream | 867,200 / 924,760 | 867,616 / 924,752 |

- **DS tiles share one tile at a time.** The DS banks kept 7,487 exact
  copies of SNES tiles, because a DS tile used the SNES copy only when its
  whole contiguous DMA run matched. `share_dream_tiles` in
  `tools/pack_scene_maps.py` now takes the SNES copy of every tile the
  dictionary holds and appends the rest in order. DS banks are uploaded
  only on scene entry; their copy runs rise from 3,966 to 5,547 in total
  and at most from 173 to 176 in one scene.
- **World maps carry a marker, not their property grid.** The cartridge
  never read the eight 192x128 grids: it only tested
  `CtOpeningScene.world_props` for null, and world terrain comes from the
  ambient engine's property blocks (`world_ambient_property`). The field
  is now `world_map`, pointing at the one-byte `ct_world_map_marker`. A
  pointer keeps every test compiled as before; a 32-bit flag in the same
  place was measured at 50 to 75 cycles more per field frame because of
  changed register allocation. The grids stay in `opening_assets.c` for
  `tools/checks/test_world_property_assets.py`.
- **Scene palettes are sixteen row numbers.** The 517 SNES and DS palettes
  hold 8,272 16-colour rows, of which 2,778 differ.
  `tools/pack_palette_rows.py` stores each distinct row once in
  `ct_palette_rows`; `CtOpeningScene.palette_rows` and
  `CtGbaScene.palette_rows` name sixteen of them. `src/storage/palette_rows.h`
  reads a colour with one more load and copies whole rows through
  `platform_copy_tiles`, since a row is the size of a tile: consecutive
  rows become one DMA. The DS generator numbers its rows against a table of
  its own, used only by the `dream-tests` cartridge, and the packer renumbers
  them into the shared table.
- **Mirror-image BG tiles share through flip bits.** A scene slot whose
  tile mirrors a stored tile loads that tile, and every screen entry naming
  the slot toggles the same flip bits: entry tables, composite pair keys
  and results (re-sorted), and precomposed screen maps
  (`tools/pack_bg_flips.py`). Slot 0, animation destinations and tiles the
  DS banks use exactly keep their exact tile. 2,889 slots in 329 scenes are
  mirrored and 1,161 tiles are no longer stored. The toggled tables add
  357 groups to the entry dictionary. `bg-mirror-tables.json` records each
  scene's flips for the asset tests.

### Scene entry and frame cost

Measured over all 102 developer checkpoints with identical inputs on both
cartridges (a frame is 280,896 cycles):

- `g_scene_load_profile` changes by -8 to +156 cycles (mean +108). The
  event loader's comparison of the source and native palettes reads one
  stored row at a time.
- The renderer's load frame copies the palette as rows and uploads up to
  55 more tile runs (4 per scene on average): 1,405 to 1,796 cycles more
  on the sampled world maps and the Telepod, and 6,166 more on the Magus
  room's load frame, which already takes 449,924 cycles. The DMA copies
  are the extra work, and they replace stored bytes, so the load path has
  nothing equivalent left to remove.
- Every other frame is 27 to 47 cycles faster: the tint scan now reads its
  palette colour only when a tint layer is active.
- Every checkpoint reaches its ready state on the same frame as before.

### Verification

- The checkpoint replay passes 663 checks, and all 106 captures are byte
  identical to the cartridge built before the change.
- The ARM unit cartridge passes 887,549 assertions with zero failed suites.
- `tools/checks/test_scene_map_packing.py`, `test_gba_video.py`,
  `test_extra_rom_packing.py` and `test_world_property_assets.py` rebuild
  every palette from its rows and every mirrored slot, entry table and
  screen map from its recorded flips, and compare them with the extractor's
  arrays. The packers also check each mirrored slot's pixels and each
  palette's colours as they write them.

## Faster battle refreshes and scene entry

| Battle | Sampled refreshes | Missed before | Missed after | 90th-percentile work before → after (cycles) |
| --- | ---: | ---: | ---: | ---: |
| Blue Imps | 3,000 | 0 | 0 | 68,887 → 69,117 |
| Dragon Tank | 3,000 | 0 | 0 | 111,660 → 112,734 |
| Golem Sisters | 3,000 | 13 | 8 | 95,573 → 96,160 |
| Magus | 4,000 | 420 | 84 | 189,555 → 155,498 |

- The sprite bounds dictionary uses 6,840 bytes of ROM. The packer checks
  the bounds against the exact 4bpp pixels. Target and partner brackets
  use those bounds when the sprite is intact and fully below the top edge.
  Golem Sisters presents every in-battle update at its deadline. The
  earlier recovered bracket frame retains its pixels and coordinates.
  The eight remaining misses are on the transition to the title and file
  menus after defeat.
- Magus projects each point and calculates its size in one pass. It caches
  the projected points until their projection changes. The stage uses
  a stable priority sort and battle audio starts its foreground mix with
  as few as 24 scanlines left. The further battle-script and effect changes
  are measured in [Boss stage](battle-stage.md).
- The 1,024-byte scene index replaces two catalogue scans on scene entry.
  The eight measured scene loads range from 11,978 cycles faster to 17
  cycles slower. World resets clear memory in short DMA bursts. File panels
  draw dim text in the dim palette and write repeated window patterns in
  batches.
- The eight recorded cutscenes retain zero missed refreshes. All 44,221
  sampled refreshes match in pixels, timing and audio state. The attract
  demo likewise keeps zero missed refreshes and matches all 9,160
  displayed positions. Combined pacing results are in
  `build/stage-speed-release/`.
- A second Magus replay over 5,000 refreshes drops from 441 misses to 50
  with both stage banks intact. Four 600-refresh field replays, including
  the 600 A.D. overworld, retain zero misses.
- Both checkpoint cartridges pass 663 checks with 106 byte-identical
  captures. Lavos Spawn is captured at intro update 8 and Magus at the
  same curtain seed, so the opening effects are compared at the same
  animation state.
- The full ARM unit cartridge passes 887,538 assertions with zero failed
  suites.

## Shared sprite actions and visible dialogue graphics

| Linked asset bytes | Before | After | Saved |
| --- | ---: | ---: | ---: |
| Native sprite action tables and records | 365,568 | 70,424 | 295,144 |
| Dialogue window graphics, eight colours | 65,536 | 30,720 | 34,816 |

- The build interns identical action records across native field sprites.
  Each action slot holds a 16-bit byte offset to a record in ROM.
  The renderer passes the record it has already resolved to the animation
  timer. A comparison of the two linked cartridges checks all 61,824
  slots, including their directional frame indices and step durations.
- The dialogue template stores the 40 drawn rows in each of the three OBJ
  columns. The window loader still clears the transparent rows below the
  box. The linked comparison checks every retained word for all eight colours.
- The battle HUD copies adjacent texture tiles as runs, reuses panels when
  their visible values match and copies only the backdrop areas used by the
  panels. Popups still build or copy their own rows.

### Combined replay

| Battle | Sampled refreshes | Missed before | Missed after | Work at the 90th percentile before → after (cycles) |
| --- | ---: | ---: | ---: | ---: |
| Blue Imps | 3,000 | 0 | 0 | 68,966 → 68,887 |
| Dragon Tank | 3,000 | 2 | 0 | 112,304 → 111,660 |
| Golem Sisters | 3,000 | 16 | 13 | 95,538 → 95,573 |
| Magus | 4,000 | 431 | 420 | 189,695 → 189,555 |

- All eight recorded cutscenes, including the Epoch flight, retain zero
  missed refreshes. The 44,221 sampled refreshes have identical images,
  presentation timing and audio state. All 9,160 displayed attract positions
  match the preceding cartridge with zero missed refreshes.
- The eight sampled scene loads range from six cycles faster to 19 cycles
  slower. Golem Sisters keeps the recovered bracket refresh. Its image
  and bracket positions match the pre-fix cartridge with a one-refresh gap.
- The ARM unit cartridge passes 494,347 assertions. The checkpoint replay
  passes 663 checks with 106 byte-identical captures. The baseline and
  combined cartridge evidence are under
  `build/frame-bank-selected/` and `build/dragon-window-final/`.

## Direct sample bytes and refresh pacing

| Linked asset bytes | Before | After | Saved |
| --- | ---: | ---: | ---: |
| SNES PCM wave data | 2,200,992 | 1,777,316 | 423,676 |
| Eight cutscene command streams | 2,146,960 | 2,082,568 | 64,392 |
| Attract command stream | 931,856 | 924,760 | 7,096 |
| Attract private upload pool | 829,280 | 867,200 | −37,920 |

- The music extractor stores signed bytes for 88 waves used only by
  nearest-sample playback. Both nearest ARM mixers fetch those bytes
  directly. Interpolated voices keep the paired samples that give the
  mixer both neighbours in one read. All 293 linked waves preserve their
  samples and loop points. The production build regenerates these
  assets with `-ReuseAssets` as well.
- Consecutive cutscene frames that contain only a terminator share one
  packet. Their timing and dictionary words stay intact. The word decoder
  runs from the recorded IWRAM bank, and full raster rows use three ARM
  block copies. This grows the recorded bank from 6,248 to 6,808 bytes
  within the existing overlay. The idle run count adds four EWRAM bytes,
  and the shorter audio paths release 40 resident IWRAM bytes.
- The attract packer can upload tiles during fully blank frames that
  carry sound commands. It places those uploads after the original
  sound command and commits the unchanged visible frame at the cut.
  In a same-code control, keeping the earlier upload layout saves
  30,824 cartridge bytes and misses two refreshes. The build keeps
  the larger preload layout. Keeping 16 Epoch packets raw costs
  another 19,400 bytes and both Epoch variants present every refresh,
  so the build uses the smaller Epoch packets.
- Battle effect uploads queue adjacent dictionary entries together.
  Effect priority adjustment runs only when the frame has effect OBJs
  to adjust.

### Combined replay

- All eight recorded cutscenes and the attract demo run with zero missed
  refreshes in mGBA. The Epoch flight previously missed 222, the
  Blackbird panorama missed one, and attract missed 25. Attract now
  displays all 9,160 positions. The linked cutscene commands reconstruct
  all 33,336 source frames. Every common playback position has matching
  pixels, and cutscene audio state matches on every sampled refresh.
- The ARM raster test matches all 24,326 rasters. Original and revised
  mixers produce 4,641,280 identical output sample bytes in captures
  covering all 83 songs and four sound effects.
- The eight sampled scene loads range from 34 cycles faster to 12 cycles
  slower. Dragon Tank's 90th-percentile work drops from 112,358 to
  112,304 cycles, 18 cycles below the build before the regression.
  Blue Imps stays at zero missed refreshes, Dragon Tank at two and Golem
  Sisters at 16. The recovered Golem Sisters refresh still presents on
  time with identical pixels. Magus improves from 436 to 431 misses.
- The standard ARM unit cartridge passes 494,346 assertions. The
  checkpoint replay passes 663 checks with 106 byte-identical captures.
  The baseline, compact control and selected build evidence are under
  `build/epoch-bank-byte/`, `build/frame-bank-control/` and
  `build/frame-bank-selected/`.

## Epoch raster prediction, ending sprites and shared battle assets

| Linked asset bytes | Before | After | Saved |
| --- | ---: | ---: | ---: |
| FF26 Epoch flight commands | 991,876 | 434,888 | 556,988 |
| FF2A full credits and ending commands | 877,472 | 764,120 | 113,352 |
| FF2D Dream Team ending commands | 483,784 | 303,284 | 180,500 |
| Battle effect OBJ sheets | 262,144 | 140,736 | 121,408 |
| Field animation duration rows | 131,072 | 44,288 | 86,784 |

- `tools/pack_sequence_playback.py` applies spatial prediction to 1,706
  full-width Epoch rasters. The four affine values are differences from
  the preceding run in the same raster. A frame starts with its original
  base registers, so catch-up can still skip intermediate absolute
  rasters. The existing word compressor stores the rewritten commands.
- FF26, FF2A and FF2D store a one-byte XOR when each named sprite
  attribute keeps its high byte. Full writes still carry changes to high
  bytes, and the player uses the same sprite shadow and DMA upload.
  The recorded bank grows from 5,264 to 6,248 bytes in the existing
  overlay window. Reserved RAM is identical.
- The battle-effect extractor shares 3,886 distinct 4bpp tiles across the
  8,192 sheet slots. The renderer queues DMA directly from the dictionary
  into the existing OBJ cache. The field script table shares 165 exact
  duration rows, with a direct pointer per sprite.

### Combined replay

- The linked data reconstruct every animation duration, all 8,192 battle
  effect tiles and all 20,526 frames from the three repacked cutscenes.
  The ARM raster comparison matches all 24,326 rasters across the eight
  cutscenes and attract.
- The Epoch flight still returns to the staged scene in 1,779 video
  frames. It drops from 530 to 222 missed refreshes and the longest gap
  falls from three VBlanks to two. Peak work plus interrupts falls from
  522,660 to 370,785 cycles. Every one of the 1,206 playback positions
  shown by both builds has matching pixels, and audio state matches on
  every sampled refresh. The other seven cutscenes match in pixels,
  cadence and audio state across 42,442 observations. Attract matches at
  all 9,144 common positions and improves from 28 missed refreshes to 25.
- The eight sampled scene loads match cycle for cycle. All four
  battle replays match median work and cadence. Dragon Tank's 90th
  percentile work rises by 36 cycles. Golem Sisters stays at 16 missed
  refreshes over 3,000 video frames, and the recovered bracket update
  still presents on time with identical pixels.
- The ARM unit cartridge passes 494,346 assertions. The standard
  checkpoint replay passes 663 checks with 106 byte-identical captures.
  The baseline and candidate evidence are in `build/stream-bank-next/`
  and `build/epoch-bank-byte/`.

## Recorded sprite updates and DS map headers

| Linked asset bytes | Before | After | Saved |
| --- | ---: | ---: | ---: |
| Original DS map data | 725,174 | 228 | 724,946 |
| Eight recorded cutscene streams | 3,153,028 | 2,997,800 | 155,228 |
| Attract command stream | 1,004,236 | 931,856 | 72,380 |
| Shared ending card | 76,800 | 22,892 | 53,908 |

- The event VM and renderer read bytes 0, 4 and 5 from each source DS map
  to seed the camera and display registers. The extractor emits the
  six-byte header for each of the 70 maps. The existing exact-sharing pass
  links 38 distinct headers, and the playable native maps supply the
  layers and collision. Every linked header matches its source bytes.
- `tools/pack_sequence_playback.py` runs after the capture check in
  `tools/build.py`. The original captures remain available for
  verification. The playback copy groups OAM writes by the attributes
  that change, keeping the original upload, frame boundary and shadow
  state. The cutscene packer keeps full writes on catch-up and
  budget-critical frames, and the two credit branches retain a shared
  prefix. FF26 retains its existing packet layout. Attract uses the same
  format and retains its raw scene handoffs. The combined build also
  restores the earlier ending card span packer.
- The player uses the existing frame pages and OAM shadow. The recorded
  IWRAM bank grows by 536 bytes within the existing overlay window.
  The targeting bracket cache uses 512 bytes of EWRAM for immutable OBJ
  opacity extents. Dissolving sprites and pieces that begin above the
  screen use the original bounds walk.

### Combined replay

- The linked cutscene streams reproduce the VRAM, palette, sprite shadow,
  raster and sound command states of all 33,336 source frames. All 44,221
  mGBA observations match in displayed pixels, audio state and cadence.
  The ARM raster test matches all 24,326 rasters across the eight cutscenes
  and the attract demo.
  Attract matches at all 9,144 common playback positions, with 28 missed
  refreshes in both builds. Its peak work plus interrupt cost changes
  from 447,476 to 447,514 cycles.
- All eight sampled scene entries are 3 to 37 cycles faster. Four battle
  replays use the same controller input. The Blue Imps stay at zero
  missed refreshes and Magus stays at 436. Dragon Tank improves from four
  to two misses, and Golem Sisters improves from 18 to 16 over 3,000
  video frames. The previously missed Golem Sisters update now presents
  on time with the same pixels. Its render cost falls from 137,421 to
  61,700 cycles.
- The checkpoint replay passes 663 checks and all 106 captured frames
  are byte-identical. The ARM unit cartridge passes 494,346 assertions.
  The frozen combined baseline and candidate evidence are under
  `build/stream-bank-before/combined/` and
  `build/stream-bank-next/`.

## Native attract perspective, ending cards and shared background tiles

| Linked asset bytes | Before | After | Saved |
| --- | ---: | ---: | ---: |
| Attract command stream | 1,478,932 | 1,004,236 | 474,696 |
| Attract private upload pool | 829,440 | 829,280 | 160 |
| Shared ending card | 76,800 | 22,892 | 53,908 |
| SNES and DS background tile pools | 1,183,712 | 1,131,776 | 51,936 |

The asset changes save 580,700 bytes before code and alignment. The recorded
IWRAM bank grows by 136 bytes within the existing overlay window. Reserved
RAM is unchanged in the controlled comparison.

About 5.38 MiB of recorded cutscenes and attract playback remain. The
shared BG and OBJ graphics together occupy another 2.61 MiB. A complete
removal of the recorded data would still leave 824,980 bytes above 16 MiB,
so the remaining work spans both playback and gameplay storage.

- The attract capture went through the same native perspective fitter as the
  ending streams, which kept 360
  reconstructed rasters.

### Playback and load verification

- The production ARM decoder reproduces all 4,618 attract rasters,
  including 657 relative rasters. The offline decoder also compares all
  9,160 frames' raster, palettes, sprites, transfers and sound commands.
  In mGBA, 8,965 common playback positions match. The new playback shows
  179 additional positions and reduces observations with a two-VBlank
  commit gap from 386 to 28. Peak work plus interrupt time remains
  447,503 cycles.
- All eight recorded cutscenes match the baseline across 44,221 sampled
  refreshes, including frame pixels, audio state, cadence and completion.
  The shared card in FF2E takes 199,548 cycles for its presentation update
  instead of 201,966. FF2A takes 200,452 instead of 202,872. The original
  card's complete BGR555 image is checked in VRAM in both endings.
- An ARM transfer test compares the VRAM contents and cycles of all 65
  DS tile banks through `platform_copy_tiles`. The pixels match across
  every bank. Fifty take the same cycles and fifteen are faster, by up to
  1,188 cycles per upload.
- Eight sampled scene loads and all measured commits across the Blue Imps,
  Dragon Tank, Golem Sisters and Magus battle traces match exactly. The
  checkpoint replay passes 663 checks with all 106 captures identical.
  The ARM unit cartridge passes 494,187 assertions.

The comparison uses the frozen playback and renderer sources under
`build/recorded-storage-before/` and `build/recorded-storage-after/` so
independent battle-renderer changes do not affect the storage measurements.
The normal build includes that separate renderer work and links 23,241,172
bytes. It passes the 663 checkpoint checks. The later workspace snapshot
under `build/recorded-storage-after/workspace-check/` links 23,241,300
bytes and passes 494,346 ARM assertions and 663 checkpoint checks. Its measured costs reflect the
additional work bank: six scene-entry samples rise by 967 to 1,178 cycles
and Golem Sisters misses one more VBlank. The frozen pair supplies the
timing comparison for the storage changes.

## Native title tiles, Extras packets and exact sharing

That pass saved 592,576 bytes against the 24,413,800-byte cartridge.

| Linked asset bytes | Before | After | Saved |
| --- | ---: | ---: | ---: |
| Title OBJ, clock rim and TRIGGER | 229,376 | 28,768 | 200,608 |
| Extras Atlas and Dojo image payloads | 1,394,488 | 1,174,179 | 220,309 |
| Redundant DS route maps and overworld arrays | 168,983 | 0 | 168,983 |

The remaining 2,676 bytes of savings come from descriptors, code and
alignment. Both builds reserve the same RAM. The linker map puts recorded
cutscenes and their upload pool at 3,858,884 bytes and the attract stream
and pool at 2,308,372 bytes. The shared field BG and OBJ tile banks total
2,456,992 bytes. A trial that packed matching and overlapping recorded
upload runs without splitting transfers saved about 30 KiB in their pools.
The linked command streams occupy 4,631,960 bytes. Offline raw DEFLATE of
the decoded commands per frame uses 6,044,277 bytes before framing. An
offline trial with one continuous block per stream uses 2,486,199 bytes,
with reset boundaries and per-frame playback costs still to account for.
Reaching 16 MiB requires savings across multiple large categories.

- `tools/pack_title_assets.py` takes the existing decoded title rasters and
  emits the native 4bpp OBJ bank, the occupied clock-rim tiles with their map,
  and the TRIGGER columns. `tools/build.py` packs them before linking.
  Title setup fills the existing VRAM and TRIGGER work area with word
  transfers. The TRIGGER column margins and live tile uploads are unchanged.
- The Extras packer uses the storage packet decoder with raw DEFLATE for
  the already-quantized 4bpp images. It expands into the attract scratch when
  the menu redraws. The scaler carries the horizontal division remainder to
  produce the same source index at each pixel without dividing for every pixel.
- The existing exact-sharing step also processes DS route maps and overworld
  arrays. Aliases retain their symbol, type, extent and DMA alignment.
  All 55 newly shared arrays match their original linked bytes.

### Playback verification

The comparison uses the preserved 24,413,800-byte cartridge.

- All 572 linked Extras bitmaps reconstruct the original indices and 504
  audio sample and sequence arrays match byte for byte. The Dojo and both
  Atlas replay captures match. Peak net work in the samples falls from
  9,842,639 to 3,570,141 cycles for the Dojo image and from 6,415,612 to
  2,469,270 cycles for the Atlas.
- The title's initial VRAM image and all 2,009 sampled title frames match.
  The initial title setup commit falls from 1,559,701 to 382,147 net cycles
  and from seven to two VBlanks.
- Eight measured scene entries include large Zeal Palace and two overworld
  maps. Seven match exactly. A cold Continue to Gato falls from 89,330 to
  89,314 cycles.
- Ten overworld routes match across 24,007 presented frames and finish
  at the same coordinates in the same scenes.
- Blue Imps, Dragon Tank and Magus match the baseline on every measured
  commit over 10,000 video frames. Golem Sisters drops from 22 to 17 missed
  VBlanks over 3,000 frames. Magus keeps its stage-bank integrity and its
  existing cadence.
- The standard checkpoint replay passes 663 checks and matches 105 of 106
  captures. The remaining capture is the Magus curtain edge, whose random
  seed comes from the VBlank counter. The smaller build reaches Magus's
  selection four VBlanks earlier. Waiting those four VBlanks in the developer
  menu gives both cartridges the same curtain seed.
  The aligned replay passes 663 checks with all 106 captures byte-identical.
- The ARM unit cartridge passes 494,187 assertions with zero failed suites.

The linked-byte and timing evidence is under `build/rom-storage-before/`
and `build/rom-storage-after/`.

## DS dialogue and seamless cloud presentation

That pass reduced the preserved 24,494,064-byte build by 80,264 bytes.

The 4,341 main-story strings occupy 332,865 reachable linked bytes, including
their 12-byte lookup records, versus 288,735 before. Whole-cartridge size still
falls because the main-story and bonus catalogs share 1,959 identical linked
strings (131,993 bytes), versus 108 strings (1,913 bytes) before.
All 489 original event programs, existing ASCII glyphs and original combat
banks remain byte-identical on the cartridge.

The accented glyph adds 64 bytes to the existing glyph cache; IWRAM is unchanged.
A canonical Gato Continue measurement changes scene entry from 89,316 to 89,330
cycles, event loading from 34,358 to 34,360, median idle render from 44,272 to
44,277, and leaves median idle logic at 13,352. The 14-cycle entry increase is
retained to support the extra glyph through the existing cache; there is no
additional scene buffer or independent loading path to remove or offset it.

The cloud repair adds 5,160 stored bytes: its packed tile pool grows from
825,504 to 829,440 bytes, and its command stream from 1,477,708 to 1,478,932.
It adds no runtime buffer or blending. Native playback has the same 9,166
observations and commit-gap distribution; peak work plus IRQ changes from
452,470 to 447,503 cycles. See [attract-demo.md](attract-demo.md).

Evidence: `build/story-dialogue-verification.json`,
`build/story-dialogue-profile-before.json`, `build/story-dialogue-profile-after.json`,
`build/cloud-native-verification.json`, and `build/re/rom-size-report.json`.

## Scene maps, entry groups, DS tiles and animation tables

| Storage | Before, bytes | After, bytes |
| --- | ---: | ---: |
| Field metatile maps and collision properties, 608 arrays | 2,366,976 | 547,938 |
| DS bonus scene maps and properties, 213 arrays | 1,837,056 | 276,560 |
| Field metatile entry tables, 531 tables | 1,867,776 | 740,520 |
| DS bonus scene entry tables, 162 tables | 579,584 | 233,192 |
| DS bonus scene tiles, 64 banks | 796,512 | 380,490 |
| Per-sprite animation tables, 251 duplicates | 385,536 | 0 |

- **Maps expand into RAM that already existed.** `WorldState` keeps one
  writable copy of each layer and of the collision properties for scripts
  that edit them, and used to fill it only on the first edit. Scene maps are
  now stored as LZ4 packets (`src/storage/storage_packet.h`) and expanded into those
  buffers when the scene is entered (`src/world/world.c`). No buffer was added.
  `CtOpeningScene.packed_maps` says which of a scene's maps are packets.
- **The packets copy whole words.** Every literal run, match and distance is
  a multiple of four bytes, so `ct_storage_expand_words` expands them with
  word loops as ARM code in the field IWRAM bank; a match one word back is a
  fill. The packets are still ordinary LZ4, and the checked cartridge decoder
  reads them whenever another bank occupies the window.
- **Three kinds of map stay raw**: overworld maps, which belong to the
  ambient engine; layers of scenes with precomposed screen maps, which the
  renderer compares with their ROM copy to find script-edited cells; and any
  array that something else also names. The extractor aliases identical
  arrays, so one layer is also several sprites' frame table.
- **Entry tables became group numbers.** Each table held four screen entries
  per metatile and was four fifths blank. The 233,472 groups of four reduce
  to 34,197 distinct ones (11,037 for the DS scenes), kept in one dictionary
  per scene source; a table is now one group number per metatile. The
  renderer reads the dictionary straight from ROM: one more load per map cell
  drawn, no RAM and nothing to expand.
- **DS scenes share one tile dictionary**, the way the SNES scenes already
  share `ct_bg_tile_pool`. 24,891 stored tiles become 10,326 distinct ones,
  uploaded through the same `platform_copy_tiles`.
- **Identical animation tables are stored once.** Actors that share a body
  had separate copies of the same table of frame and duration pointers.

`tools/pack_scene_maps.py` does all but the last after `pack_screen_maps.py`;
`tools/share_exact_assets.py` shares the animation tables. Reports are in
`build/generated/scene-map-packing.json` and `exact-sharing-manifest.json`.

A RAM arena for the entry tables was considered and rejected. Every buffer
large enough is already lent to something that runs while a field is shown:
the attract rows hold the battle effect cache, the gate rows hold the field's
wave lines, and the menu cache holds the Magus stage's plans. An arena would
also have added an expansion to every scene entry.

### Scene entry time

Expanding maps costs time on scene entry, inside the transition's fade. Two
older costs on the same path were removed to pay for it: the scripted map
copies (E4/E5) walked their rectangle cell by cell with every bound and
damage test repeated, and the caption reset cleared 2 KB a byte at a time.
Measured in `g_scene_load_profile` (a frame is 280,896 cycles):

| Scene | Original, cycles | Now, cycles | Change in frames |
| --- | ---: | ---: | ---: |
| Crono's bedroom (six scripted copies) | 604,608 | 433,559 | -0.61 |
| Magus's room (172) | 134,879 | 138,086 | +0.01 |
| Cathedral (save point) | 329,438 | 368,681 | +0.14 |
| Zeal Palace (401), 64 x 48, three layers | 259,244 | 423,961 | +0.59 |

Scenes that run scripted map copies enter faster than before; small maps are
unchanged; the largest maps without such copies are about half a frame
slower. The remaining cost is EWRAM's 16-bit bus: a first version using the
byte decoder from the cartridge took 910,886 cycles at Zeal Palace.

Nothing is expanded while a frame is drawn. The entry dictionary adds one
ROM read per map cell drawn, which happens only for cells scrolled into view.

### Verification

- `tools/checks/test_scene_map_packing.py` rebuilds every packed map, entry table
  and DS tile bank and compares it with the extractor's array.
- The ARM test cartridge expands every packed map of all 479 scenes with the
  cartridge's own code and compares hashes (`tests/test_world.c`).
- The checkpoint replay (`tools/checks/debug_menu_route_test.py`, 645 checks) passes.
- Its 103 captured frames were compared byte for byte with the cartridge from
  before the change: 102 are identical. The Magus capture differs in an
  8 x 21 pixel strip: the edge of the stage's opening reveal, a few pixels
  further along on one cartridge. That reveal depends on which checkpoints
  were loaded before it, on the old cartridge too: the old cartridge compared
  with itself after two different load histories matches on 137 of 201
  frames, the same pattern as old against new (140 of 201). With the same
  history the two cartridges match on 201 of 201 frames, and their game
  state, OAM, VRAM, palette and display registers are identical. The stage's
  own load takes about 5.2 million cycles (18 frames) on both.
- No checkpoint reaches a DS bonus scene; those are covered by the offline
  test only.
- Splitting `src/render/render.c` into its section files left the cartridge's
  SHA-256 unchanged.

## Earlier passes

The November 8 verified cartridge is **28,343,960 bytes (27.03 MiB)**.
The native perspective and pool pass saves
**2,351,856 bytes (2.243 MiB)** in a controlled comparison, with unchanged
reserved RAM. Epoch and ending perspective tables now use native
reconstruction; their remaining sprite commands are still recorded.

The earlier November 8 cartridge was **29,384,860 bytes (28.02 MiB)**.
The [native Lavos fall replacement](native-lavos-fall.md) saves **2,685,688
bytes (2.561 MiB)** against a same-source recorded baseline. Reserved RAM is
unchanged. The current cartridge also includes separate screen-map storage
changes; those are excluded from that sequence-specific savings figure.

The November 7 cartridge was **31,959,660 bytes (30.48 MiB)**.
[Exact asset sharing](exact-asset-sharing.md) saves **1,264,096 bytes**
against the same-source rebuilt baseline, with identical measured opening,
shop and dissolve timing. The historical measurements below describe earlier
content snapshots, before later expansion.

The October 28 cartridge was
**24,236,708 bytes (23.11 MiB)**. A preview and demo pass
saves another 2,819,500 bytes, with audio unchanged and presentation cadence
retained. The port is now 27.77% smaller than its 32 MiB build.

The October 27 tile-storage change reduced it from **33,554,432 bytes (32 MiB)** to
**27,056,208 bytes (25.80 MiB)**, a **19.37%** reduction. Linked payload falls
from 33,207,616 to 27,056,208 bytes: 6,151,408 bytes of actual content-storage
savings. The remaining 346,816 bytes saved were capacity padding.

All 469 drawable locations, 463 event programs, 4,256 dialogue records, 430
actor sets, music, previews and attract data remain included. This changes
storage and upload, not the extent of story support.

## Approach and references

The useful model in [pokeemerald's tileset headers](https://github.com/pret/pokeemerald/blob/master/src/data/tilesets/headers.h)
is shared primary/secondary tilesets, with maps referring to metatiles rather
than complete pictures. Its [graphics declarations](https://github.com/pret/pokeemerald/blob/master/src/data/tilesets/graphics.h)
store 4bpp graphics as compressed resources. Its
[decompression code](https://github.com/pret/pokeemerald/blob/master/src/decompress.c)
loads compressed sprite/palette data into a scratch buffer or VRAM.

[GBA BIOS documentation](https://gbadev.net/gbadoc/bios.html) distinguishes
8-bit WRAM and 16-bit VRAM decompression. LZ10 has a 4 KiB window and matches
of at most 18 bytes. The port already uses LZ10/RLE for Select previews.
An experiment on all existing BG banks produced 2,840,586 bytes with LZ10;
pooling exact tiles plus their indices needs only 1,078,440 bytes. The latter
also allows direct uploads without another decompression buffer.

The SNES principle is to retain reusable graphics and compact references.
This project already decodes the source ROM's LZ packets and retains its
metatile grids. The additional global tile dictionary restores sharing lost
when independently preparing each scene and actor frame for GBA hardware.
The [Konami SNES compression analysis](https://github.com/gocha/sfc-goemon-3-disassembly/blob/main/docs/konami-snes-compression.md)
also illustrates the complementary LZ/RLE approach for cold resources; it is
a reference technique, not a claim about Chrono Trigger's packet format.

## Changes

`tools/pack_rom_assets.py` runs after extraction on normal and test builds:

- Every exact 8x8 tile appears once in its BG or OBJ dictionary. Logical tile
  IDs, screen entries, frame offsets and animated VRAM destinations keep their
  numbering. BG and OBJ pools contain 26,498 and 44,404 unique tiles.
- Identical opacity pieces share their stored rows. Their priority ownership,
  opaque-pixel counts and displayed pixels are unchanged.
- Runtime scenes reference their existing interleaved collision words instead
  of also retaining four byte arrays. Hand-authored test scenes still support
  the original unpacked representation.
- The decoded source arrays remain in `opening_assets.c` for independent
  validation. `opening_runtime.c` follows exported initializer references and
  omits 2,898 offline arrays from compiler input. This also avoids exhausting
  the existing 32-bit compiler's address space.

| Storage | Before, bytes | After, bytes |
| --- | ---: | ---: |
| BG tiles, including dictionary indices | 3,658,048 | 1,078,440 |
| OBJ tiles, including dictionary indices | 3,747,904 | 1,656,892 |
| OBJ opacity masks | 1,983,296 | 1,637,760 |
| Redundant collision byte arrays | 1,075,968 | 0 |

Those rows exclude additional sharing of identical piece tables and small
changes to code and alignment. The linked-payload comparison above measures
the complete result.

`platform_copy_tiles` joins consecutive dictionary IDs into DMA runs. Actor
uploads use the existing presentation queue and VRAM frame cache. The queue
gains 384 bytes. That build used 250,788 EWRAM bytes and 30,680 IWRAM bytes;
the current preview/attract build uses 254,768 of 262,144 EWRAM bytes and
30,688 of the linker's 30,720-byte IWRAM code budget.

The default ROM ends at the word-aligned linked payload. For a flash tool
requiring a capacity-sized image, `tools/build.py --pad`
retains optional power-of-two padding. It does not change the stored game data.

## Verification and remaining work

`tools/rom_size_report.py` reads the ELF without a toolchain dependency and
records file/payload/padding sizes, memory budgets and ROM SHA256 in
`build/re/rom-size-report.json`. It also compares the embedded attract blocks
against their generated binaries. `rom-packing-manifest.json` binds the packed
validation and runtime sources to their hashes. Repeated packing is stable.

Asset checks compare every pooled tile word against its original bank,
reconstruct every OBJ frame and opacity mask, validate all BG/OBJ addressing,
and check collision words, precomposed screen maps and animation destinations.
Native ARM tests exercise direct dictionary DMA and queued mixed transfers
with repeated and nonconsecutive IDs and destination guards. Controller
replays and presentation timing are recorded with the cartridge identity in
the local verification record.
The completed checks include 92,687 ARM assertions, 2,743 full-opening checks,
375 checkpoint-menu checks and 990 later-entry/preview checks. The measured
opening retains one-VBlank steady updates and naming transitions and at most
two VBlanks for cold Fair/Telepod entries. Later preview cases cover Medina,
Magus's Lair, the prehistoric world and Zeal's world from prepared checkpoints.

Four MiB is not an established lower bound for this implementation. Before
the October 28 pass, large categories included 4,569,726 bytes of previews, 4,261,168 bytes of attract
commands/chunks, 2,200,992 bytes of PCM samples and 1,908,736 bytes of precomposed
screen maps. Previews and screen maps overlap playable map information;
the attract data records hardware updates rather than running the original
scene engines, and the audio extractor expands BRR samples and loop cycles.
Closer source-sized storage needs changes to these representations, with
separate timing and audio-quality verification. The original's size alone
does not establish a four-MiB target for the current port architecture.

## Static AC poses

Keeping the event programs' static `AC` assemblies (see the bug ledger)
adds 41,952 bytes: 27,125,352 to 27,167,304 bytes. The frames are ordinary
stored sprite frames, so there is no added scene-load or frame cost.

## Ayla's 11-bit tiles

Decoding Ayla's frames from all 1120 of her tiles changed the cartridge
from 27,169,096 to 27,168,776 bytes (-320): the corrected frames share more
tiles. No load or frame cost changes.

## Battle system messages and the walker

The 14 battle system messages (CE:EF11, 40 bytes each, 560 bytes), Charm's
results, the miss animations and the op 18 walker changed the cartridge
from 27,168,776 to 27,170,216 bytes (+1,440). EWRAM `.bss` grew by 96
bytes (261,404 to 261,500), mostly the four walker slots. The walker's route
is rebuilt on a 256-byte stack grid at each 8-frame step; no load cost.

## Walk router grids

The op 18 walker kept three 256-byte grids and two 256-byte frontiers on the
application stack, five calls deep. The stack is 1,536 bytes and lies directly
above the IWRAM code banks; a melee walk reached 1,988 bytes and overwrote the
loaded bank (see docs/battle-stage.md). The route grid is now one static
array and the flood keeps one queue: EWRAM `.bss` +256 bytes, 768 bytes less
stack on that path, and one flood fewer at each walk start.

## Overworld engine registers and the C2 bank

The overworld engine's 5,632-byte image of low work RAM became four blocks of
named registers (5,184 bytes), the 512-byte RAM copy of each era's property
blocks is read from the cartridge instead, and `ct_world_native_bank` holds
`C2:2E00-6FFF` (16,896 bytes) instead of the whole bank. Measured on the
linked cartridge: 27,375,364 to 27,330,788 bytes (-44,576); EWRAM `.bss`
250,088 to 249,128 bytes (-960). No scene-load work was added, and the logic
tick's median cost on the world maps is unchanged within 1%. Proved by
`tools/checks/world_engine_replay.py`: 60,000 presented frames over ten world
checkpoints and two input seeds equal a cartridge built before the change,
apart from one scanline on three scene-load frames. See
docs/snes-memory-translation.md.

## The time gauge

The gauge's data is stored once in the form the GBA draws:
`ct_world_gauge_obj_tiles` (114 tiles from the C3:8000 packet, 3,648
bytes), `ct_world_gauge_palette` (the C6:FB00 CGRAM, 512 bytes),
`ct_world_gauge_plane_chars` (C6:F700's 32 Mode 7 characters as 8bpp, 2,048
bytes) and `ct_world_gauge_plane_map` (the 32x32 cells C2:7254 repeats,
1,024 bytes): 7,232 bytes. `ct_world_native_bank` grows from `C2:2E00-6FFF`
to `C2:2E00-754F` (+1,360 bytes) for the gauge's scripts and tables. The
linked cartridge grows 17,435,200 to 17,446,152 bytes (+10,952, code
included). EWRAM `.bss` +72 bytes: the world's plane row, row users and
serials kept while the gauge shows (64 bytes) and the gauge's state; the
gauge's OBJ rows are loaded again from their sources on close instead of
being kept. IWRAM `.fast_field` +8 bytes: `render_frame` reaches the tunnel
and the gauge through one call. Nothing runs on scene entry. The gauge's
frame (`gauge_frame`, 161 lines of matrix and window, OAM and palette)
costs a median 88,748 cycles from the cartridge. Proved by the checkpoint
replay: 105 of 106 captured frames equal the build before the change; the
other is `boss-slash`, whose catalog entry changed between the two builds.

## Element badges

The six 48x16 element badges (Light, Shadow, Water, Fire, Mecha, "???") are stored
once as 8-bit Mode 4 pixels with one 16-colour palette each, plus the
seven-entry character table: `ct_element_badges` 4,608 bytes,
`ct_element_badge_palettes` 192 bytes and `ct_character_badges` 7 bytes, 4,807
bytes in all, and `field_badge` adds 108 bytes of code. Measured from the
linked ELF's symbols. The badges are blitted straight from the cartridge when
the root and Status pages are drawn, with no RAM buffer, no IWRAM code and no
scene-load work. See docs/field-menus.md#element-badges.

## Opacity from the tiles

This describes the earlier tile-only storage pass. Immutable pieces now use
the [shared source-opacity dictionary](battle-renderer-performance.md#immutable-source-opacity)
to avoid first-use construction during a frame; live dissolve tiles keep the
tile-derived fallback. Its 632,904 bytes include bounds, row IDs, start offsets
and unique 64-bit rows. This is 626,064 generated bytes above the former
bounds-only representation, with no expanded mask buffer or scene-entry decode.

`ct_obj_mask_pool` stored a 64-bit row of opaque-pixel bits for every OBJ
piece: 1,701,568 bytes. Each bit is exactly "this pixel of the piece's tile
is nonzero" (`tools/gba_video.py` builds both from the same pixels), so the
tile-only renderer read opacity from the tiles it already stored.
The packer proved the equality for every row of every piece of every sprite
before dropping the pool and writing mask 0 into the pooled pieces. Measured
on that linked cartridge: 27,851,672 to 26,148,640 bytes
(-1,703,032).

`OamInfo.mask` holds the piece's list of `ct_obj_tile_pool` IDs, or, tagged
with bit 0, a dissolving piece's live rows, as before. `oam_add` copies a
later piece line by line; where that line has pixels it takes one cover per
line from each earlier, lower-priority OBJ (`cover_line`: one tile row read
and a dozen ALU operations per 8 pixels of overlap) and cuts those pixels.
The battle target brackets read each piece a tile at a time
(`obj_opaque_extent`). No RAM was added; IWRAM `.iwram` grew by 448 bytes,
which the slice-sized audio buffers pay for (docs/audio.md), and `oam_add`'s
stack frame by 16 bytes.

Actor and OAM cycles at the 105 captures of the checkpoint replay
(`g_render_profile[2]`): 1,627,089 in all before, 1,587,538 after; 95
captures cost less, 6 the same and 4 more. The largest rise is Crono's
bedroom (the sleeping cover over Crono), 17,232 to 21,656 cycles, in a
frame whose whole render is 36,732 cycles. The most expensive frame, Queen
Zeal's fight, fell from 118,878 to 104,155 cycles of render. The Magus fight
(`tools/checks/stage_pacing.py`, 4,000 video frames) has 476 late updates against
482 and keeps 172 bytes of stack against 180; its stage bank stays intact.

Verification, against a cartridge built from the same sources before both
this change and the audio buffers:

- The checkpoint replay passes (663 checks). 105 of its 106 captured frames
  are pixel-identical. The Magus capture differs in a 9-pixel-wide strip at
  the edge of the stage's opening reveal, which moves between any two
  cartridges whose frame cost differs (it also differs between two builds of
  this change with identical pixel logic); see the first section.
- The ARM unit cartridge passes (464,317 assertions).
- `tools/checks/world_engine_replay.py`: seven of ten world scenarios present
  identical frames. Opening, ice age and Zeal differ in a few single frames
  (a dialogue window one growth step apart), with the same update number
  and the same VBlank count at every commit and the same end state. A
  cartridge with only the audio change differs in six scenarios the same
  way: the replay's frame sample depends on how long the VBlank interrupt
  runs (src/core/platform.c, "snapshots can straddle the emulator's video
  callback as mixer cost varies").

## Battle banks D0 and E4

The battle code kept whole copies of SNES banks CC, CD, CE, CF, D0, D1 and
E4. Two of them are now stored as what is read.

- **D0 (65,536 bytes) is gone.** No C names it, and the animation script
  interpreter's `rom()` reaches banks CC, CD, CE and D1 only.
  `tools/extract_battle_script_assets.py` still hashes it into the manifest.
- **E4 keeps 43,616 of its 65,536 bytes**: E4:2600-D05F (the pointer words
  at E4:2600 and E4:2800, pose rows from E4:3000, dwell rows from E4:A800)
  and the enemy sprite records at E4:F600-FFFF. The pose readers
  (`battle_anim_entry`, `battle_stats_pose`) form pose and dwell addresses
  from an animation's pointers, a facing up to 3, a window up to 1,023 and
  an entry up to 255; `tools/extract_battle_assets.py` proves every address
  they can form, for every animation a sprite can name, lies in the first
  span, or it refuses to write the arrays. The span ends past the last dwell
  row because E4:CC58-F004 is zeros, so a read there still gets the
  original byte. `ct_battle_e4()` and `ct_battle_e4_record()` in
  `src/battle/battle_data.h` address the spans by original E4 address.

Measured on the linked cartridge: 26,148,640 to 26,063,712 bytes (-84,928).
No RAM, scene-load or frame work was added; record reads now go through a
pointer, and battle logic is slightly cheaper.

Verified against the cartridge built just before:

- the checkpoint replay passes and its 106 captured frames, and every
  capture's actor and OAM cycles, are identical;
- the Magus fight (`tools/checks/stage_pacing.py`, 4,000 video frames) and the Blue
  Imp, Dragon Tank and Golem Sisters fights (3,000 each) present every
  commit at the same video frame with the same action and battle state; the
  logic cycles fell by 8,182, 1,198 and 601 over those three fights;
- `tools/checks/test_battle_assets.py` checks the emitted spans against the ROM.

CC, CD, CE and D1 are read through the animation scripts, the effect
programs and about 130 computed addresses; cutting them needs every handler
table those reach named first ([translation guide](snes-memory-translation.md)).
CF is read whole, as the 2bpp tiles and maps of the effect sheets.

## Enemy dissolves by phase

An enemy's death fade clears each source 8x8 chip in the order CD:010A sets:
two pixel positions a level, 32 levels. Most packed GBA tiles hold pixels of
one chip, seen through a fixed offset, with nothing beneath them, so the
whole fade of such a tile follows from that offset. Measured over the 4,361
assembly frames a sprite can die in: 75,614 of 134,100 tiles fade this way,
and they carry 92% of all fade events.

- Each frame stores a phase byte per tile (`dy * 8 + dx`, or 255) and the
  gap-coded events of the other tiles only, in the same LZ4 stream format.
  `ct_dissolve_delta_advance` clears the level's two positions in every phase
  tile, then applies the events. Clearing a pixel that is already transparent
  changes nothing, so the runtime needs no per-pixel opacity.
- Frames live in one array, `ct_dissolve_frames` (1,512 records after
  removing duplicates across sprites, from 3,449). Per sprite, a 16-bit frame
  table stops at its highest assembly instead of 256 pointers, and identical
  step lists, action tables and frame tables are stored once.
  `ct_dissolve_frame()` and `ct_dissolve_action()` in
  `src/battle/battle_dissolve_deltas.h` read them; the action lookup is a cartridge
  call made only for enemy sprites.

Dissolve storage measured by unique address in the linked ELF (the extractor
aliases identical arrays, so summing symbols overstates it): 1,528,827 to
278,777 bytes. The cartridge fell from 26,063,712 to 24,810,896 bytes
(-1,252,816). IWRAM grew by 48 bytes (the enemy test and call stub in
`actor`). Each fade step now writes two nibbles per phase tile instead of
decoding their events.

Verification, against the cartridge built just before:

- `tools/checks/test_dissolve_phase_tiles.py` replays all 4,361 frames at all 32
  levels both ways, every event against phases plus the remaining events,
  and finds them equal.
- `tools/checks/test_dissolve_delta_stream.py` runs the cartridge decoder on
  emulated ARM for five poses (up to 110 tiles, 87 of them phase tiles) and
  matches hashes of the full event replay at every level.
- The Blue Imp fight (6,000 video frames, three enemy deaths, 93 frames
  mid-fade) shows identical pixels on every frame.
- The checkpoint replay passes, with all 106 captures identical; actor and
  OAM cycles summed over them fell from 1,587,538 to 1,586,872.

## Battle-wall properties and field instruction fidelity

Preserving the independent source battle-wall bit adds 4,392 bytes to packed
collision properties. Together with the field instruction and multipart flash
corrections, the measured cartridge grows from 19,965,512 to 19,970,864 bytes.
EWRAM stays at 261,452 bytes; IWRAM grows from 30,664 to 30,704 bytes.
Lab 16 scene entry costs 8,325 more cycles, with no extra expanded buffer or
scene pass. The recorded battle peak grows by 702 cycles. See
[field instruction and battle correction evidence](field-instruction-fidelity.md)
for the lossless checks, timing scope and frame comparison.

## Field conveyor properties

Collision mover bits 3-6 keep the prop1 conveyor nibble (C0:9D6A). The packed
property packets of the rooms that have belts grow by 1,724 bytes in all; the
largest are scenes 161 (+364), 160 (+284), 244 (+188), 348 (+188) and 159 (+168).
`movement()` grows by 236 bytes. The measured cartridge grows from 17,446,408 to
17,448,424 bytes (76 of those bytes are in battle code that changed separately).
No buffer is added: the nibble expands into the existing collision tiles.

Scene entry, measured in `g_scene_load_profile` from developer checkpoints with
identical inputs on both cartridges (a frame is 280,896 cycles): the property
expansion step costs 5,500 more cycles in scene 161 (Melphyx), 3,906 in scene
160, 1,110 at Death Peak, 926 in the Geno Dome, and -62 to +654 elsewhere. It
is not offset on that path. The nibble is source data the expander has to
write, and a separate sparse list would add a second pass over the same tiles.
The conveyor probe reads one tile after each committed step and does nothing
on idle frames. The checkpoint replay's 106 captured frames are identical to
the cartridge from before the change.

## Black Omen world assets

The Omen's world-map graphics add 2,304 cartridge bytes, stored once: 2,048
bytes of tiles, 32 bytes of palette and the 224-byte colour cycle
(`ct_world_omen_*`). With the code that loads and draws them, the cartridge
grows by 2,848 bytes (17,431,448 to 17,434,296). The world ambient sprite slots
rise from 24 to 40 so the Omen over the Epoch keeps all 37 pieces; this adds
160 EWRAM bytes (`_ebss` 0x0203F604 to 0x0203F6A4). The 160 tile slots it
takes below tile 1024 are used only by battles, never on the world map. The
work runs on world-map entry from story $D4 only. The checkpoint replay's 106
captured frames are identical before and after the change.

## Dimensional Vortex enemies, scripts and palettes

The Vortex enemies, their sprites and techs, and the event, battle and field
corrections add 220,192 cartridge bytes (17,451,248 to 17,671,440). The palette
programs are 3,360 of those: DS programs that equal the original ones reuse
`event_map_palette_seeds`, and equal colour lists are stored once. `.bss` grows
by 16 bytes.

Scene entry, measured in `g_scene_load_profile` on both cartridges with
identical inputs, costs 742 to 1,813 more cycles in five of six original scenes
and 11,737 (4% of a frame) in the cathedral save room. None of it is offset on
that path.

## Dimensional Vortex animated tiles

The moving tiles of 29 Vortex rooms add 24,800 cartridge bytes (17,671,440 to
17,696,240) and no EWRAM or IWRAM. Frames are stored raw because the VBlank copy
reads them directly, as in the original rooms; equal frame sets are stored once,
and 61 of the 64 DS tile programs reuse `ct_tile_dma_programs`.

Measured on both cartridges with identical inputs in eight of these rooms (594,
632, 641, 643, 645-648), a mean frame costs 243 to 2,118 more cycles and the
busiest frame reaches 124,196 of 280,896. Scene entry costs 245 to 2,684 more
cycles (under 1%) for arming the tracks and marking the animated tiles. It is not
offset: the entry path has no work that these rooms could drop.

## Staff-credit pages

The five interstitial staff pages (FF01/61) are deflate packets of each page's
visible map and tiles. They replace a 2bpp name font and a 4bpp role font
expanded to 4bpp, five full 32x32 maps and five OAM images. Generated data
falls from 18,725 to 4,205 bytes, and the cartridge from 17,696,176 to
17,681,648 (14,528 bytes). Setting the pages in the port's one-colour fonts
and storing two palette entries a level instead of four brings the data to
2,860 bytes. Expansion uses the render scratch, so no RAM is
added.

A page expands once, while the screen is black. In the idle attract demo the
fifth page opens 3 refreshes later than before, over about 8,200 refreshes;
each page still runs its 105 visits. All five pages' VRAM matches the packets
expanded on the host (`tools/checks/credits_route_test.py`), and the 106 checkpoint
replay frames are identical to the previous cartridge's.

## Ending staff text

The ending's staff text uses the port's menu font (DIV-009). The changes to the
stored data are:

| Data | Bytes |
| --- | --- |
| Recorded ending streams and their shared tiles | +42,940 |
| Field-caption font, replaced by 864 bytes of menu letters | -1,184 |
| Sequence packets no code reads | -142,288 |

Most of the stream growth is the fireworks, staff pages, balloon and Dream Team
list that earlier streams left out. `extract_sequence_assets.py` now
writes only the two packets entry 7 copies into its arena; the displays carry the
other pictures already.

The five ending streams still show every update in one refresh; the most expensive
costs 239,706 cycles against 243,523 before. A field caption is
recomposed only when its plane or view changes. The busiest update in the caption
endings played (scenes 91 to 95, 239 and 240) costs 247,482 of a refresh's
280,896 cycles. No buffer is added.

## DS item descriptions

The DS descriptions of 211 SNES items, seven Arena gear pieces and eight
supplies are plain strings: 8,443 bytes of text and 1,028 of pointers. The menus
read them while drawing a page, so they are not packed, and they add no buffer.
The Items and Equipment pages draw them only when the page changes, the shop
only when the selection does.

A shop selection costs up to 255,683 of a refresh's 280,896 cycles in the most
expensive case, the eighth window design with three members; without the
descriptions it cost up to 232,717. Drawing them through the general pixel
writer and restoring part-width panel rows overran the refresh there, so
`art_small_text` writes the menu cache directly and the panel restores the rows
last used with block stores. `tools/checks/shop_route_test.py` holds each selection to
one refresh over all eight rows and all eight designs.

## R-Series encounter recipe

The ordinary powered-Factory R-Series checkpoint adds 1,696 cartridge bytes
against a build with the same engine, assets and movie sources, and no RAM
sections grow. The integrated image is 32,569,308 bytes, within 32 MiB.
Its recipe reaches combat after 5,922 native updates, including the original
shutter and Robo events. The 3,600-frame battle sample peaks at 244,874 cycles;
the controller-only victory and field return peak at 250,244, with no missed
display commits. No new loader, decompressor or per-frame rendering path is
introduced. See [R-Series evidence](boss-r-series.md) for capture scope and
the same-source checkpoint picture comparison.

## Golem Boss recipe and idle discovery

The Golem Boss recipe and the cached, idle-time music discovery change grow
the same-source cartridge by 676 bytes, from 32,510,140 to 32,510,816.
Initialized EWRAM grows from 1,148 to 1,152 bytes for two cached scalar bytes
and alignment; BSS remains 258,628 bytes and resident IWRAM 21,024. There is
no new scene-entry loader or expanded asset buffer.

The integrated 42-boss runtime covers 138,159 frames without missed commits,
budget overruns or avoidable clipping; peak measured work plus IRQ cost is
268,321 cycles. The longest song lookup costs 2,633 cycles and runs during
presentation idle time, with 4,928 cycles reserved or a deferral until the
display commits. See [idle discovery](boss-idle-discovery.md).

Of 107 existing non-Magus checkpoint pictures, 105 are pixel-identical to the
same-source control. Two change only the catalog-count digit's six-by-eight
pixel cell; one new Golem Boss picture is added. The replay's optional
`--skip-magus` omits scene 172's redesigned encounter while still checking
all compiled catalog bytes, including that row.

## The Dream Devourer's stage

The shell, floor, maps and colours take 22,176 bytes and the stage code no new
buffer: its rows and the screens it restores use the Magus stage's space in `menu_cache`.
The cartridge grows by 27,504 bytes against a build of the same sources without it; EWRAM grows
by 24 bytes. IWRAM is at its limit of 30,720 bytes.

## Refreshed idle-discovery verification

The synchronized cartridge described in [idle discovery](boss-idle-discovery.md)
is 32,528,624 bytes, leaving 1,025,808 bytes below the 32 MiB limit. Against its
same-source checkpoint control (32,527,852 bytes), the Golem Boss catalog recipe
and music-discovery changes add 772 cartridge bytes. Initialized EWRAM grows
from 1,148 to 1,152 bytes; BSS stays at 258,820 bytes and resident `.iwram` at
21,024 bytes. No expanded asset buffer or scene-entry work is added. These
figures use the refreshed assets and compiled catalog; the earlier 676-byte
comparison above uses the preceding asset snapshot.

## Arena cheers and training pages

The cheer rules, the rival's preparation page, the training forecast and result,
and the tier prizes add 5,680 bytes to a build of the same sources without
them (33,237,952 against 33,232,272), which leaves 316,480 bytes below the 32 MiB
limit. EWRAM grows by 24 bytes and IWRAM by none, with 1,548 bytes of EWRAM and 16
bytes of IWRAM left. The cheers and the mark's place fit the fighter record's spare byte, and no
buffer is added.

Over a solo match the median drawing cost is 80,658 cycles against 80,632. A frame
that rebuilds the whole picture, which happens when a message changes, peaks at
906,841 cycles against 846,982. The gauge advances by updates, so such a frame
does not move the time in which a cheer works. No scene-entry work is added.

## Boss reward phases

The [scripted-exit and reserve-XP corrections](boss-reward-phases.md) add 224
cartridge bytes against their frozen same-source control: 32,530,256 becomes
32,530,480 bytes, leaving 1,023,952 bytes below 32 MiB. Initialized EWRAM
remains 1,152 bytes, BSS 258,820 and resident IWRAM 21,024. No storage format,
expanded buffer or scene-entry work is added. Across 43 non-Magus runtime
samples the peak remains below budget at 261,642 work-plus-IRQ cycles, with
no missed commits or overruns.

## Extras guides

Against a build of the same sources without it, the [Extras redesign](extras-viewers.md)
takes the cartridge from 32,869,840 to 31,835,600 bytes: 1,034,240 bytes less.
Most of that is the unread DS enemy resources (about 678 KB). The Dojo, enemy and
Atlas pictures take 866,578 bytes with their palettes, where the Dojo and Atlas
pictures took 1,192,323.

Opening a page, in video frames for two game frames: a Dojo tech 9 (the page took
4 and its separate picture 16), an enemy 6 (was 5), an Atlas map 11 (unchanged).
With an enemy animating, 120 game frames take 122 video frames. Entering a scene
does no added work. The replay's 127 captures are identical to those of the
control build.

The Arena backdrop, text colours, symbols and Dojo tabs add 3,352 bytes against
their same-source control: 31,837,800 becomes 31,841,152. The backdrop stores no
picture of its own. An enemy page opens in 7 video frames, and 120 game frames
with an enemy animating take 124.

## Menu buttons and element icons

The [field menu's pictures](field-menus.md#buttons) are plain 8bpp images: 2,048
bytes for A, B, L and R at rest and pressed, 1,024 for Start and Select, 1,792 for
the seven weapon types and 1,728 for the six element icons with their palettes.
They share one 32-byte palette otherwise. They stay unpacked because they are drawn
while a menu is shown. Entering a scene does no added work, and no buffer was
added. The pages'
[redraw cost](field-menus.md#redraw-cost) is recorded with them.

## Arena monsters as sprites

The Arena's match, shop and link pages draw their monsters as hardware sprites
from the pictures already stored for them, so no prepared copy is added. The new
data is the three ailment pictures, two frames of at most 16 by 16 pixels each,
and their 16 colours. Entering a scene does no added work and no EWRAM buffer was
added; the sprites use the object VRAM a bitmap page leaves free. The frame costs
are in [arena-of-the-ages.md](arena-of-the-ages.md#drawing-cost). With the Arena's
other changes the cartridge goes from 31,841,824 to 31,841,696 bytes. The replay's
captures are identical to those of a build without the change, apart from the
count of checkpoints in its menu.

## Unread record fields

A check of every generated record field against the runtime found 98 of 1,924
that nothing reads. The ones that cost space and are not needed by a packer or a
test are gone: the race's second copy of its sprite palette, the menu art's
second triangle, the Dojo picture's skill numbers, four Atlas map and two Atlas
point fields, and the raw envelopes beside the converted ones in the DS
instrument zones. With the 200-byte table and the code for the
[Blackbird's hull light](bug-ledger.md), the cartridge goes from 31,841,680 to
31,837,232 bytes, 4,448 less.

About 19 KB of unread fields stay in the scene and sprite records, which the
packers and tests read by position. The debug menu's checkpoints take about 71 KB
and leave only with `--no-debug-menu`.

Entering a scene does no added work and no buffer was added. The hull light costs
13,000 cycles a frame in scene 366 only, where the peak becomes 70,000 of 280,896
with no late frame; other rooms measured within 70 cycles. The replay's 128
captures are identical to those of the build before the change.

## Arena hearts and training lines

The heart over a cheered monster is two pictures of 16 by 16 pixels and 16
colours, 288 bytes, sent once with the ailment pictures to object VRAM that a
bitmap page leaves free. The descriptions of supplies and eras are the DS lines.
With the pages' code the cartridge grows by 2,048 bytes. Entering a scene does no
added work and no EWRAM buffer was added; the frame costs are in
[arena-of-the-ages.md](arena-of-the-ages.md#drawing-cost). The replay's 128
captures are identical to those of a build without the change.

## Overworld story scenes

The lights, pictures and storm of the overworld's story scenes add 20,552 bytes. No
IWRAM is used and 296 bytes of EWRAM: a light is its measurements, and its edges are
built into the menu cache, which the overworld leaves free. The pictures are expanded
into the cloud layer's VRAM when a scene asks for them. Frame costs are in
[world-ambient.md](world-ambient.md#story-scenes-with-lights).

## Overworld Select maps from the live maps

`ct_world_map_pixels` takes 102,400 bytes and replaces the eight stored pictures
and their decoder, 83,179 bytes. With the 84 tiles of blocks that only story
scripts place, 2,688 bytes before packing, the overworld shows its later buildings
in play and on the Select map. No RAM is used. The Select map opens in 28 frames,
from 26 with the stored pictures, and entering an era costs what it did.

## The stages of 1999 A.D.

The three rooms' pictures, maps, colours and eras are 121,199 bytes, kept as word packets
and expanded straight into VRAM. With their code and the names of 17 enemy parts the
cartridge grows by 129,280 bytes. No EWRAM buffer was added; the shadows'
and colour copies' state takes 50 bytes. Frame and load costs are in
[battle-stage.md](battle-stage.md#lavos-in-1999-ad).

## Native cutscenes

FF2A, FF2B, FF2D, FF2E, FF2F and FF9B run natively. The cartridge falls from 32,710,164
to 31,477,748 bytes (1,232,416 saved) and EWRAM in use from 261,656 to 259,328; costs are
in [native cutscenes](native-cutscenes.md#cost). No sequence plays from a recording, so
the passes above that share, predict or repack recorded streams describe storage and
tools that are no longer there.

## Dialogue portraits and the wide window

The cartridge grows by about 161,000 bytes, to 31,643,592 with the native cutscenes: 140 portraits of 1,088 bytes, the wide
window's right edge in eight colours (10,240 bytes), the speaker table and the code. The
48x48 menu portraits are stored once, as tiles of 256 colours, for both the menus and the
naming screen; the naming screen's own copies are gone. No IWRAM or EWRAM buffer is added.

The eyes before enemies' lines in a fight add about 5,400 bytes: 15 strips of 292 bytes, the sprite
table and the code. The strips are drawn from four pictures made for them, three sprites of the ROM
and the speakers' own portraits at build time; those four are not stored whole.

In the Trial, Dalton's throne room, Guardia Castle and Ayla's hut the costliest frame
with a box open goes from 186,126 cycles to 216,986 of the 280,896 in a frame, and no
picture is late. With the option off the cost is as before. The speaker
table is grouped by the names' first characters with an index, so a search reads only the
names that can fit, and looks at the people in the room only for a row whose name does. A
message without a name takes its face from an array indexed by the sprite. In Guardia
Castle this lowers the costliest frame from 202,472 cycles to 198,107.

## The DS window font and the Arena's pages

The cartridge grows by 22,216 bytes, from 31,658,976 to 31,681,192. The font takes 1,552
bytes, twice what it did, because each glyph keeps its shadow. Most of the rest is the
row tables and shaded strips of six windows: the Arena shop's monster page and the left
columns of the stable's first page and of its training pages. Drawing a letter costs the
same: `render_init` still turns it into one word a row. Holding Down in the Arena's shop
drops no frame, buying or selling.

## The X11 menu font and the domes' screens

The release cartridge grows by 8,624 bytes, from 31,595,500 to 31,604,124. The font
takes 970 bytes in place of 485, because a glyph is ten rows, two bytes a column. The
settings page has windows of its own for its twelve rows, the 1999 A.D. domes load the
screen sprite, and one portrait of 1,088 bytes is new. Holding Down in a full bag drops no
frame.

## Clothes, portraits and beds of 1999 A.D.

The cartridge with the developer menu grows by 59,928 bytes, from 31,698,368 to
31,758,296. Of these, 1,336 are the rest scenes and the walls below the mountains. The
eighteen portraits take 1,088 bytes each; the rest is the tiles and records
of eighteen actors with four facings each, stored in the shared OBJ tile pool. No EWRAM or
IWRAM is added. Costs are in [world-1999.md](world-1999.md#cost).

## The small domes' interiors

The cartridge with the developer menu grows by 31,336 bytes, from 31,758,296 to
31,789,632. The composed map (location 463) brings 666 tiles, its grid, 264 blocks, floor
properties and a palette; the scene tables and the merged colours of the overworlds'
palettes take the rest. No EWRAM or IWRAM is added. Costs are in
[world-1999.md](world-1999.md#cost).

## Sample copies, movies and room palettes

The cartridge with the developer menu grows by 1,474,240 bytes, from 31,835,984 to
33,310,224, and 244,208 of the 32 MiB are left.

| Part | Bytes |
| --- | ---: |
| Ten movies, more bytes for the scenes that lost the most detail | +1,872,840 |
| Rate copies of instrument samples that nothing plays | -410,814 |
| Everything else: palettes of 23 rooms, hidden marks of the Select maps, code | +12,214 |

No sample that remains is changed. Over 717,456 frames, with every song under each of its
conditions and every effect at its lowest and highest pitch, both cartridges read the same
samples at the same position, step and gain. No EWRAM or IWRAM is added.

Entry to a recoloured room copies the same palette page and the same seed as before. Of 24
rooms measured, 20 load in the same time, three in about 6,700 cycles less and scene 632 in
6,697 more, because different colours merge into different composite rows.


The activity controls, battle handoff hold, effect-cache ownership, portrait palette
and Keep Select-map corrections build to 33,426,824 bytes in the developer-menu
cartridge (127,608 bytes below 32 MiB). Compared with the retained pre-correction
33,422,976-byte baseline, the complete presentation batch adds 3,848 bytes,
including the optional boss setting and earlier stage adjustments. The six new
hidden-map rectangles use 30 table bytes. No expanded-data buffer is added;
WorldState remains 90,064 bytes because the handoff byte uses padding. In the
2,789-frame Cursed Woods comparison, peak/mean work increase by 46 cycles and no
frame exceeds the video budget. Eye palette changes are intentional color edits;
all indexed pixels and other palette entries remain identical.

## Finer copies of short driver samples

The [short driver samples](audio.md#short-driver-samples), together with the battle and
text corrections built with them, take the debug cartridge from 33,526,564 to 33,532,036
bytes (+5,472).
