# Native GBA rendering and performance

The first prototype drew every field frame in software. It used Mode4 (one
8-bit bitmap): it copied a pre-composited 240x160 window of the whole map from
ROM, then blended every actor in pixel by pixel against a per-pixel occlusion
map. This cost about 60k cycles for the background and 25-37k per actor. With
the music mixer (about 100k per VBlank), field scenes ran well past the
280,896-cycle frame.

Commercial ports don't work this way. FF6 Advance, and GBA engines in general,
let the hardware compose the picture. pokeemerald ([pret/pokeemerald](https://github.com/pret/pokeemerald))
was the reference for how such an engine is organised. The renderer now
follows the same shape:

| Technique | pokeemerald counterpart | Here |
| --- | --- | --- |
| Hardware tile BGs, metatiles, camera ring buffer | `field_camera.c` draws metatiles into a 32x32 BG tilemap and redraws only the row/column the camera uncovers | `src/render/render.c` `stream_map`: four 32x32 screen blocks hold the visible 31x21 cells; moving the camera draws one column or row of 8x8 cells per layer |
| Hardware sprites, frame images copied on demand | `RequestSpriteFrameImageCopy`, OAM buffer | Actor frames are pre-tiled 4bpp OBJ pieces; a frame cache keeps drawn frames resident in OBJ VRAM and uploads a new frame once |
| Register/DMA writes deferred to VBlank | `CopyBufferedValuesToGpuRegs`, `ProcessDma3Requests` | `g_video` shadow registers and `platform_queue_copy`: scroll, blending, OAM, palettes and tiles change together at VBlank |
| Palette fades in RAM | `gPlttBufferFaded`, `BeginNormalPaletteFade` | Brightness fades the palette copy, so BLDCNT stays free for the scene's colour math |
| Halt instead of spin | `VBlankIntrWait` | BIOS `Halt` until the frame is applied (`IntrWait` can sleep through a VBlank) |
| Hot code in IWRAM as ARM, the rest Thumb in ROM | `IWRAM_CODE`, `-O2` game code | Map streaming, OAM building, text, `memcpy`/`memset` in IWRAM; event VM and world logic built at -O2 |

## Foreground IWRAM banks

The field renderer, native sequences, and recorded scenes have separate ROM
images for the same IWRAM window. The field bank is 7,424 bytes; the Epoch bank, at
7,432, sets the window size. The recorded bank fits 1,576 bytes of raster and command code
and working data in that space, including a 480-byte source palette for
live-field compositing. Audio, IRQ code, audio DMA pages, and any palette,
OAM or raster data used by an IRQ or queued DMA stay resident.

To add a bank, give it an output section in the linker `OVERLAY` and an
entry in the `platform_frame_bank` table. Place foreground routines and
small, frequently read graphics tables or scratch in that section. Select
the bank from resident code at the mode boundary and initialize writable
working data before using it. Treat pointers into the window as valid only
for the selected mode. Large tile streams can continue through the existing
ROM, staging and VRAM upload path. The loader copies in short DMA3 chunks
so VBlank can run between chunks. The linker rejects direct cross-bank
references and checks the largest bank plus resident IWRAM against the
30 KiB allocation. [GNU ld overlay layout](https://www.sourceware.org/binutils/docs/ld/Overlay-Description.html).

The Lab 32 verification build uses 29,960 of 30,720 allocated IWRAM bytes,
including the shared window. Moving the audio DMA pages and slice scratch
into resident IWRAM released 1,792 EWRAM bytes. The FF00 and FF09 replays
verified field-to-sequence-to-field bank loads. The FF9B replay
verified the portal's bank and its return to the field.

The audio sequencer's less frequent event handlers run as Thumb in ROM.
The plain-voice dispatcher, sample loops and DirectSound DMA pages stay in
resident IWRAM. In the same-source comparison, resident IWRAM fell from
21,232 to 20,200 bytes and the largest bank occupied 8,256 bytes. That
reduces the linked total from 29,488 to 28,456 bytes and leaves 2,264 bytes
of the 30 KiB allocation free.

On the 4,000-frame Magus replay, late commits fell from 487 to 280. The
stage bank matched its cartridge image throughout. The stack low-water
mark moved from `0300790C` to `030078C4` while its separation from the
stage bank's end increased from 1,500 to 2,460 bytes. See
[the mixer cycle tables](audio.md#resident-mixer-and-sequencer) for the
sequencer peak costs and the DMA sample comparisons.

With the later renderer linked into both builds, the same audio change
reduced `_iwram_used` from 29,728 to 28,696 bytes. On the 4,000-frame Magus
run, median IRQ time fell from 92,665 to 85,439 cycles and late commits fell
from 581 to 414. Both stack low-water marks were `0300781C`. The measured
distance from the stage bank to the stack increased from 1,020 to 2,052
bytes and the loaded bank matched its cartridge image in both runs.
The raw route capture matched 103 of 105 screenshots. The two differing
captures fell during the Magus entrance and Lavos Spawn transition. A
105-frame trace of each transition found 11 distinct matching visible
Magus frames and 15 distinct matching visible Lavos Spawn frames.

Battle prefill adds 632 resident IWRAM bytes, including a 448-byte stereo
DMA page. The linked total is 29,328 bytes and the stage bank occupies
8,296 bytes. The Magus replay reported 389 late commits over 4,000 frames
against 409 with the IRQ mixer. Dragon Tank went from 20 to 2 and Yakra
from 41 to 14. There were no missed audio deadlines or damaged banks.
See [three-page mixer](audio.md#three-page-mixer).

The checkpoint replay matched 103 of 105 raw screenshots. The remaining
captures sample the Magus and Lavos Spawn transitions at different times.
The paired frame traces include five distinct matching visible Magus
frames and 15 matching visible Lavos Spawn frames.

## Backgrounds

`tools/gba_video.py` converts the original chips, metatiles and CGRAM into
GBA tiles at build time. The SNES uses Mode1 with a priority bit on every
chip. The GBA has one priority per layer, so each SNES BG becomes a low and a
high sub-layer. Sub-layers that never draw are dropped. The opening fields use
five: BG1 low/high, BG2 low/high and BG3 low. BG1 high and BG2 high share one
GBA layer. Where both have a chip, the extractor generated a composite tile,
and the runtime finds it by binary search on the two screen entries. The
mapping keeps the original depth order:

| GBA BG | Contents | Priority | OBJ in front of it |
| --- | --- | --- | --- |
| 0 | BG1/BG2 high chips | 1 | SNES OBJ3 |
| 1 | BG1 low | 2 | SNES OBJ2, OBJ3 |
| 2 | BG2 low | 2 | SNES OBJ2, OBJ3 |
| 3 | BG3 low | 3 | all |

The palette keeps the CGRAM layout. Original chips keep their palette
numbers, BG3's 2bpp palettes sit inside palettes 0/1 as in CGRAM, and
palettes 8-15 hold composite colours. The SNES additive and half-additive
colour math with BG3 on the sub screen becomes GBA alpha blending (EVA = EVB =
16 or 8).

The extractor renders the GBA layers as the PPU would and compares them with
the original SNES composite over every camera-reachable pixel. The manifest's
`gba.background_mismatch_pixels` records the result:

| Scene | Mismatched pixels | Cause |
| --- | --- | --- |
| Crono's house, bedroom, exhibits, Truce | 0 | |
| Leene Square | 29 of 356,352 | composites with more than 15 colours |
| Leene's Bell | 524 of 282,624 | composites with more than 15 colours |
| Tent of Horrors | 384 of 57,344 | BG1 low over BG2 low over BG3: GBA blends only with the layer directly below |

The Mode4 build had to merge background shades into one shared 256-colour
palette. The hardware palettes remove that: every actor and nearly every
background colour is now exact.

Original map edits (`E4`/`E5` copies, door frames, the curtains) change the
mutable map; the renderer then redraws the visible cells. The pre-composited
curtain images are no longer needed at runtime.

The Telepod's BG3 also retains the map header's base scroll speeds and the
original `E6` signed4.4 drift. Each hardware BG has its own streamed screen
ring, so the clouds move without moving the actors or camera. The current
merged BG1/BG2 high layer still follows its front source if their scrolls
diverge; the opening Telepod's moving BG3 uses a separate layer.

## Sprites

Each original 16px assembly unit selects the source object's committed upper
or lower priority. The extractor retains that ownership while covering the
pixels with legal GBA OBJ shapes (8x8 up to 64x64); transparent cells are
skipped. A horizontal row split cannot reproduce units which cross that row.
OAM is built back to front in the original order.

Assembly bounds come from the signed source-unit offsets before cropping.
The former 96x96 preview canvas at origin40 silently discarded pieces outside
that preview, including Gato's upper head and some special character poses.
The complete source raster is now retained for all92 sprite sets. Independent
unbounded reconstruction checks every referenced assembly; native packing
still requires at most100 tiles and7 pieces per frame. Gato's scene6 video
regression also compares the restored head directly with the original palette
pixels, rather than using the old clipped preview as its expected image.

The complete dense reference rasters remain in generated source for decoder
tests; the manifest records each deduplicated `raster_array` name.
The native renderer reads the packed `CtGbaSprite` tiles instead, so
`CtOpeningSprite.frames` is null and section garbage collection omits those
unused rasters from the cartridge. This recovers10,645,823 bytes of redundant
pixel data without reducing source pose coverage or changing runtime drawing.

Two ordering details matter:

- The SNES resolves overlapping OBJs by OAM order alone: the sleeping-cover
  sprite, behind the bedsheet BG, hides Crono's lower body. The GBA favours the
  higher priority instead. Where an earlier, lower-priority actor overlaps a
  later piece, the renderer clears those covered pixels in a temporary copy
  of that piece's tiles. The earlier actor's opaque pixels are read from its
  own 4bpp tiles (a nonzero nibble is opaque), one line at a time and only
  for lines where the later piece has pixels; see
  [ROM storage](rom-size.md#opacity-from-the-tiles). A64-tile staging bank and byte-to-nibble masks keep
  this bounded and avoid changing uncovered pixels' priority. The cover,
  bedsheet BG and Crono can therefore retain their own ordering.
- OAM is uploaded sorted by priority. On the GBA (and in mGBA), a
  higher-priority OBJ later in OAM also lifts earlier OBJs' pixels under its
  transparent pixels in front of the BG.

## Text and menus

The dialogue window is eight 64x32 OBJs in front of everything. Its two
rows use two OBJ palettes, whose colours change while the screen is drawn to
show the whole SNES-style darkening texture (`tools/window_shades.py`). It is redrawn only when its text, page or
choice changes. Drawing goes straight into OBJ
VRAM, alternating between two 256-tile buffers: OAM switches to the new one
at VBlank, so a half-drawn window is never shown. The empty box is
pre-rendered, and each glyph row is one or two masked 32-bit writes.

Full-screen menus use double-buffered Mode4 pages, which overlap field VRAM,
so the field is reloaded when it returns. The name-entry and Battle Mode
screens are built from the original menu art in the ROM (`ct_menu_art`, see
`gba_video.menu_art` for the addresses): the character portraits, in the colours
of `data/portrait-colours.json`, the Battle
Mode logo, the hand cursor, the name triangles and the 8x10 keyboard. Every
menu, shop, map, Extras and Arena window is one of the extracted dialogue-style
windows of `tools/extract_shop_assets.py` (`PORT_WINDOWS`): the selected window
colour's frame, cropped by `WINDOW_CROPS` and shaded by
`gba_video.window_shade`, which runs the dialogue ramp (+8 to -3 RGB5) from
each window's first line to its last. The runtime draws them with
`port_window`; no menu builds a window from the 9-slice tiles at run time, so
the cartridge no longer stores those tiles (`ct_menu_art` dropped its 10,240
bytes of window tiles, 128 bytes of colours and 16-byte fill table). The static picture is drawn once into `menu_cache`;
only the hand, triangles and typed name are redrawn, on each page after
its copy, using 16-bit VRAM writes. The field menu, area map and shops keep
the scene's Mode4 palette.

## Telepod portal

Original `88` commands upload complete inline OBJ palettes and rotate the
selected shared palette at the source interval. Palette source IDs preserve
sharing between the two vortex sprites while active PCs keep separate rows.
Restoring a referenced palette replaces colors1..12 and retains13..15, as in
the original. The unused opening `$4x/$5x` ramp forms remain unimplemented.

The portal's shimmering rim is not drawn by the vortex. The vortex OBJ
stops a pixel short of the window's edge, and through that gap shows BG3's
drifting glow (CGRAM 29..31: white, light blue, blue) or the black
backdrop, so the rim flickers white and black as BG3 scrolls (snes9x layer
toggles on the open portal). Scene 8's object 0 writes those three colours
with `4E 3A 20 7E` to the base palette page `$7E:2000`, and the load copies
base to live before the fade-in (oracle: the base write, then the live
page six frames later). `event_load` now ends with that copy; without it
the scene palette's browns stayed, and the rim showed brown and black.

The `FF90/91` portal opens and closes a circular mask over BG1/BG2. A native
port of original C3/0077 builds the scanline edges, retaining its carry and
clipping quirks. WIN0 masks the field inside the circle, revealing the original
OBJ vortex behind it. HBlank DMA0 changes WIN0H each scanline; audio uses
DMA1/2 and queued transfers useDMA3. Two161-entry tables keep the active
frame stable, and every VBlank restarts DMA even if rendering took longer.

Nineteen fixtures execute the original ROM instructions independently; eight
also match complete unmodified SNES WRAM captures. Native tests cover all
byte-sized radii at four offscreen corners. That sweep caught and fixed a
top-fill buffer overwrite when the circle center was below the224-line source
viewport. Only visible lines are retained in the GBA buffer.

## Frame order

1. Game update (`world_tick`, original event VM).
2. `render_frame`: stream newly visible map cells straight into VRAM. They are
   off screen until the new scroll applies. Build OAM, queue changed tiles,
   palettes and the OAM upload, and fill `g_video`.
3. `platform_present` waits in the BIOS.
4. VBlank interrupt: restart the audio DMA first (it must not drift), apply
   `g_video` and the copy queue, then mix the next audio frame.

## Measurements

Pre-combat actual-video baseline, update + render cycles per checkpoint, music
enabled. The GBA frame is 280,896 cycles. The VBlank music mixer peaked at
128,204 cycles in this route and is outside these spans unless a frame
overruns. The Mode4 column is the historical software-renderer baseline.

| Checkpoint | Mode4 software renderer | Tile-mode renderer |
| --- | --- | --- |
| Sleeping (dialogue open) | 291,362 | 59,009 |
| Bedroom | 108,411 | 26,415 |
| Curtains closed / open | 102,146 / 102,163 | 21,923 / 18,487 |
| Stairs | 132,049 | 27,492 |
| Mother's dialogue | 150,231 | 30,487 |
| Downstairs, after dialogue | 130,488 | 38,213 |
| Truce overworld | 75,619 | 10,961 |
| Fair entry | | 54,509 |
| Fair show | | 73,845 |
| Candy stall | | 34,063-37,537 |
| Telepod introduction | | 54,985 |
| Telepod portal | | 96,763 |
| Standalone time tunnel | | 43,445-61,988 |
| Controllable canyon landing | | 17,448 |

These checkpoints fit the frame budget together with the mixer. They are not
a guarantee about every frame. The route's largest update/render span is
4,615,867 cycles during loading; scene setup and some large changes still
take multiple frames while faded. The hardware title renderer and the attract
demo have separate measurements in `title-intro.md` and `attract-demo.md`.

Current combat build memory:219,672 bytes EWRAM of262,144;26,040 bytes IWRAM
code/data of30,720 (a separate2KiB stack region remains reserved);23,403,744
bytes ROM payload, padded to32MiB. The battle state uses2,204bytes. Large
window-preparation functions remain Thumb in ROM with explicit noinline
boundaries, preventing them from expanding the IWRAM renderer. The earlier
field-only145KiB EWRAM figure predates title caches and the native tunnel.
The tunnel's two raster buffers cost11,592bytes.

Scene loads (map copy, original initialisers, VRAM upload) still take
several frames while the screen is faded.

## One frame budget for every fight

Every fight, on either boss stage or an ordinary arena, draws on the same four things:

| Shared | Limit | Users |
| --- | --- | --- |
| Time | 280,896 cycles a refresh | Game and drawing (up to 200,000 in a heavy tech), the next page of sound (75,000 to 130,000), interrupts (6,000 to 14,000) |
| HBlank DMA | Channels 0 and 3 | Floor rows, window edges, palette rows, scroll waves |
| Fast memory | 32 KiB of IWRAM, of which 40 of the 30 KiB for code and data are free | The mixer, interrupts, one frame bank and one work bank |
| Work RAM | 256 KiB of EWRAM, nearly full | Everything prepared ahead |

So a saving in one place can be a cost in another:

- **A channel is taken.** Palette rows by DMA3 took Magus's stage from 9 late pictures to 4 and
  the Devourer's from 0 to 10: there both channels are busy, and the fallback was slow. The
  fallback had to be made fast too.
- **Fast memory moves.** Code placed in IWRAM for one fight pushes other code to the cartridge,
  where it takes several times as long.
- **Overruns add up.** A frame over the limit hands its excess to the next, so the late picture
  comes up to twenty frames after its cause. A few hundred cycles anywhere move it to another
  tech, or make it appear in one that was clean.
- **The music decides.** The same tech from another place in the song meets a cheaper or a
  dearer mix. One clean sweep is no proof.

The rules that follow:

1. Prefer a saving that every heavy frame gets (the mixer, masks, copies, palettes) to one for a
   single tech.
2. Judge each change on both boss stages and two ordinary arenas together, over all 116 party
   techs, and the hardest techs from at least eight places in the music.
3. When a change takes a DMA channel or IWRAM, measure the scenes that already use it.
4. Compare pictures and samples with the build before, so that no saving drops an effect.

`tools/checks/stage_pacing.py` plays either boss stage and reports late pictures and the stack left.

## Native first-battle profile

Final playable SHA256:
`2aa99b651a2ccbcdb0f72e3c6bd22c1c462c1faecbf75b3ed53ef7fbef8102ba`.
The actual-video frontend replays the physical opening route and wins the original
three-Blue-Imp encounter, checking pause, menus, blocked escape, actual
enemy/PC actions, rewards and field return. No HP, position or story writes
are used. It passes94 route checks and verifies the launch ROM still matches.
Qt debugger profiles retain their own older ROM identities; the current
playable measurement below is from the actual-video route.

| Combat measurement | Actual-video mGBA0.11-212 |
| --- | ---: |
| Observed combat updates |1650|
| Largest update/render span |152,203|
| Largest renderer span |144,886|
| Largest observed music span |113,742|
| Largest observed update/render + music sum |234,930|
| Largest active-combat VBlank interval |1|

All cycle counts are below the280,896cycle frame budget including the observed
audio work. The largest summed span uses about83.6% of a frame. The observed
sum combines the same sampled update's frame and audio counters, rather than
adding unrelated peaks. These are encounter-specific emulator measurements;
loading frames and unimplemented later effects are outside the claim.
The field transition after combat still has a multiple-VBlank load.

`build/battle-profile-qt.json` and `build/battle-profile-video.json` retain
read-only vectors and counters for each frontend; `battle-profile.json` is
the latest run. The ARM regression cartridge passes38,676 assertions,
including Cyclone area damage/MP, item consumption, original growth,
Active/Wait/pause, KO, rewards-once, counter gauge/cursor preservation and a
killed counter that previously could hold the corpse queue forever. Seven
read-only animation checkpoints cover approach, windup, strike, hurt, return,
enemy strike and dissolve. The first-fight measurement includes its new
sprite effects; large helpers stay Thumb/noinline outside hot IWRAM code.

## Ocean Palace Lavos opening tech

Measured with `tools/checks/stage_pacing.py --checkpoint boss-lavos-ocean-palace
--frames 900` (880 updates). The VBlank interrupt (mixer and queued DMA) takes
100,000-140,000 cycles a frame during the tech, leaving the frame's own work
about 140,000-180,000. Three costs made its frames late:

- **BG3 blocks.** The tech shows thirteen blocks (keys `0x7700`-`0x770c`), each
  once, so each missed the block cache: a decode of 18,000-31,000 cycles and a
  conversion to screen words of about 30,000 from the cartridge.
- **Fades.** Three darkening fades (rows `0x10`-`0x18`, `0x20`-`0x4F`,
  `0x50`-`0x7F`, kind `0x16`) step every frame from frame 158, and
  `flush_palette` cost 31,600 cycles a frame: 96 `palette_effect_color` calls
  to build the curves (14,100), and a call per faded colour, because
  `-Os` did not inline the lookup.
- **Effect sprites.** The front effect pass and the actors take 35,000-75,000.

Changes, each lossless:

- `fx_bg_words_field`, an ARM copy of the conversion in `.fast_field`
  (16,000 cycles instead of 30,000). The stage frame keeps the cartridge copy.
- `fx_fade_curves` copies whole channels, `fx_fade_apply` uses its 8-bit curves,
  and `fx_fade_mapped` is always inlined: `flush_palette` 31,600 to 19,600.
  The curves equal `palette_effect_color` on every grey for all 256 kinds and
  factors (checked exhaustively).
- `battle_program_block` is resumable (`CtBlockCursor`). After a block is shown
  for the first time, `fx_bg_prefetch` decodes the next one in later frames,
  sized to `platform_lines_left()` (about two scanlines a row, 28 kept for the
  rest of the frame), stages it in the 1,536 bytes past the 13 cache slots, and
  converts it into a slot. When the block falls due it is a cache hit; if it
  falls due first, the rest is decoded then. A unit test checks every effect's
  blocks decode alike whole and one, two or three rows at a time.

Then the battle HUD and the effect start:

- **Tech name box.** `prepare_battle` redraws the HUD on every gauge or HP
  change, and redrew "Destruction Rains From the Heavens" each time: box and
  glyphs, 66,000 cycles. `hud_message_reuse` copies the line's three cleared
  64x32 columns from the page on screen when that page holds the same line in
  the same colours (`hud_message_pages`, cleared by `canvas_flip` whenever a
  page is drawn on). The check and the record are leaf calls, so a drawn line
  keeps `hud_message`'s stack depth.
- **Panel copies.** An unchanged panel was copied as 36 eight-word DMAs; it is
  now one copy per tile run, 8 for the panel.
- **Effect start.** The cleared BG3 map was converted from 256 empty entries
  in the cartridge (30,000 cycles); `fx_bg_clear` fills the first row and lets
  one DMA copy the map onto itself a row on (DMA reads each word just before
  writing it), 8,800 cycles. `fx_spread`, built in the first effect's frame
  (64,000 cycles), is a ROM constant (1 KiB moved from EWRAM to the cartridge).

The field bank is 8,016 bytes, inside the 8,208-byte window the stage bank
sets; total IWRAM is unchanged. EWRAM `.bss` is 976 bytes smaller (the table
out, 100 bytes for the two kept message lines in).

| Lavos fight, 880 updates | Before | After |
| --- | ---: | ---: |
| Late commits | 16 | 4 |
| Over budget | 11 | 2 |
| Lost VBlanks | 20 | 7 |
| Stack margin (bytes) | 328 | 348 |

The last step is in the mixer: the tech's two effect voices lap short loops
several times a slice, and now take one wrapping loop instead of a call and
a division per lap (see [audio](audio.md#short-loops-read-fast)); the
handler's peak on this fight fell from 91,853 to 80,456 mixing cycles.

The checkpoint replay's 106 captured frames are identical before and after.
That comparison also reacts to timing alone: dialogue typing writes into the
HUD page on screen, and some stage updates land mid-frame. Building the table
in `render_init` instead (64,000 cycles more at boot) changed two-pixel rows in
the Magus capture with identical drawing; per-frame hashes of that checkpoint
from the in-process core found it. The stack low-water mark likewise depends on
where the main loop is when VBlank arrives, since the VBlank handler and mixer
run in system mode on the same stack.

Every effect's first frame runs `battle_script_begin`, about 42,000 cycles:
clearing the script state (12,800, bound by EWRAM writes), loading the effect
program (10,800), finding the frame packet (6,000), the animation table
(5,600) and the track pointers (3,500). The packet is now found by bisecting
`ct_battle_fx_packets`, which the extractor writes sorted by (table, entry),
each once; and the program's two window pages, every line `FF 00 FF 00`, are
written a word at a time instead of cleared and then set byte by byte. The
Lavos effect's first frame went from 70,600 to 62,400 cycles of logic.

The late commits left: the tech name's first draw (frame 3), the effect's first
frame (frame 15, still about 12,000 cycles over beside the first block and
sheet step), one tech frame with a 126,000-cycle interrupt
(195), and a five-VBlank stall at the battle exit while the field reloads.
Which frames tip over shifts by a frame or two between builds, since each is
within a few thousand cycles of the budget.

### Effect blocks in resident IWRAM

With IWRAM freed elsewhere, the conversion of a new effect block to screen words
(`fx_bg_words`, 196 bytes) is now one resident ARM routine shared by the field and stage
frames. The field bank's own copy is gone (it shrank 208 bytes) and with it the
`FxBgWords` parameter; the stage frame now converts at the field's speed (about 16,000
cycles instead of 30,000 from the cartridge). `.iwram` grew 196 bytes; the window, which
the stage bank sets, did not. The checkpoint replay's 106 frames are identical with and
without it.

The block decode (`battle_program_block_rows`, 480 bytes as ARM) was also tried resident.
Together the two took the Magus fight from 288 late frames to 279 over 4,000 frames, but
with the decode in IWRAM the ARM unit cartridge stopped on an illegal instruction after
13,635 assertions (it ran to the end without it), so the decode stays in the cartridge.

Moving the window text (`window_glyph`, `window_rect`) as Thumb into IWRAM was measured
and not kept: 608 bytes for 9,000 cycles on the HUD's first redraw. That cost is mostly
VRAM and EWRAM traffic (the 2,048-word background copy, the glyphs' masked VRAM writes),
not instruction fetch.

### The Magus stage, measured alongside

The same builds on `--checkpoint boss-magus --frames 4000` (3,515-3,537
updates): 477 late before this work, 461 after; over budget 323 to 315. Of the
461, 214 are over by less than 10,000 cycles. Late stage frames against
on-time ones, medians: logic 39,700 / 27,000; render 132,000 / 100,200;
interrupt 104,700 / 95,300. Inside the render, `field_registers` (the spell
windows and the room's rows) is 34,200 / 6,700 and the rest is level:
actors 26,600 and their sizing and flames 19,500-21,400 on every frame. The
mixer there: voice mixing median 53,000 (six voices), echo and output 23,000,
sequencer ticks 16,000, of which `voice_update` is half (388 cycles a call,
25 calls a frame) and note parsing 2,000.

## Ocean Palace Lavos cutscene: ripple, beam and loss

After the fight the room (scene 467) plays the long cutscene: Magus against Lavos,
Zeal, and the beam from Lavos's mouth (FE quad `58F0 A8F0 8860 7860`, fixed colour
ramping to `$FF`) while Crono walks into it. The SNES holds that beam for as long as
the player stands; `events-ocean-palace-lavos.ctm` walks Crono up after the last line.
Measured with a scripted run of the `boss-lavos-ocean-palace` checkpoint (A every 24
frames, UP held 300 frames from video frame 5000, 7000 frames, in-process mGBA):

| Phase | Late updates before / after | Render median before / after |
| --- | ---: | ---: |
| Fight (0-420) | 0 / 0 | 57,600 / 57,600 |
| Fall and Magus (420-2600) | 3 / 5 | 66,800 / 51,600 |
| Magus against Lavos (2600-4100) | 163 / 196 | 81,300 / 71,200 |
| Beam and walk (4100-7000) | 1,059 / 1,199 (VBlanks lost 1,663 / 1,467) | 408,700 / 261,900 |

- **The ripple.** `field_raster_registers` rebuilt a raster of the waved layer's
  offset every frame, 27,700 cycles; with the beam's window sharing DMA0 the raster
  spans thirteen register words a line (BG offsets, the unused affine words, WIN0H),
  139,000 cycles. One waved layer whose lines stay inside the 208-line clamp repeats
  the 16-line table down the view, so it now goes to the HBlank interrupt's scroll wave
  (`platform_scroll_wave_publish`, as an effect's BG3 wave does), and DMA0 carries only
  the window: about 3,500 cycles of setup. Two waved layers, or a view past the clamp,
  keep the raster.
- **The beam's window.** `field_quad_build` and the crop to the GBA view took 37,000 and
  17,000 cycles a frame for a quad that does not move for thousands of frames. The
  cropped lines stay in their page while the eight vertex bytes are unchanged; every
  other writer of the iris pages clears the record.
- **OBJs in the beam.** The party's pieces inside the window are mixed with the wavy
  sub screen per pixel (`field_rgb_object_mix`). It now visits only the rows and tiles
  that meet the window's box and writes the other rows' 8bpp expansions only when a
  pixel changed; `field_obj_tint_part` decides inside/outside before converting.
  The GBA now blends those OBJs itself (water layer between floor and OBJs, the
  party's pieces semi-transparent, a window copy for pieces across the edge), with
  the per-pixel mix kept as the exact fallback; see "Lavos field colour-wave timing"
  in `color-tint.md` for the design, the checks and the update-driven measurements
  (10,158 video frames for 6,400 updates at the start, 6,403 now).
- **The mixer and palette effects.** From the fall on, the music's mixing is
  70,000-110,000 cycles an update (5,000 in the fight). It now runs ahead in the frame's
  spare time in the field as in battles, and the field's palette fades and event palette
  effects map colour runs in IWRAM; a PC-sampling profile found those took 35,000-60,000
  cycles an update during Magus's spells. One update of 6,400 is still late: the load
  into the cutscene, behind Lavos's white flash; see `color-tint.md`.

Accumulated totals (run-long counters) were used inside `field_rgb_object_mix`: a
per-frame snapshot is unreliable while an update spans several VBlanks, because the
emulator stops in the middle of the next update.

## Native time tunnel and event scheduling

The original procedural Mode7 map and rays run as two GBA affine BGs and
sixteen hardware OBJs. The second BG masks source-transparent holes before
OBJ blending. DMA0 streams nine words per scanline: both affine matrices and
reference points, followed by window edges. Audio retains DMA1/2 and bulk
copies retain DMA3. VBlank restarts the active raster even without a new frame;
the field and bitmap menu paths disable it and restore identity BG2.

Actual mGBA video at source counters 24 and 408 matches every RGB5 pixel of the
240x160 original crop at(8,32). See`gate-warp-design.md` for arithmetic,
provenance and the three supported warp entries; FF83 still needs independent
coverage of its unusual brightness lookup.

The per-actor event budget is now the original five handlers per visit.
The prototype's 32-handler cap advanced polling-loop counters too quickly,
triggering the canyon ambush during landing. Original bytes at C0/0BCA and
C0/5A93..5ABA establish the five-op limit. Map initializers and the synchronous
object0/function1 entry hook retain their separate original runner behavior.

## Native Epoch crash (FF26)

FF26 has its own frame bank (`.fast_epoch`, 7,440 bytes) and work bank
(`.work_epoch`, 1,544 bytes), both inside windows other banks already
set. A pass that catches up two updates shows the previous picture once
more instead of drawing, so the next pass fits one update and a picture
in its refresh. An ARM function cannot inline a Thumb one, so ARM loops
that call shared inline helpers (`sequence_div16x8`) pay an interworking
call each time; the Mode 7 matrix loop computes its quotients itself.
Measurements, the bank contents and the `-fipa-ra` interworking hazard are
in [native Epoch crash](native-epoch-crash.md).

## Bugs found along the way

`platform_fill32` pointed DMA at its own `value` parameter. The compiler is
free to drop that stack store, since C never reads it back, so fills copied a
stale word (`0x03000048`) instead. It now fills from a `volatile` local. This
also affected the music echo buffer clear.


## Shared battle work bank and cached effect calculations

The battle effects use a second, independent IWRAM window. Its 1,312-byte
battle image holds the ARM shape rasterizer and BG3 block decoder; the
508-byte alternate image holds the existing word-packet expander. Battle
entry loads the battle image during the intro. Effect entry points also
select it, so direct script tests and a resumed block decode work after a
scene packet evicts it. The selected image remains in place across the
field/stage renderer-bank changes. The first subsequent field word packet
restores the storage image. Neither window contains IRQ data or queued DMA
sources. The two windows therefore never force a logic-to-render copy on
every battle frame. This layout is in `gba.ld`; its loader is
`platform_work_bank` in `src/core/platform.c`.

The palette planner now keeps one 2,400-byte composed plan in EWRAM for
both battle renderers. An ordinary battle can apply brightness, overlapping
fades and fixed-colour tint in one palette walk, like the stage already did.
The plan is reused while its inputs stay the same. Its individual channel
curves are rebuilt only when their own factor/kind changes. Field fades and
scripted-loss palette ownership keep their previous paths. The existing
HUD-loaded state selects the battle plan; no new per-frame mode poll is
needed. Effect-frame centres are cached by immutable packet/frame rather
than rescanning their cells for every stage object and target. Projection,
actor movement, target sets and the effect script still update normally.

The shape row stride is always one or two, so its ceiling quotient uses an
exact shift instead of a library division. The tint fitter also factors
`sum(h[p] * (16 * curve[p] - EVB * p))` into two sums made once per channel.
All seventeen EVB trials retain the original signed division, rounding,
saturation, candidate order and tie breaks. An isolated ARM benchmark of
64 full-palette subtraction fits measures 25,826,460 cycles before and
22,438,364 after: 13.1% less work, about 52,939 cycles saved per fit. Its
output hash is identical. Sixteen exact fit vectors additionally cover empty
rows, sparse rows, all 240 colours and mean-offset ties.

The same-asset control and candidate cartridges are preserved in
`build/battle-opt-control/` and `build/battle-opt-after/`. The linked changes
are 23,294,600 to 23,295,212 cartridge bytes (+612), 250,384 to 252,944 EWRAM
bytes (+2,560), and 29,328 to 30,544 IWRAM bytes (+1,216). The frame window's
field image falls from 7,848 to 7,344 bytes and its stage image from 8,296 to
8,200. The allocated IWRAM margin is 176 bytes; the EWRAM margin is 9,200.
The extra EWRAM is reusable calculations, not copies of scene graphics.

`tools/checks/battle_speed_profile.py` measures one action through the existing
command-selection hook. `--prepare` is explicitly a development setup:
it learns techs and supplies MP on the sheets before the battle. It does
not replace combat execution. The fixed-input controller replays remain
separate functional and pacing checks. Each of these six action pairs has
identical duration, script state, track cursors, unit feet and hardware
palette hashes on every sampled native update:

| Action fixture | Updates | Late commits, control | Late commits, candidate |
| --- | ---: | ---: | ---: |
| Crono tech 08, Magus stage | 613 | 260 | 226 |
| Fire Whirl, Magus stage | 439 | 219 | 222 |
| Delta Storm, Magus stage | 891 | 488 | 480 |
| Flare, two Golem targets | 597 | 1 | 1 |
| Crono tech 08, Dragon Tank parts | 628 | 1 | 0 |
| Delta Force, Lavos shell | 727 | 1 | 1 |

The completed action pairs save 2,006,791 / 342,983 / 999,847 / 2,338,186 /
574,764 / 3,480,111 net main-thread cycles respectively. Audio IRQ phase
still changes which already-heavy stage frames miss a VBlank: Fire Whirl
saves main-thread cycles but gains three late commits. These results do not
establish zero new late frames for every tech or every encounter.

The Blue Imp replay keeps 3,000 of 3,000 commits on time, with 803 action
updates, in both builds. Bedroom, Fair, 600 AD overworld and Guardia Forest
keep zero late frames over another 2,400 commits; their median net cycle
changes are +2, +7, -4 and -2 respectively. The fixed-video-input Magus run
falls from 450 to 436 late commits over 4,000 video frames. Dragon Tank
stays at four and Ocean Palace Lavos at one; Golem Sisters changes from eight
to nine. No selected work or renderer bank is damaged in the action checks.
The measured Magus stack margin is 212 bytes, against 188 in the control.

Both complete checkpoint replays pass 663 checks. All 106 captured images
match after delaying the candidate's Magus selection by three VBlanks in
the developer menu, aligning the original VBlank-derived curtain seed.
Without that alignment the Magus curtain edge and Lavos Spawn capture differ;
no game state or drawing is patched for the comparison.

### Further speed work

- The remaining stage misses are dominated by effect windows/projection and
  the mixer sharing the frame. Fire Whirl's main-thread saving alone does
  not pay for its changed IRQ phase. Measure windowed/action phases with
  the audio budget included before placing another function in fast RAM.
- The frame window and work window have only 176 allocated IWRAM bytes left.
  More hot code needs an ownership split or space released from an existing
  image; increasing the allocation would consume the stack reserve. The
  first-frame effect-sheet conversion remains a useful candidate once that
  space exists. It was sized but not retained in the work bank.
- Palette-curve changes still rebuild span cuts and composed tables. A dirty
  mask per composition could reuse tables unaffected by the changed curve.
  The fit's 51 signed mean divisions and candidate-error walks also remain;
  a reciprocal replacement needs exhaustive signed-rounding/tie coverage.
- Effect-cell residency and OAM construction/sorting still scale with target
  and object count. Measure their worst populated frames and cache only
  immutable frame descriptions; positions, palette effects, target validity
  and draw ordering must remain live.
- The work bank adds a one-time load at battle entry and when the first
  later scene packet needs the storage expander. It deliberately leaves
  steady field frames alone. Scene-entry profiling should distinguish these
  cold reloads from warm packet decoding before further banking changes.

A measured residence load is 161,943 to 162,943 cycles on first entry and
161,960 to 162,938 after switching from a battle back to the residence.
The next warm market entry is 167,779 to 167,853. The cold 978-1,000-cycle
increase buys the independent battle kernel without slowing steady field
frames; it is retained rather than moving an unconditional reload onto every
battle-exit frame. The vectors are in `build/battle-opt-scene-entry.json`.

The standard ARM unit cartridge passes 494,346 assertions with zero failed
suites, including bank eviction/restoration and the exact tint-fit vectors.
The final playable cartridge passes the standard checkpoint command's 663
checks. Repository-wide `python -m ruff check` passes.

The timing JSON, action traces, fit benchmark, stack checks and checkpoint
captures are under the two comparison directories and
`build/battle-opt-tint-benchmark.json`.


### Exact battle windows, tint spans and action ownership

The Fire Whirl regression above is resolved. The follow-up uses actual display
commits as its acceptance gate: an aggregate saving cannot hide an update that
was previously on time becoming late. `tools/checks/battle_speed_compare.py` checks
both new misses and worsened gaps, as well as the action, script, feet, tracks,
hardware palette, visible OAM and raster state. All 5,275 action updates in the
eight paired fixtures pass that gate.

The paired control already contains the native scene index, packed immutable
sprite extents, the combined stage projection/size calculation, corrected stage
cache invalidation, and the common audio prefill timing. Both lanes use those
same assets and rules. The additional shared battle changes measure:

| Action fixture | Updates | Late commits, control | Late commits, final |
| --- | ---: | ---: | ---: |
| Fire Whirl, Magus stage | 439 | 169 | 15 |
| Luminaire, Magus stage | 613 | 137 | 3 |
| Delta Storm, Magus stage | 891 | 444 | 1 |
| Flare, two Golem targets | 597 | 1 | 1 |
| Delta Force, Lavos shell | 727 | 0 | 0 |
| Luminaire, Dragon Tank parts | 628 | 0 | 0 |
| Luminaire, Sun and its flames | 627 | 6 | 4 |
| Delta Force, Lavos core parts | 753 | 0 | 0 |

Together these actions save 74,377,023 net main-thread cycles. Their script
lengths and per-update output remain identical. The smallest painted stack
margin is 340 bytes, and both overlay images remain intact throughout.

The effect runner now fetches lengths, window-handler flags and point-operand
flags from one opcode table. Ordinary colour/control operations skip the
window/model decoder. Model operations read only their declared operands.
Stage points are mapped once at the first executed operation that consumes
them, retaining shared in-place clamps between slots. Roles and target lists
are fixed when an action begins, so animation ownership uses a cached mask;
positions and target validity still update normally.

Both battle renderers share cached composed channel curves and palette span
layouts. Changing a curve invalidates every table that uses it, including
currently dormant slots. A changed layout is invalidated before rebuilding,
so a table-budget fallback cannot reuse partially overwritten slots. Immutable
actor art also shares lazily calculated opacity rows across overlapping
pieces. Live dissolve masks retain the uncached path.

The stage projection cache has 32 entries and survives frames where its
camera, hover and boss placement are unchanged. Field map-query helpers live
in the field bank; the released resident space and smaller stage image fund
the battle work-bank projection lookup, triangle walks and paired Thumb
rotation routines. Their callers select the work bank before entering it.
The renderer bank is still chosen before drawing, and field frames do not
unconditionally reload a battle or storage bank.

The arithmetic changes preserve the original integer rounding, carry and
wraparound. CE:EA7E half-plane spans are generated from CE:F28E and read directly
from ROM, two rows per word. Corrected reciprocals replace byte edge divisions.
The rotation multiply uses a signed product with a truncation-to-zero bias,
verified on ARM for all 65,536 byte inputs. The tint fitter visits each distinct
clamped solid candidate once and reuses one corrected reciprocal per channel.
All 14,344,560 allowed magnitude/population pairs match exact division. The ARM
64-fit benchmark falls from 22,438,364 to 14,143,470 cycles (37.0% less), with
unchanged hash 2577297891.

A separate native palette comparison checks 2,048 transitions and every channel
lookup at all 512 palette positions. It also forces a three-table budget and
A/B/A fallback transitions while preserving the optimized cache state between
trials. All 100,663,296 lookups match the original planner. Removing layout
invalidation makes the negative control fail.

The final cartridge is 20,569,956 bytes, SHA-256
`8a5ae9d07cacbe1e41d468c3b04ae36d9047e19da206e0078c95ff701f43f410`.
The same-asset control is 20,453,212 bytes: the increase is 116,744 bytes,
including 114,688 bytes of half-plane spans and 1,024 bytes of reciprocals.
These tables stay directly readable; no frame decompresses them. EWRAM grows
from 252,948 to 258,140 bytes, leaving 4,004 bytes. IWRAM remains 30,464 bytes,
leaving 256 allocated bytes below the unchanged stack reserve. Its maximum is
20,864 resident bytes plus 7,760 renderer-bank bytes and 1,840 work-bank bytes.
The storage image remains 508 bytes; the field image is 7,608 bytes.

All four 600-update field fixtures and the 3,000-update Blue Imp replay keep
zero late commits. The independent 4,000-refresh Magus route falls from 420 to
84 misses, and the 5,000-refresh input pattern falls from 441 to 50. Dragon
Tank and Blue Imps remain on time. Golem Sisters falls from 13 to eight misses,
all after combat; its recovered target bracket is unchanged and on time.
Eight cutscene traces retain exact pixels, refresh timing and audio state
across 44,221 sampled refreshes; attract playback also remains exact and on time.
Scene-entry measurements save up to 11,978 cycles. The 17-cycle increase on the
ice-age overworld is retained as a measured cold-entry variation with no pacing
change; it is not moved onto steady field frames.

The full standard ARM unit cartridge passes 887,538 assertions with zero failed
suites. Both phase-matched checkpoint routes pass 663 checks and all 106 images
are identical. Magus waits in the developer menu until its original VBlank seed
matches; Lavos Spawn is captured at intro update eight after its opening flash.
Neither comparison changes game state or pixels. Repository-wide Ruff and the
speed-gate, window-table and reciprocal tests pass.

Evidence is in `build/battle-speed-v5/`, including `final-summary.json`, the
paired `work/build/baseline/` and `work/build/final/` action traces, and the
palette fallback checks. `build/stage-speed-release/` contains the independent
route, cutscene, load and phase-matched image comparisons. The standard native
unit report is `build/stage-speed-v5-verify/standard-unit-report.json`.

### Shared-layer tech effects and prepared stage windows

The next measured image is `b17c72f873c2bc79cdcdda667ff9190e6aba6a1357afd8e478d49cf44b79786c`.
Its paired control, `95db3878cb68db63cdbaeeec4028bd0a428d0f312c3683b4bdc30b633d0f5a35`,
already includes the optimized echo, first-voice mixer and eight-line audio
prefill. The comparison isolates the additional renderer changes. The 18
normal command fixtures cover 11,535 native action updates on both renderers,
including double and triple techs, multiple targets, four occupied BG layers,
and simultaneous background/tint layer borrowing.

| Action and encounter | Slow updates before → after | Lost refreshes before → after |
| --- | ---: | ---: |
| Fire Whirl, Magus | 4 → 0 | 4 → 0 |
| Luminaire, Magus | 1 → 0 | 1 → 0 |
| Delta Storm, Magus | 1 → 1 | 1 → 1 |
| Fire Whirl, Mother Brain | 128 → 102 | 129 → 103 |
| Fire Whirl, Guardian | 2 → 3 | 3 → 3 |
| Luminaire, Son of the Sun | 2 → 2 | 4 → 2 |
| Flare, Golem Sisters | 1 → 1 | 2 → 1 |
| Delta Force, Guardian | 1 → 1 | 3 → 2 |
| Delta Force, final Queen Zeal | 1 → 1 | 2 → 1 |
| Antipode, Guardian or Golem Sisters, each | 1 → 1 | 2 → 1 |
| Double Bomb, Golem Sisters | 1 → 1 | 2 → 1 |
| Delta Storm, Ozzie | 2 → 2 | 3 → 2 |
| Delta Storm, Dalton | 1 → 1 | 2 → 1 |
| Frog Flare, Yakra | 3 → 3 | 11 → 9 |
| Luminaire, Dragon Tank | 0 → 0 | 0 → 0 |
| Delta Force, Lavos shell or core, each | 0 → 0 | 0 → 0 |
| **All 18 fixtures** | **150 → 120** | **171 → 128** |

The combined saving is 5,699,731 foreground cycles. The acceptance policy for
this pass permits relocated slow updates when the net result improves; it
retains every new miss in the report. Guardian's Fire Whirl has three single
refresh losses instead of two stalls losing three refreshes in total. Mother
Brain fixes 42 formerly late updates and introduces 16, for a net reduction of
26. Script execution, action duration, feet, tracks, hardware palette, visible
OAM and window/affine register streams match at every compared action update.
The optional raw pixel fingerprints also expose timing-dependent scanlines in
Magus's existing mid-frame torch/candlestand uploads: sampled differences are
in those animated tiles while the committed rendering state matches. They are
recorded separately in `final-summary.json`, not counted as identical frames.
The phase-matched checkpoint comparison retains 106 identical captures and
663 passing checks on each lane.

The stage prepares its inactive wide raster pages only after four stable
camera frames, after mandatory drawing and OAM construction, and with at least
48 scanlines left. A first windowed spell can then use an existing camera page
instead of copying 160 rows on each of its first two busy frames. This removes
all four remaining Fire Whirl misses and Luminaire's one miss in these action
fixtures. It runs within the already selected stage bank and introduces no
bank switch or work on field, menu or recorded-sequence frames. Every page
remains separate from the one currently being scanned out.

Layer selection scans the field rings once when needed in a frame, reuses its
20 host/receiver overlap counts, and uses the existing fixed-cost word bit
counter. The helper move alone produces a byte-identical cartridge. Composite
tiles read and flip complete 4bpp rows instead of calling the pixel reader up
to 128 times per tile. Paired halfword arithmetic converts each effect map
entry into its two top/bottom words without changing carry, flips, palette
selection or eight-bit tile wrap. First-use foreground peaks fall from 661,738
to 477,418 cycles for Guardian's Delta Force, from 624,313 to 442,719 for
Luminaire on Son of the Sun, and from 1,237,120 to 959,594 for Frog Flare.

Field windows reuse only rows whose four source edges and conversion parameters
are unchanged. The stage retains its separate true-edge path and invalidates
that cache before sharing either output page. Palette tables record identity
only when their curves are rebuilt; identity spans use aligned copies with
explicit odd endpoints. Whole-palette CPU copies remain selected on lighter
maps and outside the battle HUD, while four-layer battles can use DMA. The
larger stage projection cache uses generation stamps for camera changes and
invalidates only the old/new boss coordinates when the boss moves.

The image adds 1,032 ROM bytes, 3,048 EWRAM bytes and 32 IWRAM bytes against its
current-source audio control. It uses 20,571,644 ROM bytes, 261,188 EWRAM bytes
and 30,672 IWRAM bytes: 956 EWRAM bytes and 48 IWRAM bytes remain under the
linker's limits. The 1,536-byte application stack reserve is unchanged. The
lowest action-fixture stack margin is 104 bytes and both overlay banks remain
intact. Native ARM checks cover every 16-bit map entry at four palette banks,
all tested tile flip/nibble positions, overlap counts, DMA span endpoints,
window row reuse and projection-cache generation wrap. The palette comparison
retains all 100,663,296 channel lookups and checks the identity flags, including
the forced three-table fallback.

The final standard playable image has the same measured hash. The full standard
ARM unit cartridge passes 887,538 assertions with no failed suites, and the
stock checkpoint command passes 663 checks. The native helper cartridge passes
1,884,424 checks, including stage-to-field window-cache invalidation. The
4,000-refresh general Magus replay improves from 71 to 65 late updates; the
5,000-refresh, period-37 pattern improves from 37 to 34. Dragon Tank and Blue
Imps remain at zero, and Golem Sisters remains at zero during combat with the
same eight lost refreshes after defeat. Both banks remain intact in all runs.
Four 600-refresh field traces remain at zero misses; their median foreground
cost changes range from -3 to +10 cycles. The eight scene-entry samples range
from 25 cycles faster to 55 slower. These small cold-entry variations are
retained with unchanged entry/field pacing; there is no new scene-data
expansion or per-scene prepared asset. Attract retains zero misses and all
9,160 displayed positions match. `release-verification.json` records the
standard cartridge, unit result and paired measurements.

Evidence is in `build/battle-speed-v6/`: `final-summary.json`, native check
reports, palette comparison, paired action JSON, and phase-matched checkpoint
captures. Ring Fire is not part of the passing matrix: the existing normal
command fixture reaches `BATTLE_UNSUPPORTED` in both control encounters tried.
It is a separate implementation/accuracy issue, not a pacing result.

### Tech pacing after the Lavos field colour correction

The 18 battle command fixtures cover the same 11,535 action updates in both
cartridges. Script state, action duration, actor positions, palette, OAM, raster
data and sampled framebuffers match throughout. Both builds stall in 10 fixtures
and miss a deadline on 123 updates. The two Frog Flare holds at Yakra each
shorten from four refreshes to three, for 125 missed refreshes across the whole
matrix down from 127.

Borrowed background tiles reuse exact and nearest palette matches while building
a merged map. Matches use the original first palette index on a tie. The row
masks clear only pairs queried during the merge. The cache occupies 8,256 bytes
of existing menu scratch past the queued map and raster pages, with no increase
in linked EWRAM or IWRAM usage. Compared with the field-wave optimization alone,
the palette change adds 448 cartridge bytes. Frog Flare's two foreground peaks
fall from 738,287 and 730,750 cycles to 587,208 and 578,622 cycles. Across the
other fixtures, the largest foreground increase is 7,267
cycles over 449 Fire Whirl updates at Guardian. No measured action gained a late
update or a longer hold.

Delta Force at Guardian and final Queen Zeal account for 106 of the remaining
123 late updates. In the sustained late window, mixer IRQs frequently occupy
roughly 100,000 to 115,000 cycles next to foreground battle work in the same
refresh. A one-scanline audio prefill trial saves five refreshes in Guardian's
Delta Force, introduces late commits at four other updates in the same action
and changes two sampled frames at Queen Zeal. The playable cartridge keeps the
eight-scanline threshold.

In three 4,000-refresh live battle replays, Magus records 88 late commits,
Ocean Palace Lavos 189, and Dragon Tank zero in both builds. All audio DMA
deadlines are met and both loaded overlays match their cartridge images.
The 19 scripted audio comparisons match all 6,791,680 DMA channel samples,
16,634,344 rendered stereo frames and measured IRQ cycle summaries.

Evidence is in `build/tint-speed-current/tech-comparison.json` with the paired
per-update traces in `baseline/actions/` and `loan-lazy/actions/`. The 663-check
checkpoint replay matched all 106 capture files.

### Delta Force scroll interrupt

Delta Force at Guardian and final Queen Zeal runs a 90-update BG3 scroll
wave. During this sequence DMA0 supplies the window, DMA1 and DMA2 supply
audio, and the CPU writes the horizontal scroll in HBlank. The scroll-only
interrupt now has a separate VCount arming step. Its HBlank path takes the
phase from VCOUNT and reads a packed descriptor for the scroll base, start
index and mask. The wave table at SNES CE:F48E matches all 256 bytes in the
cartridge. The scroll for line zero and the active palette-plus-scroll
handler retain their existing setup.

| Delta Force fixture | Action updates | Late before | Late after |
| --- | ---: | ---: | ---: |
| Guardian | 715 | 65 | 23 |
| Final Queen Zeal | 727 | 41 | 11 |
| All 18 fixtures | 11,535 | 123 | 51 |

The combined foreground saving for Guardian and Queen Zeal is 3,635,707
cycles. The first wave update still misses in both encounters, spending
275,485 and 312,265 foreground cycles respectively before the VBlank mix.
The new handler adds eight EWRAM bytes and 160 cartridge bytes, with the
same IWRAM use. Audio prefill reports zero missed DMA deadlines in both
fixtures. The DMA3 scroll trial gives four and two late updates but
adds one late update each in Fire Whirl at Magus and Luminaire at Son of
the Sun. It also changes one checkpoint capture and remains a separate
build.

Across the full matrix, script, action timing in game updates, committed
palette, OAM and window signatures match, with no newly late or longer
commits. Eight raw framebuffer samples differ, including six at Queen
Zeal. At those six, the old handler's wave index at VCOUNT 160 is two
steps behind the scanline. Both the VCOUNT and DMA3 implementations
produce the same replacement pixels. All 106 checkpoint captures match.
The paired trace is in `build/tint-speed-current/delta-comparison.json`.

The 19 audio scripts match all 6,791,680 mixer DMA channel samples.
Emulator PCM hashes differ. A transition trace finds identical bytes in
both hardware FIFOs with no underruns and a constant 80-cycle timer
phase shift.

The Ocean Palace colour-wave route retains identical palette, OAM, VRAM
and raster data across 6,424 matched updates. Its wave-render median
falls from 473,250 to 437,063 cycles and it holds 407 fewer extra
refreshes. Seventy-seven raw framebuffer samples differ on that route.
The 4,000-refresh battle replays preserve late-update counts for Magus
and Dragon Tank and improve Ocean Palace Lavos from 189 to 125. They
meet every audio DMA deadline and both code overlays remain intact.

### Battle window and lighting accuracy

Restoring the BG3 effect and combatant staging adds 736 cartridge bytes,
24 resident IWRAM bytes and 72 EWRAM bytes relative to the scroll-only
build. The corrected Fire Whirl at Guardian completes 449 updates with
zero lost refreshes. The restored full Delta Force window costs more to
render than the earlier fragment.

| Fixture | Before scroll change | Scroll only | With accuracy fixes |
| --- | ---: | ---: | ---: |
| Delta Force at Guardian | 65 | 23 | 31 |
| Delta Force at final Queen Zeal | 41 | 11 | 30 |
| Luminaire at Son of the Sun | 3 | 3 | 6 |
| All 18 fixtures | 123 | 51 | 81 |

The entries count updates that miss a refresh. Each fixture retains its
original action duration in game updates. The full checkpoint replay
passes 663 checks and all 106 screenshots are byte-identical. The
per-update timings and Guardian and Queen Zeal battle captures are under
`build/tint-speed-current/global-visual/`.

### Battle scroll periods in HBlank

The wave decoder expands the signed offsets from CE:F48E in one pass.
When there is no palette raster, the platform reuses a palette page
for one period of scroll-register values. DMA0 still streams the window
and DMA3 remains available for VRAM copies. The IWRAM leaf selects the
entry using VCOUNT and the period mask. The IRQ can return directly
from the leaf when no VBlank or serial interrupt is pending. The shared
palette and wave handler remains available, including when palette DMA
occupies the scratch page and the wave needs the actual scanline.
Removing the redundant visibility check in the actor draw gives the
leaf room in IWRAM.

The linked cartridge grows by 64 bytes and uses eight more EWRAM bytes.
Resident IWRAM use stays at 21,088 bytes.

| Fixture | Corrected visuals, prior IRQ | Scroll period |
| --- | ---: | ---: |
| Delta Force at Guardian | 31 | 17 |
| Delta Force at final Queen Zeal | 30 | 2 |
| Luminaire at Son of the Sun | 6 | 5 |
| All 18 fixtures | 81 | 38 |

The entries count late updates. Lost refreshes fall from 83 to 40 across
the matrix. Guardian and Queen Zeal save 2,480,525 foreground cycles in
total. Luminaire gains one late update and recovers two. The other
fifteen fixtures keep every update's prior refresh gap. Both IWRAM
banks remain intact.

Across 11,535 action updates, script state, feet, tracked instructions,
palettes, and committed render signatures match. All 28,800 tested
scanline values match the active waves. Fourteen music and transition
cases match all 3,744,384 mixer DMA channel samples. There are 163
different raw framebuffer samples. The captured Delta Force panels
differ only on individual scanlines. Fire Whirl at Guardian keeps its
corrected lighting and overlap. All 106 checkpoint PNGs are
byte-identical. Timing traces are under
`build/tint-speed-current/wave-period-preserve/` and its baseline
`wave-visual-script/`.

The Ocean Palace field route matches the committed palette, OAM, VRAM,
and raster state across 6,424 updates. Its wave-render median falls
from 436,885 to 413,453 cycles, and the route holds 270 fewer extra
refreshes. Raw framebuffer samples differ on 73 updates.

In 4,000-refresh battle replays, Ocean Palace Lavos drops from 125 late
updates to 57. Magus stays at 87 and Dragon Tank at zero. There are no
audio DMA deadline misses or damaged code overlays in these runs.

A separate DMA3 trial reaches four and two late updates at Guardian and
Queen Zeal, respectively. It changes 28 pixels in the Magus checkpoint
capture, so the released cartridge uses the IWRAM scroll IRQ.

### First BG3 block and layer preparation

After an effect sheet finishes uploading, the decoder can stage block
zero in the existing BG3 cache before the first map request. The
program still chooses the block and quadrant at display time. Sheet
effects can also fill the layer occupancy cache while the viewport
has spare scanlines. A VCount interrupt now prepares the shared
palette-and-scroll handler once per refresh.

| Fixture | Doorway-fixed baseline | With preparation |
| --- | ---: | ---: |
| Delta Force at Guardian | 17 | 17 |
| Delta Force at final Queen Zeal | 2 | 0 |
| Delta Storm at Magus | 13 | 1 |
| Luminaire at Son of the Sun | 6 | 1 |
| All 18 fixtures | 51 | 32 |

Guardian's first wave update saves 45,000 foreground cycles. One later
Guardian update misses in place of another. The other fourteen
fixtures have identical refresh gaps. The Rainbow Storm fixture
replays all 92 updates with combined palette and scroll without a
missed refresh, down from two in the baseline. Its audio DMA deadlines
are met.

The 11,535 updates match script state, feet, tracked instructions,
palettes and committed render signatures. Raw framebuffer samples
differ on 63 updates. All 106 checkpoint PNGs match. Across fourteen
music and transition cases, output matches all 3,744,384 mixer DMA
samples. The cartridge grows by 96 bytes and uses the existing caches
without growing IWRAM or EWRAM. Evidence is in `build/tint-speed-current/wave-first-warm/`
and `build/tint-speed-current/wave-shake-control/`.

The DMA3 trial with this preparation reaches three late updates at
Guardian and zero at Queen Zeal. The Magus checkpoint changes by 37
pixels, so that trial remains separate.

### DMA scroll for effects with a window

When DMA0 writes a one-word window raster and there is no palette
raster, DMA3 can write the effect's horizontal scroll. The source uses
the same periodic wave values as the scroll IRQ. The VCount interrupt
releases DMA3 after the last visible line receives its value. Field
and combined palette rasters keep their established interrupt paths.
Immediate copies use CPU transfers while DMA3 owns the scroll.
The cartridge grows by 224 bytes and EWRAM by 8 bytes. The IWRAM
and overlay section sizes are unchanged.

The 32-byte fixed-colour bitset is generated from the original
D1:6240 scripts. It matches the former runtime walk for all 255
effects, and replaces that walk at effect startup. Audio preparation
can start with four scanlines remaining before VBlank. The Magus
stage's speculative BG3 decode leaves eight extra scanlines for the
rest of the frame, and its wide-raster prefetch gate runs as ARM code.

| Fixture | Previous late updates | Late updates with the DMA scroll |
| --- | ---: | ---: |
| Delta Force at Guardian | 17 | 0 |
| Delta Force at final Queen Zeal | 0 | 0 |
| Delta Storm at Magus | 1 | 1 |
| Fire Whirl at Magus | 7 | 3 |
| All 18 fixtures | 32 | 11 |

Guardian commits all 715 action updates and Queen Zeal all 727.
Guardian peak IRQ cost drops from 113,388 to 92,583 cycles and
peak foreground cost from 283,849 to 268,959 cycles. The full sweep
drops from 34 to 13 missed refreshes. Fire Whirl at Magus has one
gap at a different update. No other case has a new
gap locations. All 11,535 action updates retain their script state,
feet, tracked instructions, palettes and committed render signatures.
At the sampled Delta Force wave differences, the captured tile,
window and scroll inputs predict the DMA image on the affected BG3
pixels. The interrupt build displays a neighbouring scanline's
scroll value there. Rainbow Storm commits all 92 shared palette and
scroll updates on time. All fourteen audio and transition captures
have matching output hashes.

The checkpoint replay passes 663 checks. Of 106 captured images,
105 match pixel for pixel. The remaining image captures Magus's entry
curtain. The two replays reach the capture on different VBlanks,
and the curtain's existing VBlank-derived seed changes the window's
edge. In each of four traced frames, VRAM, OAM and palettes are
byte-identical, and every changed pixel lies between the two
curtain edges. Evidence is in
`build/tint-speed-current/guardian-stage-opt-stage_wide_prefetch/`
and `build/tint-speed-current/wave-first-warm/`.

### Magus battle HUD and window rows

The stage HUD draws glyphs in its ARM overlay. Each glyph calculates
the canvas column once and uses the same 4bpp masks and ink as the
field HUD. The stage window converter writes zero immediately when
both spans are empty. Geyser keeps the last full cylinder at each
radius in the existing window pages and fills its constant spans in
one transfer. Changes to the projection and writes by other effects
invalidate the relevant pages. The cartridge grows by 1,208 bytes and
EWRAM by 16 bytes. Resident IWRAM is unchanged.

The stage applies the combatant front flag from CF/E83A before sprite
overlap is resolved. It retains its own background priorities. In 41
sampled Fire Whirl updates with Crono flagged in front, the earlier
stage placed at least one of his pieces behind a Magus piece on 18
updates. Every sampled piece is ahead of Magus in the corrected draw
order. Both the script and combatant positions match the prior build.

| Fixture | Previous late updates | Late updates after the changes |
| --- | ---: | ---: |
| Fire Whirl at Magus, 439 updates | 3 | 0 |
| Delta Storm at Magus, 891 updates | 1 | 0 |
| Delta Force at Guardian, 715 updates | 0 | 0 |
| Delta Force at final Queen Zeal, 727 updates | 0 | 0 |
| All 18 fixtures | 11 | 7 |

Delta Storm startup rendering drops from 190,207 to 172,282 cycles.
The three previously late Fire Whirl updates each save 22,600 to
25,900 render cycles. The 3,000-frame forced Geyser replay has six
late updates, down from 13 in the matching control probe. A separate
validation compares all cylinder window words against the original
formula across 1,220 draws, including 725 cache hits, with zero
mismatches. All 106 checkpoint captures match the previous cartridge
pixel for pixel. Measurements are in
`build/tint-speed-current/magus-next-release/`.

### Field battle HUD status rows

When a field battle redraws a status panel, a matching HP or MP line
can come from the last displayed page even if the other line changed.
Reuse requires two status panels with the same window colour and
selection rim. It copies only the glyph and shadow rows, leaving the
gauge and the other metric available to redraw.

Delta Force at Lavos and the Core and Fire Whirl at Mother Brain each
go from one late update to zero. The 18-fixture total drops from seven
to four late updates and from nine to six missed refreshes. The
remaining late updates are one each for Delta Storm at Ozzie and
Luminaire at Son of Sun, and two for Frog Flare at Yakra. Both Magus
techs, Guardian and Queen Zeal stay at zero. All 106 checkpoint PNGs
and all fourteen audio and transition output hashes still match.
The cartridge grows by 352 bytes with unchanged IWRAM and EWRAM
section sizes. Evidence is in
`build/tint-speed-current/magus-field-metrics/`.

### Tint merge preparation and tech startup

Loans are now prepared for every effect, not only Frog Flare: see
[Loans prepared ahead](color-tint.md#loans-prepared-ahead). The first
version covered the tint receiver during Frog Flare's earlier BG3
phase, when that BG3 host is already hidden and the tint tile range
is free. Preparation uses the existing battle scratch and builds
one or more rows per available frame. The normal merge checks the
receiver, visible ring bounds, map revision, animation uploads and
tile range before it can take the prepared page. A loan that only
moves its receiver to a different screen can upload the existing
map and preserve its composite tiles. The two Yakra updates now
take 92,549 and 94,125 render cycles, down from 541,219 and 544,616.

The startup path fills the script and window state with the existing
DMA copy machinery. A busy frame can defer the hidden BG3 clear and
sheet upload within the original animation lead. Status copies keep
the outer two pixels of a changed selection rim, and audio prefill
can start with three scanlines remaining. No battle script waits,
sprite priorities or command cutoffs changed.

| Fixture | Previous late updates | Current late updates |
| --- | ---: | ---: |
| Frog Flare at Yakra | 2 | 0 |
| Delta Storm at Ozzie | 1 | 0 |
| Luminaire at Son of Sun | 1 | 0 |
| All 18 fixtures, 11,535 updates | 4 | 0 |

All 106 checkpoint images and fourteen audio output hashes match.
Action script, feet, object and register signatures match across
the matrix. Two pixels at one Magus torch flicker boundary advance
a capture earlier in the baseline. The captures read the same
VRAM, OAM and palette bytes there. The cartridge grows by 1,384
bytes, with no growth in the EWRAM or IWRAM allocations. Evidence
is in `build/tint-speed-current/four-verified-source/`.

Delaying the command by 1, 3, and 7 ready updates in seven fixtures did not
introduce a late update. The delayed baseline already misses updates on
Delta Storm and Fire Whirl at Magus and on Delta Force at Guardian. The
seven-update delay also retains one late Luminaire update at Son of Sun.

### Long Magus and delayed Delta Force

Compact the circle row walks before clipping and carry the 216 rows of a
window in four-row groups. True-edge recovery only checks the edge of the
SNES viewport that the stage camera crosses. It bounds the search to rows
that can reach that edge using the ROM-derived half-width table, then checks
the original clamped bytes before replacing a span. The range matches all
195,072 radius, shape and threshold combinations. The stage copies nine
raster words together.
OBJ mask searches skip frames and pieces whose earlier priority range cannot
cover them, and cached OBJ palette revisions bypass recolouring. The command
menu uses one eligibility pass for both combo tabs and the Combo command.

| Replay | Late updates before | Late updates after |
| --- | ---: | ---: |
| Magus, 4,000 refreshes, period 24 | 81 | 11 |
| Magus, 5,000 refreshes, period 37 | 30 | 14 |
| Guardian, Delta Force after seven ready updates | 7 | 6 |
| Standard command matrix, 11,535 action updates | 0 | 0 |

The delayed matrix checks seven actions at 1, 3 and 7 ready updates.
No case gains a stall. The standard matrix matches action state, feet,
script cursors, palette and committed raster and OAM signatures. Eight
raw snapshots differ on torch scanlines in the two Magus visuals. The
paired samples have identical VRAM, OAM and palette bytes. The matched
Delta Storm triangle frame is pixel-identical to the previous GBA build,
and the six effect palette entries still match the SNES. The cartridge
grows by 824 bytes. The largest frame bank grows by eight bytes while its
following work area shrinks by eight, so the RAM footprint stays fixed.
Evidence is in `build/tint-speed-current/live-final/`.

### Viewport edge and repeated window rows

CD/31FE half-widths can be indexed directly by signed distance from the
shape's centre after bounding the row walk. The Magus stage only needs to
recover clipped spans that reach a SNES edge and stop before the
corresponding GBA viewport edge. A span that reaches both already renders
to the pinned edge. The row-index check covers 143,196 ROM-derived rows.
The endpoint check covers 4,177,920 clipping cases.

In field battles, consecutive rows with the same four window bytes
reuse the previous conversion within that frame. The offsets and mode
are constant within the scan. This replaces the larger cache keyed by
rows from the previous frame. The stage retains per-row recovery
because equal clamped bytes can represent different true edges there.

| Replay | Late updates before | Late updates after |
| --- | ---: | ---: |
| Magus, 4,000 refreshes, period 24 | 11 | 0 |
| Magus, 5,000 refreshes, period 37 | 14 | 0 |
| Guardian, Delta Force after seven ready updates | 6 | 0 |
| Standard command matrix, 11,535 action updates | 0 | 0 |

Across the 34 windowed effect 57 updates at Magus, peak rendering falls
from 201,131 to 132,117 cycles. Across the 15 Guardian samples around
the missed interval, median rendering falls from 122,165 to 114,111 cycles.

The standard matrix matches the scripts, feet, palettes, and committed
raster and OAM signatures. One raw Delta Storm capture differs by eight
torch pixels with identical VRAM, palette and OAM contents. The matched
lavender triangle frame is pixel-identical and all six effect palette
entries still match the SNES. The delayed matrix adds no stalls. The
cartridge shrinks by 408 bytes and the linked image frees 48 bytes of
IWRAM and 664 bytes of EWRAM. Evidence is in
`build/tint-speed-current/remaining-final/`.

### Further battle speed work

- Spread first-use composite tiles and effect-sheet conversion across available
  earlier frames, with explicit tile/palette ownership and deadline budgets.
  The largest remaining Frog Flare and shared-layer setup bursts still exceed
  a refresh. Hash the existing composite-key dictionary and reuse palette-row
  fits before allocating another cache. Stage window-page preparation now
  removes its corresponding first-use burst.
- Measure opacity-cache misses and upload bursts with more simultaneous targets
  and live dissolves. Eight full-height row entries already occupy 4,256 EWRAM
  bytes; expanding them blindly would exceed the remaining margin. A compact
  allocation by actual piece height needs a measured replacement policy.
- The stage's wide HBlank stream still sends unused affine-register words on
  windowed frames. Splitting its window stream could reduce bus traffic, but
  DMA3 also owns foreground copies. Establish ownership and verify both raster
  pixels and PCM deadlines before changing it.
- Pack directional half-plane edges more tightly, or share a reciprocal across
  the remaining projection divisions, only after proving every signed rounding
  boundary and repeating the commit gate. A Q32 projection-divide prototype
  showed a modest gain but was deferred pending full signed-boundary coverage;
  prepared raster pages removed the measured stage Fire Whirl misses first.
  Broaden the 18-action matrix to additional parties and encounters, and resolve
  the unsupported Ring Fire fixture before counting it as covered.
- Queue the stage's dynamic torch/candlestand tiles in persistent staging at
  VBlank. Their direct foreground uploads make a few raw scanlines depend on
  CPU timing even when complete-frame OAM, palettes and raster streams match.
- Cache subtractive tint fits per channel when only one component changes.
  Reuse a histogram only while its source palette and visible-row mask match.
  A bounded cache for 17 blend weights per channel and the three histograms
  is roughly 600 bytes, within the measured remaining EWRAM; prove its ties
  against the existing fitter before keeping it. Avoid prepared copies per map.
- Track the tint tile's last writer so its eight unchanged row words do not
  need to be restated every windowed frame. Profile Mother Brain's 102 remaining
  Fire Whirl slow updates and Delta Storm's one stage miss separately from
  first-use layer composition.

## Sequence pacing gate

A recorded sequence that becomes native has to keep the recording's pace.
`tools/checks/sequence_pacing.py SELECTOR` requests the sequence from the bedroom
checkpoint as EventVm's FF handler does, staging the field song the event
has running, and counts every picture presented while the sequence host
or the stream player owns the screen, with how many refreshes it stayed up.

- `--record`, on a cartridge that still plays the recording, stores its
  numbers in `data/sequence-pacing.json`. Do this before the stream is
  removed.
- `--check` fails when the native sequence has more late pictures or more
  repeated refreshes than the recording, plus an allowance the data file
  states with its reason.

| Selector | Recording late / repeated | Native late / repeated | Allowance |
| --- | ---: | ---: | --- |
| FF26 Epoch crash | 2 / 2 | 2 / 6 | 4 repeated: the black final picture stays up 6 refreshes while the host hands back |

The output lists each late picture's position (`holds`), so a failure
points at the stretch to profile.


## Battle raster servicing at exhausted allocation

With all 1,024 field tiles reserved, eleven actions differed only in LCD pixels:
player 26, 39, 4B and enemy 27, 28, 44, 51, 65, 68, B4, F5. Source wave values,
program state, palettes, OAM and tiles matched. Immediate DMA stalls the CPU and
can postpone an HBlank scroll or palette write until the next scanline.

Ordinary battles now opt into the existing DMA3 scroll stream when no palette
IRQ runs. When a battle needs scroll or palette interrupts, immediate foreground
copy/fill operations use the existing interruptible CPU fallback. DMA0 continues
to serve window registers. The palette raster pages already hold the expanded
scroll rows, so this adds no expanded-data buffer or scene-entry work.

The matched platform control and final cartridges are 19,589,720 and 19,589,864
bytes (+144). Both allocate 261,572 EWRAM bytes; allocated IWRAM changes from
30,680 to 30,696 bytes (+16), including the existing overlay maxima. The control
retains the renderer's appended frame flag but uses the earlier platform code.

| Exhausted action | Median cycles, control -> final | Peak cycles, control -> final |
| --- | ---: | ---: |
| Player 26 | 102,995.0 -> 102,800.0 | 230,008 -> 231,793 |
| Enemy 27 | 96,323 -> 96,252 | 229,010 -> 230,808 |
| Enemy 65 | 93,167 -> 93,193 | 219,915 -> 221,711 |

These are ARM update measurements from matching controller routes, excluding the
eight restoration updates, with audio IRQ cost included. All 372 player/enemy-tech
actions match native-allocation pixels and render state for 126,576 updates.
All 256 enemy/boss attack identities match for another 49,907 updates. Stable
full-pressure loans preserve 148 source cells without a dropped or approximated
cell. The checkpoint replay passes 663 checks; 105 of 106 captures match, with
only the permitted 20-pixel opening-curtain difference at Magus. The same final
cartridge reproduces all 106 captures on a repeated replay.


## Matched battle interpreter corrections

The blocking-cell lookahead, pose publication gate, own-speed restoration,
PC0 coordinate alias and homing turn corrections produce a 19,592,168-byte
playable cartridge. The same-assets control cartridge is 19,591,976 bytes:
a measured increase of 192 bytes. Both include the same other battle and
renderer changes. EWRAM remains 261,632 bytes and allocated IWRAM remains 30,712 bytes.
The pose gate occupies existing CtBattleProgram padding; sizeof remains 2,512
bytes. No expanded data buffer, scene-entry work or hot-path attribute changes.

These are interpreter changes, not storage transformations. No compression or
scene-load measurement is required. The exhaustive native-versus-exhausted BG
comparison covers 372 action IDs without state or picture differences. The
checkpoint replay passes 663 checks and preserves all 106 control images. The
ARM unit cartridge passes 1,118,348 assertions. Evidence and cartridge hashes
are recorded in build/matched-enemy-timing/verification.json.


## Miss-variant flags and retained movement headings

The matched animation corrections link to a 19,592,264-byte cartridge,
96 bytes above the byte-identical control. EWRAM remains
261,632 bytes and allocated IWRAM remains 30,712 bytes. CtBattleHit remains
38 bytes: script_flags uses the former padding byte at offset 27. No new buffer,
scene-entry work, storage transformation or hot-path attribute change is introduced.

The corrected work occurs at action resolution, action setup or a movement start.
The extra hit flags retain the original participant miss decision and target-mask
removal; they do not decompress or prepare data in a drawing path. Strict builds
pass -Wall -Wextra -Werror and the edited engine files also pass -Wshadow and
-Wmissing-prototypes. The ARM suite passes 1,118,379 assertions.
The exhaustive BG-pressure comparison preserves all 372 action pictures and render
states; checkpoint routing passes 663 checks with all 106 control images identical.
Hashes and fixture limits are in build/matched-enemy-timing/followup-verification.json.

The normal repository rebuild, including the current renderer changes, produces
19,603,864 bytes against a 19,603,768-byte control: the same 96-byte increase.
Its EWRAM use is 261,740 bytes on both sides, with allocated IWRAM still 30,712.
The normal-build ARM cartridge also passes 1,118,379 assertions. Its 372-action
BG-pressure comparison and all 106 same-renderer checkpoint images are identical.

## Stage glyph writer, tool exports and the composite pool

The boss stage drew its HUD text with its own copy of the window glyph writer in `.fast_stage`
(396 bytes). It now uses the `.work_window` copy every other fight uses. The stage bank falls
from 7,776 to 7,368 bytes, the Epoch crash's bank (7,432) sets the window, and allocated IWRAM
falls from 30,696 to 30,352 of 30,720. Over 15 heavy techs, mean main-thread cycles per picture:

| Fight | Before | After |
| --- | ---: | ---: |
| Magus | 108,989 | 108,960 |
| Dream Devourer | 105,796 | 105,768 |

A build without the developer menu no longer writes the state words only the tools read. It is
about 3,400 cartridge bytes and 860 EWRAM bytes smaller. Mean main-thread cycles per picture
fall by 1,103 in the title demo and by 1,132 to 1,954 in runs from three boss saves.

A tint that borrows its receiver's own map, in a room with more than 960 field tiles, merged
into a composite pool that had never been prepared: its chains were zero, not empty, and the
search did not end. `fx_field_loans` now prepares the pool for that case too. The battle lab's
1,024-tile setting reproduces it with techs 32, 65 and 101 against Golem.

All 129 checkpoint captures match a build of the same source without these changes, and the
replay passes 802 checks.

## Slow voices in the mixer and the usual sprite piece

A voice whose step is below one source sample often stays on the same sample pair. The mixer
now keeps that pair's first sample and difference in registers and reads only the new neighbour
when the fraction carries. The arithmetic is that of `interpolate`, so the output is the same.
Faster voices keep the old loop, with two samples per branch instead of four.

`oam_add_piece` checked the screen bounds twice, stored `extent` twice and reserved the stack of
the masking path for every piece. The masking path is now `oam_cut_piece`, and `oam_put` writes
an OBJ whose bounds are already known.

Mean cycles over eight heavy techs, main thread per picture and mixer per page:

| Fight | Main before | Main after | Mixer before | Mixer after |
| --- | ---: | ---: | ---: | ---: |
| Magus | 110,933 | 109,630 | 93,844 | 91,002 |
| Dream Devourer | 107,740 | 106,740 | 92,124 | 88,841 |
| Heckran | 96,345 | 95,472 | 88,289 | 85,301 |
| Golem | 93,517 | 92,579 | 87,469 | 84,437 |

Allocated IWRAM rises from 30,352 to 30,680 of 30,720. The smallest stack margin measured by
`stage_pacing.py` falls from 320 to 256 bytes. The played sound pages are byte-identical over
the title demo and three boss fights, and all 129 checkpoint captures match.

This change alone left techs 62, 71, 109 and 113 against Golem one picture late, and tech 62
against Heckran late at 4 of 12 music offsets. "Loans prepared ahead" in `color-tint.md` and
the next section remove those.

## Map rows uncovered in battle

A pan that uncovers a row on all four field layers looked up each cell from the start of the
map. `draw_cells_slow()` now walks a row with one cursor per source layer, and runs from the
field bank, which had 1,368 bytes less than the largest frame bank. Heckran's tech 62 drops
from 244,000 to 208,000 cycles in that frame, and is on time at all twelve music offsets.

`fx_obj_under_cell()` tests whether a sprite's pixels lie behind a field cell's. It read each
tile once to see whether it was empty and again to compare it, and placed every row anew.
Without that, player tech 80 in Golem's room draws in 157,000 cycles instead of 165,000, and
its late picture is gone. The field bank is 7,424 bytes of the 7,432-byte window, so resident
IWRAM and the stack margin are unchanged.

## The first frame of a tech

With the player's own party, the frame that starts a tech resolves its damage, starts its
script and draws its name, on top of the whole battle picture. In sweeps of the 48 boss
checkpoints that frame came late 8 times in 90 fights (Mega Mutant 3, Son of the Sun 2, Vile
Pillar, Queen Zeal and Mother Brain 1 each), at up to 294,840 cycles of the 280,896 a refresh
holds. Triple techs on Son of the Sun and its five flames, eighteen hits, were the worst.

What was repeated or done early on that frame:

- `resolve_targets()` walks the targets once and asks `battle_effect_supported()` once per
  participant; `battle_math_strike()` resolves a hit without asking again. The weapon operands
  are read once per participant.
- `quotient()` in `battle_math.c` divides through the console's BIOS. The software division
  runs from the cartridge.
- `battle_frame_camera` keeps each unit's clipped rectangle for the frame. A large formation
  asked for each up to four times.
- `anim_table_load()` waits for frame 12 of the script's lead. The shortest lead is 22 frames.
- The clear of the BG3 map and its first sheet wait a frame unless 72 lines are left, in every
  room.
- `status_record` returns at once for a unit without a status; it took about 12,000 cycles of
  every battle frame.
- The party panels redraw only what changed, or copy the panel from the shown page. The numbers
  are copied as whole tiles, masked only at the rim.

| Sweep of boss fights, debug cartridge | Late before | Late after | Highest frame after |
| --- | ---: | ---: | ---: |
| Own party, 90 fights | 8 | 0 | 259,992 |
| Rotating parties of three, 144 fights | not measured | 0 | 261,385 |
| The 20 rarest techs, 35 fights | not measured | 0 | 270,654 |
| R-Series, Archaeofangs, Guardian Spirit, 12 fights | not measured | 0 | 206,530 |

The 116-tech lab, which changes the music and the party between casts, still has late frames:
98 to 54 with song `$45` and 108 to 46 with song `$4E`, over 79 casts each.

444,840 presented pictures of the same fights, played with the same inputs, are identical to
those before the change. Tech 111 was not reached in a boss fight.

## The stack under a sound interrupt

The VBlank interrupt mixes sound on the stack of whatever it interrupts, about 300 bytes for a
SNES song and 400 for a DS one, so a page has to leave that much of the 1,536 bytes free. Three
places did not, and whether a run met it depended on where the interrupt fell:

- The party menu's item lists, 256 bytes each, were part of the frame of `bitmap_frame()` under
  every bitmap page. They are one list in EWRAM now (`field_entries`), and that frame falls from
  368 to 176 bytes.
- `actors()` kept its 256 bytes of sort keys while it drew. `sort_actors()` releases them first,
  and the frame under the drawing falls from 496 to 224 bytes.
- `opening_page_end()` runs after the mixer has returned, not on top of its 72 bytes.

| Least stack left | Before | After |
| --- | ---: | ---: |
| Shop and party menu route | 0 | 132 |
| Load a file and open the party menu | 256 | 220 |
| Extras pages with a DS song | 40 | 192 |

The figures before vary with timing: other builds of the same pages reached 0 in the second and
third rows. IWRAM has 16 bytes free of 30,720.

## Between the title, the file menu and Battle Mode

| Step | Pictures held before | After |
| --- | --- | --- |
| Title to file menu | the dim clock, 5 refreshes | black, two pictures of 2 refreshes |
| New Game to Battle Mode | the file menu, 3 refreshes | none |
| Active to Wait and back | the page, 2 refreshes | none |
| Defeat to title | black, 4 refreshes | black, 3 refreshes |

The title shows one black picture when it ends (`title_closed`), and a new game is made ready
behind it (`title_open_files()`); New Game then uses that world unless something else was opened
from the file menu. The file menu blanks the display before it draws. Its windows took most of
a million cycles: `work_window_inks()` recolours a strip from the window bank in IWRAM, about 460
cycles a row instead of 3,000. Letters on a bitmap page are drawn there too
(`work_window_letter()`), and the bank is 1,736 of the 1,768 bytes its window holds. Battle Mode
draws its words one frame after its window, with the page before it on show.
A button pressed during the load chooses nothing on the file menu.

All 299 distinct pictures from the title to the first naming page are unchanged.

## End of Time scroll wave

The `dream-warning` checkpoint uses End of Time (scene 464). The camera
stays at (352, 283). BG3 has a 16-line horizontal scroll wave. The CPU
used to write the next line's offset in an HBlank interrupt even with DMA0
idle. A late interrupt could leave the previous offset in effect for part
of one scanline. No palette raster was active during this shot.

`platform_scroll_wave_publish` repeats the offsets into the existing inactive
raster page. VBlank writes line zero and starts DMA0 at the entry for line
one. There are 160 halfwords, including the transfer after the last visible
line. Repeated frames restart the same page. A window, affine, register or
palette stream retains its DMA0 slot. The ARM raster test checks the
complete stream and repeated display. The shared-channel behaviour is
described below.

A timing probe added 47 NOPs at the end of `platform_present_end` in two
test builds. With identical inputs, this changed 209 of 2,000 frames on
`7b1ffd9` and zero of 2,000 with DMA0. The ordinary before/after replay
changed 102 pixels in the first 200 frames, spread over 25 frames, each on
one line. Of 138 replay captures, 137 matched `7b1ffd9` exactly. The only
change was pixel (17, 46) in the Dream warning. The entire corrected
checkpoint image matches the earlier pre-camera build.

Both ordinary cartridges completed 2,000 updates in 2,000 refreshes with
zero late or over-budget frames. Median work including IRQs fell from
102,676 to 101,868 cycles and peak work from 216,788 to 207,385. The debug
cartridge grew 80 bytes to 33,433,196. EWRAM stayed at 261,808 bytes and
IWRAM at 30,720. The timing probes and frame comparisons are under
`build/dream-diff/`.

## Shared HBlank channels

The displayed frame determines which channel streams horizontal scroll.
A static register row leaves DMA0 free. When DMA0 streams a window or other
registers, DMA3 can stream scroll through the last visible line. A pending
release at line 159 cannot block the next VBlank's uploads. Audio retains
DMA1 and DMA2. These decisions replace the battle-only copy guard.

If neither channel is available or the palette uses the scroll scratch,
the IRQ fallback selects the wave entry by scanline. Foreground copies
stay interruptible while a palette or scroll IRQ is armed. Cable transfers
can span two lines in the serial handler, so a cable callback no longer
forces scroll off DMA3. Each serial upload burst checks DMA3 ownership
again in case VBlank claimed it between bursts.

### Timing and frame comparisons

The emulator probe forces a WIN0H stream on the End of Time wave without
enabling clipping. A second variant also installs a serial callback without
sending cable traffic. Each pair compares 1,000 frames with and without
47 NOPs after the presentation wait.

| Probe | Frames differing on `d97b883` | Frames differing after |
| --- | ---: | ---: |
| WIN0H and scroll | 185 | 0 |
| WIN0H, scroll and serial callback | 177 | 0 |

All four fixed runs match the standalone scroll reference. None missed
a refresh or exceeded the update budget. The ordinary WIN0H probe's
median work fell from 104,498 to 102,251 cycles and peak work from
219,140 to 208,138 cycles, including IRQs.

With all 1,024 field tiles reserved, player actions 01, 26, 39 and 4B and
enemy actions 27, 28, 44, 51, 65, 68, B4 and F5 matched all 4,413 frames
before and after, including a second run with the timing shift. The eight
stage motion casts at Magus, Dream Devourer and the three Lavos stages
matched all 4,093 frames before and after. Neither comparison had a late
commit. All 138 replay captures matched `d97b883` pixel for pixel.

The debug cartridge uses 33,432,652 bytes (544 fewer), 261,800
EWRAM bytes (8 fewer) and 30,704 IWRAM bytes (16 fewer). Local traces are
under `build/dma-audit/`.
