# Attract demo

Left idle, the original title fades out at title tick 2010 and plays a
152-second demo of later-game scenes, then restarts the pendulum. The port now
does the same. Holding a button on the original returns to the title; on the
GBA, any newly pressed button does.

The cartridge plays the demo natively: the idle title enters location 433,
the original's demo controller, and every room, battle and sequence of the
demo runs from the game's own programs ([coverage](#native-demo-coverage-and-plan)).

| Stream frames (approx.) | Original scene, as captured |
| --- | --- |
| 0-345 | Zeal's floating islands |
| 365-620 | Blackbird over the clouds, closing with a wipe |
| 640-745 | Staff credits (producer, directors) |
| 780-1410 | Crono's trial and the Guardia Castle throne room |
| 1460-2180 | Battle against Flea on the starfield |
| 2350-2620 | Forest path |
| 2640-2750 | Staff credits (character design, supervisors) |
| 2790-3330 | Machinery hall, fire scene |
| 3360-4130 | Magus's castle and the moon |
| 4510-5200 | Castle battle (Hench, Vamp, Sorcerer) |
| 5360-5800 | Staff credits, factory with robots |
| 5860-6150 | Dark world map with dithered cloud shadows |
| 6220-6590 | Road race on a Mode 7 track |
| 6800-7080 | Lavos emerging in 1999, red moon (Mode 2) |
| 7350-7930 | Battle against Zombor on a bridge |
| 8020-9160 | World maps, the Epoch in a fire tunnel, Truce |

## Reference recordings

No sequence plays from a recording. The conversion below made the demo's reference,
and still records FF24's display for its black lines (`tools/stream_storage.py` has the
commands). `tools/extract_sequence_streams.py` runs the
verified USA ROM on the SNES9x oracle from a field state, and
`tools/snes_frame_converter.py` reads the PPU from the core's save state for
every displayed frame (`tools/snes_state.py`: VRAM, CGRAM, OAM, the register
shadow and the DMA channels) and converts it to the GBA's own hardware:

- text backgrounds for SNES BG1-BG4, the affine BG2 for Mode 7,
- OBJs for sprites,
- GBA windows and blending for SNES windows and colour math,
- 22-word register rows (DISPCNT through BLDY) for anything that changes
  down the screen.

No rendered video frames or emulator are stored.

## Reading the original's display state

The oracle saves at the start of VBlank (V=225), before the next NMI. Field,
battle and title/credit code end each frame with a V-IRQ near line 211 that
forces blank and disables HDMA, so the saved INIDISP/HDMAEN are not what the
frame showed. Each engine's NMI restores them from WRAM; REA/Rizin located
those shadows (evidence in [reverse engineering](reverse-engineering.md)):

| NMI (`$0500` JML) | Blanking IRQ | INIDISP shadow | HDMAEN |
| --- | --- | --- | --- |
| field `C0:EA63` | `C0:ECCC` | `$0119` (`C0:EC4E`) | `$0128` (`C0:EC48`) |
| title/credits/Mode 7/Mode 2 `C3:08B3` | `C3:0529` | `$038D` (`C3:0903`) | `$038C` (`C3:08FD`) |
| battle `D1:E77C` | `D1:FE97` | `$7E:BB00` (`CD:0AC4`) | `$FF` (`CD:0ABF`) |
| battle transition `D1:F4C0` | `D1:FE97` | `$0045` (`D1:F4E9`) | register shadow |
| world map/special `C2:015E` | none | register shadow | register shadow |

A shadow of 0 means forced blank. Because the NMI reads them before the next
frame, the extractor uses the previous save state's shadows.

The battle NMI also re-programs HDMA channel 7 every frame as the window
table (`CD:0AEE`: mode `$44`, B-bus `$26`, bank `$7E`, table `$C9CF` or
`$C9A2` by bit 0 of `$7C`). Battle code reuses channel 7 for VRAM DMA during
the frame, so on alternate frames the saved channel no longer describes the
windows the frame showed. `tools/snes_ppu.py` rebuilds the NMI's setup from
the previous state's `$7C`. Without this, X Strike's red cross (a windowed
sub-screen layer) appeared on every other frame. `tools/snes_ppu.py`
then walks every enabled HDMA table (direct and indirect, all eight transfer
modes) to get each register on each of the 224 lines.

- Displayed line *n* is PPU line *n+1* for backgrounds, HDMA and Mode 7;
  sprite Y is not offset. With this, sample scenes match the original
  pixel-for-pixel.
- Some loads force blank by writing INIDISP directly. Lines the original
  outputs as entirely black are therefore kept black.
- The SNES9x capture uses the scroll latch's full low byte for both axes.
  Replaying the captured tables with the hardware horizontal write formula
  dropped low bits on the robot factory pan and the Flea starfield.
  Scenario streams use the same corrected decoder.
- At the battle NMI handoff the outgoing engine drew the captured frame.
  Its brightness shadow supplies that frame, preventing the one-frame
  darkening on entry and the blank frame on exit.

## Conversion

The screen is shown 1:1: columns 8-247 and 160 of the original lines, with
no scaling. Each GBA line has its own source line (per-line vertical scroll
in the register rows, OBJs placed through the same map). The race's sky
keeps its own band. The rest of a scene uses a contiguous crop chosen around
the sprites and content. Field engines blank lines 211-223.

**Mystic Mountains** (`$0100` = `$112`, stream frames 2490-2788) is the
exception: its crop follows the cast. The camera scrolls down behind the two
dinosaurs leading at lines 0-12, then stops with them at line 35 and the rest
of the cast down to line 191. Per frame, the window's top sits on the highest
sprite row seen in the next 32 frames, as low as the 0-210 field allows, and
moves at most one line per frame. The view therefore shows the dinosaurs
whole while the camera scrolls, then lowers to lines 35-194 once it stops.

**Battle status panels.** Flea, the castle encounter and Zombor keep a
contiguous crop through the field and battle handoff. The castle encounter
places its panels at the top. Flea and Zombor place them at the bottom.
While the original menu band is up, the extractor extends the field
registers across it and emits the port's status panels as OBJs. They use
the game HUD texture and palette, the proportional window
font, and the original save-screen portraits. Party order comes from
`$2980`, HP and MP limits from `$5E30 + $80 × seat`, and ATB from the
`$AFAB` countdown and `$9F22` bar base. The SNES status map supplies the
visible current MP. In the castle battle it shows Frog's 65 MP at frame
4635, four frames after the live unit is charged and before the action
results reach his persistent sheet. Damage OBJs in all three battles keep
the original digit pixels (D1:4C80) in OBJ bank 15 with the unfaded source
colours 7FFF/29EF/0CA7 (D1:4D80), so the battle colour math cannot hide
them. Healing and MISS keep their original OBJs and palettes. The original
digits share fewer tiles than the port glyphs did: the pool grew by 2,880
bytes and the stream by 1,176.

Flea uses original lines 43–202 and Zombor uses lines 29–188. The extractor
takes the lowest opaque party pixel of each battle's standing pose (the most
common value across the battle) and places it on the line directly above the
bottom status panels, so the party's feet rest on the panels and the view
shows as much of the upper field as they allow. Attacks and recoils may step
behind the panels.

Crono's leaping attacks rise above that view: in the Zombor battle his top
reaches line 0 (frames 7655-7740), in the Flea battle line 23. While a party
member's highest opaque pixel is above the view, the camera rises to keep
four lines over its head and then settles back (`follow_leap`). It looks ten
frames ahead and covers a quarter of the remaining distance each frame, at
least one line and at most four. Zombor's view rises from line 29 to 0 and is
back at 29 by frame 7759; Flea's rises from 43 to 19. Sprites parked off
screen (x = -256) on party tiles are ignored. The frames uncovered by the pan
add 1,696 bytes to the source pool and 17,020 to the source stream; stored,
the pool grows by 1,792 bytes and the word-coded stream by 13,856.

**Credit text.** Staff-credit letters (tiles 1–26 on the credits' BG1)
use the port's 5x7 UI font and its down-right shadow. The small job titles
keep the original sprite graphics.

**Bands.** Lines that share a layer layout (mode, maps, tile bases, tile
sizes, main/sub layers) form a band; battles have a field band and a menu
band, the race a Mode 1 sky over a Mode 7 road. Each band gets its own GBA
mode (0 for text, 1 for Mode 7) and maps, switched by the per-line DISPCNT and
BGxCNT. Colour math, windows, scroll, the fixed colour and Mode 7 matrices
change per line inside a band.

A GBA background switched on mid-frame only appears three lines later
(mGBA reproduces this). So every background a frame uses stays enabled on
all its lines: a line that does not use one points it at an all-zero screen
block (SB 31, or SB 11 in Mode 7 layouts), and black lines are darkened with
BLDY 16 rather than switched off.

**Priority.** A SNES layer whose tiles use both priorities is split into two
GBA backgrounds only when a sprite level or another layer sits between them;
the choice minimizes ordering errors within four backgrounds. GBA priorities
are then assigned so each OBJ priority falls between the right layers.
When merging a layer's two priorities would cover another background that
the SNES draws in front, the extractor clips the merged tiles against that
background's opaque pixels. This preserves the candlestand feet in the
castle battle during entry and attacks without extra runtime work.

**Line groups.** CT draws the Mount Woe clouds with two horizontal scroll
positions on alternate lines. Lines whose visible cells would collide in one
32x32 GBA map go to a second background, enabled only on those lines.

The Day of Lavos uses Mode 2's BG3 offset table to change BG1's coarse
horizontal scroll independently in each eight-pixel column. Preserve that
table's phase by selecting the original tiles in the GBA maps. The
alternating fine scroll uses the appropriate scanline phase and can reuse
the same group rule when two rows need different tile selections. The moon,
Lavos and the landscape use the regular tile dictionary and raster engine.

**Colour math.**

| Original | GBA |
| --- | --- |
| Sub-screen-only layer added to every lit main layer (CT fog/light BG3) | That layer in front as 1st target, 16/16 alpha (8/8 when halved) |
| Sub-screen layer behind unlit layers, or behind every lit layer (battle spell BG3 on both screens) | Sub layer behind as 2nd target; lit layers 1st target |
| Lit layer in front of sub-screen layers | Ordinary alpha |
| Fixed colour, uniform over the frame | Folded exactly into the palette |
| Fixed colour that changes per line (battle window gradients, Mode 7 horizon) | BLDY brightness steps of f/16 on the lit layers |
| Sub-screen add whose transparent sub pixels show a fixed colour of at least one step (X Strike's flash) | BLDY brightness step f×16/31 on the lit layers; the sub-screen layer draws solid |

The Blackbird's BG3 reflection sits directly behind the ship. Its tiles are
clipped to opaque BG1 pixels so the main clouds in BG2 keep their original
colour and the reflection can add to the ship through GBA alpha blending.

Unlit OBJs enabled on the SNES sub-screen also become GBA alpha second
targets. This keeps Zombor and the damage digits visible beneath the
spell layer rather than covering them with its black pixels. The replay
checks rendered digit bodies as well as their presence in OBJ memory.

Frog Squash's changing COLDATA adds an RGB555 ramp to the spell layer only.
The ramp has its own BG palette entries, which DMA0 writes at HBlank. The
playable tech computes the same blue, green and red bands from its script.

**Windows.** SNES window 1 and 2 map to GBA WIN0/WIN1 per line. When one
window contains the other, the inner one becomes WIN0 (inside both), so nested
windows such as the Day of Lavos frame are exact. Overlapping windows (its
wipe) put the intersection in WIN0 and the union in WIN1. Sub-screen layers follow the
sub-screen window mask, which draws Flea's red cross.

**Mode 7.** The SNES map and 8bpp tiles are de-interleaved into the affine
BG2. Each line writes PA-PD and an explicit reference point (`BG2X/BG2Y`), so
the race's perspective is reproduced line by line.

**Tiles and sprites.** BG tiles go to 1023 (Mode 7 scenes: 703) tile slots,
reused least-recently-shown first. Each sprite's tiles are a block in GBA 1D
OBJ mapping, deduplicated and allocated aligned to their size.

**Sprite overlap.** The SNES gives each pixel to the lowest-numbered opaque
sprite and only then compares that sprite's priority with the backgrounds;
the GBA lets a higher-priority sprite win over lower-numbered ones. Wherever
a lower-numbered sprite of lower GBA priority is opaque, the higher-priority
sprite's own copy of its tiles is made transparent, so the result matches the
SNES. CT's burning crater relies on this: a white mask sprite is covered by a
lower-numbered dark sprite that sits behind the ground.

**Sound.** The extraction oracle logs every call to the driver's command
entry `C7:0004` with the four bytes it reads from `$1E00-$1E03`
(`snes_movie.SRAM_SOUND_LOG`: a stub at the unused `CD:FB00` appends them to a
32-entry ring in the battery image's tail, `$30:7E00-$30:7F7F`, which a
power-on run without a save never writes). Every call in a frame is kept in
order, including repeats and two effects in one frame. A
separate logged run supplies them, because the stub's cycles shift the game
slightly; every effect the `$1E00` shadow shows in the faithful run must be
logged on that frame or the next, or extraction stops. The stream replays
them through the native driver: song `$18`, its fades, field effects
(`$18`/`$19`), the `$70` switch to the battle effect set and back, and the
battle effects for X Strike and the Zombor attacks. The demo makes 110 such
requests, 53 of them effects.

Played natively, the demo keeps that song because location 433 sets `7F:01ED`
([audio](audio.md)). Its rooms' own songs stay silent; the loads post the same
songs in the same order as on the SNES. The demo's settings are New Game's, in
Wait mode (`$2990`-`$2992` = `84 A0 01` on the SNES), so its fights show their
battle gauges.

## Known differences

- The Blackbird cloud background has an intentional seamless repair
  (DIV-006). `tools/cloud_seams.py` verifies the original 128x128 BG2 texture
  (`3135e8f7cbdcf84da9773448b139e9ec418faaf8e80bfaf30d3879746811a113`). It is
  a 64x64 tile laid in columns that each sit 32 pixels lower, so there are
  joins inside the square as well as around it. The repair takes the
  brightness step at every join, removes its smooth part on a periodic grid
  and quantizes to the same source palette, which avoids a straight blended
  strip. The mean step across the vertical joins falls from 4.6 to 1.7 (five-bit
  units summed over the channels) against 2.5 between ordinary neighbours.
  `repair_chips` writes the result over the room's own 64 cloud chips when
  scene 366 is converted, so the map, scroll, palette and tile count are the
  original's and nothing runs on the console for it.
- The cloud that drifts over the Blackbird's hull is BG3 added to BG1. The GBA
  shows it through a window that follows the hull line by line, so masts and
  fins outside the longest solid run of a line stay unlit.

- The Day of Lavos wipe can differ where two horizontal windows partially
  overlap. Away from that boundary the column shimmer matches the original.
- The Blackbird wing wipe changes the window registers mid-line from the
  CPU, which a per-frame capture cannot see: its torn edge is straight.
- The race horizon's fixed-colour gradient uses brightness steps.
- Subtracting a sub-screen layer has no GBA equivalent; no demo frame needs it.

## Native demo: coverage and plan

The original demo is not a separate player. Location 433 is both the title
and the demo's controller: when the title idles out, 433's program sets
7F:0057 bit 2 and changes location, and each visited room's own program,
seeing that bit, plays its scripted demo. On the USA ROM from power-on (SNES
oracle frames; the stream's frame 0 is oracle frame 2165):

| Oracle frame | Location |
| ---: | --- |
| 63 | 433, the title (7F:0057 = 0) |
| 2174 | 433, 7F:0057 = 4 |
| 2241 | 501 |
| 2511 | 366 |
| 2787 | 28 |
| 3273 | 27 |
| 3590 | 173 (battle) |
| 4495 | 274 |
| 4928 | 219 |
| 5100 | 503 |
| 5492 | 433, then 165 at 5511 |
| 6437 | 125 (battle) |
| 7471 | 433, then 230 at 7493 |
| 7992 | 498 |
| 8316 | 433, then 107 at 8921 |
| 8944 | 433, then 135 (battle) at 9266 |
| 10148 | 433, then 499 at 10186 |
| 10456 | 433, then 432 at 10487 |
| 10792 | 496 |
| 11062 | 433; 7F:0057 = 0 at 11244, back to the title |

`EventVm.global[0x57]` is 7F:0057 on the port. A static audit of these 19
programs (`python tools/checks/event_audit.py --scenes
431,433,501,366,28,27,173,274,219,503,165,125,230,498,107,135,499,432,496`)
finds 7,825 instructions native, 44 partial (colour-clock and quad-window
range adaptations already used in play) and these gaps:

| Gap | Where | Today |
| --- | --- | --- |
| FF60, the attract mode of C3 | 431, 433 | starts the captured stream |
| FF63 | 107 | native: C3 entry 3 (step 3) |
| FF23 | 107 | native: C3 entry 3 with the story's scripts |
| Demo battle commands (7E:29AC, loaded by C1/B725 when `D8`'s operand has bit 20) | 173, 125, 135 | no native consumer |

The staff-credit pages (FF61), the wipes (FF92-94) and the Epoch crash
(FF26) are already native.

Plan, each step verified against the oracle by location sequence, event
state and sound commands, and by `tools/checks/sequence_pacing.py`-style pacing:

1. Title timeout returns to 433's program instead of starting the stream,
   with FF60 native, so 433 sets the bit and changes location. Segments that
   run natively replace the stream's frames; until the whole demo is
   native, the stream still plays any segment that is not.
2. Demo battles: C1/B725 loads the 7E:29AC command records and the native
   battle plays them in place of the player and AI choices.
3. FF63 and FF23 for location 107. Both are native; FF23's stream is
   retired (see [rom-size.md](rom-size.md#native-ff23)).
4. When every segment runs natively, remove the attract stream and its
   private pool (1.79 MB; the shared tile dictionaries stay for the
   sequences that still use them). Done: the idle title always starts the
   native demo, and the stream (924,752 bytes), its pool (867,616 bytes)
   and `attract_begin` are gone; the cartridge shrinks by 1,792,624 bytes.
   Boot phase 6, the recorded demo's, is left unused so the harness's phase
   numbers stay the same.

### Step 1: the controller runs natively

The idle title starts a fresh world, sets 7F:0062 to
1 and enters location 433, and from there the original programs run. The
pad is held at rest; a newly pressed button returns to the title. FF60 is
the race's entry 0 with the attract bits ($40 and $20), which the native
race already follows, so it is admitted to the sequence host. The demo's
end needs nothing new: 433 clears 7F:0057 and runs FF02, the title.

`python tools/checks/attract_native_route.py` compares the location, 7F:0057 and
7F:0062 changes with the original's, counted from the frame the demo bit is
set:

| Step | Original frame | Native frame | Location |
| ---: | ---: | ---: | --- |
| 1 | 35 | 4 | 433, 7F:0062 = $2C |
| 2 | 67 | 24 | 501 |
| 3 | 337 | 258 | 366 |
| 4 | 613 | 623 | 28 (staff credits first) |
| 5 | 1099 | 957 | 27 |
| 6 | 1416 | 1227 | 173, the Flea battle |

The first seven changes match in order and value. In 173 the native battle
has no demo commands (step 2), the party does not act, and the defeat
returns to the title, which starts the demo again. The frame counts differ:
the original's `EA 18` (song $18) holds 433's program for 35 frames while
the song is sent to the sound processor, which the port does not wait for,
and the rooms' own times differ by -152 to +89 frames. Those differences
are the next thing to resolve, room by room.

Stored stream bytes per segment, from `attract-storage-manifest.json`
(the 867,616-byte pool is shared between segments, so it is freed only by
the last one):

| Stream frames | Segment | Stream bytes |
| --- | --- | ---: |
| 0-364 | Zeal islands | 27,841 |
| 365-639 | Blackbird over the clouds | 52,476 |
| 640-779 | Staff credits | 11,304 |
| 780-1459 | Trial and throne room | 44,404 |
| 1460-2349 | Flea battle | 76,066 |
| 2350-2639 | Forest path | 35,046 |
| 2640-2789 | Staff credits | 20,384 |
| 2790-3359 | Machinery hall fire | 59,147 |
| 3360-4509 | Magus's castle and the moon | 85,830 |
| 4510-5359 | Castle battle | 56,630 |
| 5360-5859 | Staff credits, factory robots | 46,649 |
| 5860-6219 | Dark world map | 80,027 |
| 6220-6799 | Road race | 66,755 |
| 6800-7349 | Lavos in 1999 | 70,959 |
| 7350-8019 | Zombor battle | 58,025 |
| 8020-9159 | World maps, Epoch tunnel, Truce | 81,598 |

### Step 2: demo battles

Each attract battle is a `D8` whose operand has bit 20, which sets 7E:2989
bit $20. The original then changes four things, all of which the native
battle (`src/battle/battle.c`, `demo_party`, `demo_begin_action`, `demo_close`)
now follows:

- **Party.** FD:B2DE, called from C1:FA8F at battle setup, copies CC:0000's
  New Game sheets back over 7E:2600, clears 7E:2400-25FF and gives eight
  80-byte entries from 7E:2600 HP, max HP, MP and max MP from
  FD:B99C[7E:29AC] (FD:B2E8). The records are 56 bytes (7 entries) apart
  but eight entries are written, so each record's eighth entry is the next
  one's first. Every member gets 800 HP and 80 MP, except Frog in record 2
  (the castle battle), who starts at 50 HP for Frog Squash.
- **Enemies wait.** C1:80F4 sets $AFAB-$AFAD to 1 and $AFAE-$AFB5 to $FF;
  no enemy acts, and the native battle does not run enemy counters.
- **Gauges.** With one step left each, the three members are ready together:
  their gauges go from empty to full at once and stay full through the tech.
  Its members pay its MP as it begins (Crono and Frog 2 each for X-Strike,
  Frog 15 for Frog Squash, Crono 4 and Marle 2 for Ice Sword). When it ends
  their gauges empty, and the others' stay full until the window closes.
- **Command.** When a member becomes ready with an empty queue, C1:8540
  calls C1/B70E and C1/B725 instead of opening the menu. B725 copies the
  21-byte record FD:[FD:B957 + 2 x 7E:29AC] to 7E:93EE, the three members'
  7-byte queue entries: byte 0 bit $40 queues it, byte 5 is the target,
  byte 6 the tech. The queue skips the menu's learned and MP checks.

  | Record | Battle | Member | Tech | Target |
  | --- | --- | --- | --- | --- |
  | 0 | Flea, 173 | seat 0 | X-Strike ($42) | $F1, the first enemy present |
  | 1 | Zombor, 135 | seat 0 | Ice Sword ($3A) | $F2, the second |
  | 2 | castle, 125 | seat 2 | Frog Squash ($28) | $FF, all enemies |

  Target $F*n* is the *n*-th enemy present, found from the HP logs: the
  Flea battle hits unit 7 and the Zombor battle unit 9.
- **Close.** When the action ends the battle closes with no victory
  screen, restoring the party's HP (C1:83AE, C1:83BB). The original closes
  69, 77 and 71 frames after the action in the three battles; the native
  battle waits 69.

The three records and the party table come from the ROM in
`tools/extract_battle_assets.py` (`ct_battle_demo_records`, 63 bytes;
`ct_battle_demo_party`, 176 bytes).

The road race needed three more pieces to reach the second half of the
demo:

- **Curtain.** FF60's attract setup (7E:3C9B) turns window 1 on for main
  BG1-3, OBJ and sub BG3, from WH0 to WH1 = $FF. Task 7E:3D72 runs C3/01E4,
  which writes one left edge per line, and points HDMA channel 0 at the
  indirect table 7E:3D64 (edges at 7E:E000) or 7E:3D6B (7E:E0E0) by the
  parity of $0351. The race raster already streams each line's registers
  through DMA, and in the attract race those registers include WIN0H, with
  WIN0 showing the layers left of the edge, after the 8-pixel crop.
- **Large bike.** At 1:1 scale or larger the C3:0307 scaler samples one
  byte past a bike row, and on the last row of 7F:0A00-C5FF reads 7F:C600
  and C601, which hold unrelated data. The native scaler reads those as 0,
  transparent, instead of faulting. Only the attract race draws a bike that
  large.
- **Return.** When the race ends, C3 hands back to the location 7E:0100
  names, 433, whose program then steps on to $48. The field now stages the
  location it enters as its own return (`enter` in `src/world/world_entry.inc`), as
  7E:0100-0104 do; any script transition still stages its own destination
  first.

Measured by `tools/checks/attract_native_route.py --frames 12500`, which now
leaves out the race's own sampling rows: 23 of 36 location steps match,
through the race and into 107, where FF63 is still missing (step 3). Room
lengths in frames:

| Step | Original | Native |
| --- | ---: | ---: |
| Flea battle, 173 | 905 | 924 |
| castle battle, 125 | 1,034 | 1,084 |
| road race, 433 at $40 | 440 | 495 |

The Zombor battle (135) follows 107 and is not reached yet.

Cost: the cartridge grows by 1,488 bytes (19,548,260 to 19,549,748), the
two ROM tables included. EWRAM grows by 8 bytes (the display's
`road_words`); IWRAM is unchanged. Scene entry gains four stores. The race
canvas grows from 15,536 to 21,936 bytes of the shared render scratch, so
the race's start clears 6,400 more bytes; the story race still streams 12
words a line.

### Road race sky and haze

The race's horizon is at SNES line 56. The sky above it is Mode 1 and the road
below it Mode 7; `race_raster` (`src/sequence/sequence_display.c`) streams both.

- **Scroll.** 7E:43F2 copies $141C/$141E to $1424/$1426, which HDMA channel 3
  writes to BG1's scroll above the horizon (the treeline). BG2 (the mountains)
  takes $1430 with VOFS 0, and BG3 (the clouds) $1434/$1436. 7E:4447 sets
  $141C from the camera angle, $1434 to half of it and $1430 to a quarter;
  during the finish 7E:449C derives them from the road position instead. Each
  layer uses its own pair.
- **Clouds.** HDMA channel 4 sets CGADSUB to $42 above the horizon: BG2 is
  averaged with the subscreen's BG3. The GBA does the same with BG1 over BG2
  at weights 8/8.
- **Haze.** From the horizon down, channel 4 sets CGADSUB to $91 and a fixed
  colour that falls from 14 to 0, one step every two lines, subtracted from
  the road. The GBA has no constant subtraction, so each step uses the BLDY
  nearest to it over the road's colours. The error is 1.4 to 2.3 levels of 31
  (RMS); without the haze it was up to 9.2.
- **Fades.** INIDISP's brightness is applied to the palette, which leaves the
  blend unit to the clouds and the haze.

Compared on every lit attract tick against the USA ROM, 94% of the sky's
pixels are exact and 5% differ by one level, from rounding the average; the
rest are at the moving sprites. In a steered story race the camera state
matches on all 1,326 ticks and the sky's mean error is 0.02 levels.

Cost: a line streams 22 words, where the story race streamed 12 and the
attract 17. The two pages of rows moved from the render scratch to VRAM the
race leaves free (0x06009800 and 0x06013000), which DMA reads in two cycles a
word instead of six. A race update averages 83,838 cycles in the idle story
race (86,240 before) and 123,744 while steering (126,769 before), with no late
frame while steering. The cartridge has no new assets and IWRAM use falls by
400 bytes in the sequence bank.

### Step 3: Lavos rises (FF63)

Location 107's object 0 tests the attract bit at pc $0E: in the demo it
stages 433 (`DD`) and runs `FF 63`; in the story it stages its own exit and
runs `FF 23`. Both are C3 entry 3 (7E:671F), which the native
`src/sequence/lavos_rise.c` now runs from the arena's own WRAM, with the attract bits
of the operand:

- **Setup, 7E:671F-6843.** BG1's map is filled with $0100, scripts 0A20 and
  0B20 are set, layer 0 is copied to BG1 one word late, HDMA channels 0-3
  are started (6844's curtain, BG1HOFS per line from $F000, BG2VOFS $46
  lines of [350B] then [$3F], BG2SC $60 then $6A), and the colour records at
  $0520 are cleared and started by 6ACD with mode $50. The attract operand
  writes $FF to $2123 instead of $33 and speeds 6, 8 and 8 into 6A5F, 6A82
  and 6AAB; $038C is $0F instead of $0E.
- **Tasks.** 69AF (the shimmer: BG3's column table, $3D, $3F and the mosaic
  countdown into $2106), 6A23 (alternate lines from $0B00 into $F000),
  6A51/6A74/6A97 (the colour chain, which ends by emptying the sub screen),
  73C6 (the Mode 7 sine pair) and the shared 3749, 3754, 37FA, 388B, 380B,
  347A/34E3 and 424D, already native for the other entries.
- **Scripts.** Attract 0A20 = 6898 and 0B20 = 68A1, which plays sound
  18 BA 80 twice around six waits and ends; story 0A20 = 6902 and
  0B20 = 693A.
- **End.** $0000 = 1 ends the main loop. With bit $20 the driver reset at
  7E:3038 (JSR 3177) is skipped, so the host no longer sends that reset for
  operands with bit $20. C3 returns to the destination the caller staged.

`src/sequence/lavos_rise_display.c` draws it. Location 107's tiles (chipsets
$67-$6B, 640 chips), its two layer maps, BG1's late copy and palette 33
come from the ROM through `tools/extract_lavos_rise_assets.py`; all four
match the oracle's VRAM and CGRAM. GBA BG0 is SNES BG1: the Mode 2 column
offsets from BG3's table are applied by rebuilding the map, in two copies
because alternate lines carry a different fine scroll, and only when the
table, BG3's scroll or the two fine scrolls change. GBA BG1 is SNES BG2,
switched from layer 0 to layer 1 at original line 70 by the raster rows.
The SNES adds BG2 onto BG1 until 6A97 clears TS; the GBA blends BG0 and
BG1 at 16/16. INIDISP brightness scales the palette. The curtain is WIN0H
per line. The GBA shows original lines 0-68 and 73-163, the lines the
recorded demo used.

Checked against the oracle: at host frames 40, 100 and 200 the native
picture, line-mapped and cropped, is identical at 5 bits per channel to
the oracle frame two (or three) frames later, the shimmer and Lavos's
climb included.

`tools/checks/attract_native_route.py --frames 12500` now matches all 36 location
steps, so every room of the demo runs natively, through Zombor (135), 499,
432 and 496, back to the title. Room lengths in frames from the stream's
timeline (107 counts from entering 107 to 433 stepping to $76):

| Step | Original | Native |
| --- | ---: | ---: |
| Lavos rises, 107 | 332 | 337 |
| Zombor battle, 135 | 882 | 789 |
| 499 | 270 | 235 |
| 432 | 305 | 279 |
| 496 | 270 | 226 |

The rooms after 107 run shorter natively; that is not investigated yet.

Cost: the cartridge grows by 26,012 bytes (19,549,748 to 19,575,760): the
tiles as an LZ4 packet (20,480 to 15,899 bytes), the three maps (6,144
bytes), the palette and the code. EWRAM and IWRAM are unchanged; the
canvas lives in the shared render scratch, where the tiles are expanded
before it is laid out. The work happens on FF63's entry only, not on scene
entry. The story's FF23 runs the same native entry; see
[Native FF23](rom-size.md#native-ff23).

### Room timing

With every room native, the demo runs 8,216 frames against the original's
9,070 (measured by `tools/checks/attract_native_route.py` from 433's first step to
its return to step 0). Lining both machines up per room (object pcs at
$1180,x against `EventVm.threads`, battle fields as in
`tools/checks/battle_trace.py`, and screen brightness per frame) splits the
difference into three kinds.

**The original's loading, not copied.** Every room entry is black on the
SNES while its loader works with the game stopped: the field counter $0158
stands still for 22 frames entering 432, the battle loop counter $CE14 for
31-32 frames when a battle loads and for 12-13 frames twice more inside
each demo battle, while the NMI counter $007C keeps counting. The port
loads in 2-14 frames. Inside the rooms the scripts then keep the same
spacing: in 432 every object's steps come the same number of frames apart
on both machines (GBA pc = SNES pc - $180), and in 135 all of them are 35
frames earlier natively, the room's load difference. Crowded rooms (274,
165) also drift a frame every 20 or so on the SNES, the C0:5A46 object
queue running out of raster time. Neither is a game rule, so rooms in
play do not reproduce them. The demo does keep the time they take, because its
song runs through them: see [Keeping to the song](#keeping-to-the-song).

**Programmed differences, fixed.**

- *The castle battle's caster.* Record 2 queues Frog Squash in queue slot 2,
  but the original runs it as Frog ($AE91 = 1; the party is Crono, Frog,
  Robo), the tech's lead. The native demo ran it from slot 2, so Robo
  performed it and Robo's pose $10 (7 frames) replaced Frog's (52) at
  CE:2A2F `03 10`. `demo_caster` now takes the tech's lead from CC:249F
  (`battle_tech_members`). Frog Squash's damage now comes 445 frames after
  the action opens, against 449.
- *Demo battles close at once.* C1:81EC sends a demo battle straight to
  C1:83AE, before the victory scan, so defeated enemies keep standing. The
  native battle waited for each death sequence (43 frames each, five in the
  castle battle, 215 frames). `demo_close` now drops the pending deaths.
- *World-map curtain and fades.* The world scripts open and close the demo's
  world maps with the curtain: world VM op 4E calls C6:E241 (mode from the
  object's +$22 into $0350, 1 closing, 2 opening) and then C6:E27E once a
  frame (C3:000E, the C3/01E4 step). Op 4E skipped both. The port now runs
  them with the field's wipe ($0139 = 3, `iris_tick`, `wipe_registers`),
  window 2 keeping the part right of the edge. The world engine's
  brightness (C2:2105 in, C2:20A2 out) now reaches the screen outside
  vehicle mode too, so 501's fade-out shows.

Lit time per room after these changes, original against native, in frames:
501 228/228, 499 228/228, 432 274/274, 366 249/249, 27 262/262, 219
147/147, castle battle 972/909 (57 of the original's are battle-loop
stalls).

### Keeping to the song

One song plays from the demo's first room to its last, and the original's picture
fades out with it. Without the original's loading the demo came to its end 14
seconds before that place in the song: the picture went black in the middle of the
music, which played on for two seconds.

`src/core/attract_cues.c` lists the refresh, counted from the demo's start, of every
room, caption, sequence and fight. The part before it stays on its last picture until
then: black, or the still field while a fight loads, as on the SNES. The places come
from both machines' brightness per frame, with the SNES's frames turned into the
port's refreshes by where the song is (0.9914 refreshes a frame: 59.73 Hz against
60.10, and the tempo clocks). The race's black loading is also 26 refreshes shorter
before it and 9 after it (`sequence_host_race_cuts`); in play it keeps its length.

| | Before | After |
| --- | ---: | ---: |
| The demo's last picture against the original's | 734 refreshes early | same refresh |
| Rooms, captions and sequences, first picture | up to 734 early | within 4 refreshes |
| Their last picture | up to 734 early | within 10; room 274 15 early |
| Sound level over the demo's last 11 seconds, correlation | 0.31 | 0.97 |

Only the running demo asks for its cues (`attract_native_waits`), so New Game, loaded
files, fights and the race in play are unchanged: eleven checkpoints and New Game give
4,500 identical pictures each, with the same room entry times.
`tools/checks/attract_song_test.py` plays the demo from a cold start and after the file
menu.

### Field framing, shake and darkness

- *Framing.* The SNES view in the demo's rooms never follows a character: C0:99DE
  moves it for the player's own steps only, and E6 scrolls it. Until a room's
  first E6 the port followed the lead, so the Dragon Tank bridge scrolled to
  Crono, the courtroom swayed with the walk to the stand and Magus's castle cut
  9 pixels when its climb began. With `WorldState.attract_demo` set, `camera`
  shows the middle of the source view for the whole room. In play, an E6 that
  scrolls layer 0 vertically now holds both axes, and a lit room glides from the
  player's framing to the scroll's (`camera_scroll_begin`).
- *Shake.* F4 (C0:91F8) reads its direction from the low bits of `$0400`, which
  counts field frames. The port never advanced it, so no field scene shook. It
  now counts, and the shake moves BG1 and each layer the map header does not
  detach (`$1D36`). A room load clears the switch (`$01BC`).
- *Dark handoffs.* A pending FF sequence counted as an open menu page, which is
  drawn at full brightness. Room 107 is dark (`$0119` = 0) when it calls FF63,
  so the Mammon Machine showed for one frame. `special_page_lit` now lists the
  requests that keep the scene's brightness.
- *Repeating backdrops.* A layer with its own scroll (`$1D35`) gets no row
  updates (C0:9521), so it repeats what the room load copied (C0:794E). A layer
  more than 16 metatiles wide has a 64x32 tilemap holding its first 32 rows.
  Room 432's fire is 64 rows tall with art only in the first 32; the port
  scrolled into the empty half, and the background went black for a second at a
  time. `layer_row` repeats the same 32 rows. Rooms 262 and 263 have a layer of
  the same shape; narrower layers get a 32x64 tilemap and keep all their rows.

These changes, with the program ops in
[battle-scripts.md](battle-scripts.md#leaps-and-impact-shakes) and the field sword
colours, add 2,088 cartridge bytes, 32 bytes of EWRAM and 48 of IWRAM. Room entry
costs 145 to 166 more cycles in rooms 28, 173, 125 and 432 (0.06% of a frame):
the row rule and the shake switch have to be set on each load, and there is no
matching work on that path to remove. Mean render cost over 140 frames moves by
-2,300 to +1,200 cycles. The demo runs 8,249 frames against 8,247. Of the 106
checkpoint captures, 105 are identical; the Guardian's arena is now centred, as
its vertical E6 holds both axes.

### World maps

The demo's five worlds (501, 503, 498, 499, 496) now draw as on the SNES.
Each fix was found by comparing the world engine's state on both machines
(scroll registers, object scripts, CGRAM, OAM) at the same point of each
room:

- *Camera.* The demo's worlds have no party object (C2:3404), so C2's
  camera follows nothing and the era scripts pan BG1/BG2 themselves
  (op 32 and the 7849 flyover). The port forced its own camera, at 0,0,
  which showed the edge of the map as flat colour. Without a party object
  (`world_ambient_has_party`) the scripts own the scroll, the camera
  follows it, and the port's player sprite and year caption stay hidden,
  as on the SNES.
- *C2:79E0.* 1999's falling fire calls this routine to move a spark by a
  random byte times $30 (rounded). The port skipped it, 6 to 13 times per
  visit; it is now native.
- *Fixed-colour math outside the opening.* 1999 sets CGADSUB $8F with
  COLDATA $10 grey, darkening the map. The port applied world fixed-colour
  math only during the New Game opening, so 503 showed bright green. It now
  applies on every world, and is redone only when the effect, the
  brightness, the flash colour or the palette changes. 498 sets $3F with a
  zero colour, which changes nothing and is skipped: redoing it every frame
  cost 512 colours a frame and ran 498 at half speed.
- *OBJ order against priority.* The SNES ranks overlapping OBJs by OAM order
  alone. 1999's crater floor (C3:F29B, priority 0, solid) is written before
  the flames (F269, priority 3), so its pixels cut the flames' lower edge
  while the map covers the floor. The port's world rule sent every later
  entry behind the furthest one before it, so all the flames went behind
  the map. World pieces now cut each other pixel by pixel
  (`ambient_cut_piece`): a piece overlapping an earlier, further piece is
  drawn from a copy with those pixels cleared. The copy is cached by the
  piece and the layout over it, because rebuilding it every frame cost
  about 63,000 cycles a frame in 503. Other world objects, such as the
  party, still take no nearer priority than an earlier entry they overlap
  (`world_obj_order`, which now tests boxes rather than taking every earlier
  entry).
- *Black backdrop.* C2:6390 `STZ $0920` clears colour 0 after the world's
  palette DMA. The port kept the map palette's colour 0 ($21C7 in 1999),
  which showed outside the curtain and in gaps at the map's edges. It is
  now black on every world, which changes a few edge pixels of the
  prehistoric world checkpoint.
- *Fade-ins.* C2 loads every world in forced blank. In the demo, the world
  script lights it 3 or 4 frames after it starts, with op 29 (the C2:2105
  fade-in) or 501's curtain. The port lights its own arrivals, so a world
  entered during the native demo (`WorldState.attract_demo`, set while the
  demo plays) now starts black (`world_ambient_load_black`) for its script.

- *Late frames.* 1999's palette cycling redid the fixed-colour math for all
  512 colours in cartridge code, about 170,000 cycles, and two frames ran
  late. Each channel now goes through one 32-entry curve (math, clip and
  brightness together), applied only to the colours CGADSUB targets.
- *Scroll wrap.* 499 pans past the top of the map, where the scroll wraps at
  $400. The camera jumped by the whole map, and the map was redrawn whole
  (342,000 cycles, one late frame). The scripted camera now takes the
  shortest step to the scroll (`script_camera`), and each world layer's
  offset from BG1 is taken the short way, so the map streams across the wrap.
- *Closed curtain.* A finished wipe cleared its window, so one frame of the
  map showed after 503's curtain closed. The window now stays until the next
  load or wipe (`WorldState.wipe_held`); $0350/$0351 still clear as on the
  SNES.
- *Magus curtain seed.* The Magus stage's opening curtain seeded its random
  edge from the VBlank count, so its capture changed with any load time
  elsewhere. It now seeds from the field's frame count.

Lit frames per world, original against native: 501 228/228, 503 337/339,
498 280/280, 499 228/228, 496 218/217. The remaining frames are where a
fade step crosses the measuring threshold. Only the load frames run late,
in the dark. The world engine's state (object positions, scripts, random
draws) matches the SNES frame for frame in 503, the falling sparks
included. The checkpoint replay differs from the room-timing build only in
the prehistoric world's black edge pixels and the reseeded Magus curtain.

274 and 165 start their scripts six frames sooner than the original: the
field counter $0158 stays at 0 for those frames while the SNES loads, so
this is load time, not a rule.

