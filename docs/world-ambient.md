# Overworld objects, clouds and the New Game world-map opening

New Game now plays the original 1000 A.D. world-map opening before Crono's
room. The camera pans from the sea up to Leene Square under drifting clouds,
with a flock of seagulls, the Truce ferry and the Fair's fireworks. It then
fades out into scene 271 (Mother calling Crono). Ordinary visits to the 1000 A.D.
and 600 A.D. world maps show the same era-specific objects as the SNES:

- 1000 A.D.: clouds half-added over the map, seagull flocks, both ferries, and
  the water palette shimmer.
- 600 A.D.: the mist at full add with its per-line wave, and the same shimmer.

Developer checkpoints `opening` (the opening) and `1000ad-world` (outside
Crono's house) load these directly. `600ad-world` shows the mist.

## How the SNES does it (USA ROM; REA/Rizin Evidence ev_146df8af…)

Scene 0's event ends with `E0 F0 81 3F 38`. That enters world 0x1F0 at tile (0x3F,0x38)
with arrival byte `$0104 = 0x80`. The world loader (C2:2C5C) starts the era's
object script: the C6:FFE0 packet at `$7F:0400` (descriptor `d[0x16]`). It runs as an
object in slot `$0C30`. World 0 tests `$0104` bit 7 and takes the opening branch at
`046D`. That branch plays song `3D 11`, starts BG3 drift class C2:75C3, the water cycle
`0E11`, the opening script `06BC` (low slot) and the ferry `0DE3`.

`06BC` does the following:
1. Fades in (`29 06`).
2. Releases 32 seagulls (`0717`: C2:7575 position, C2:7598 velocity from C6:F640, anim
   22; C2:78A1 removes them off screen).
3. Pans with op 32: (0,-¼) for 640 frames, (-¼,-¼) for 256, a 240-frame hold,
   (-¼,+¼) for 192 and (0,+¼) for 128. During the pan it launches the Leene Square
   fireworks (`073A`, rockets `0783` with effect `3B 45 80`, bursts `07BF`).
4. Fades out (`28 06`) and runs `05 0F 01 08 08` to scene 271 at (136,144).

On the oracle, counted from the world entry frame: camera (376,336) at 39, song at 42,
fade-in complete at 133, camera (264,192) at about 1475, fade-out 1505-1589, scene
271 at 1596.

### Engine

- Objects: 64 slots of 0x40 bytes at `$0B30`. Field +0 is the class (a C2 handler),
  +3 the age, +5 the call return, +7/+9 the script pointer and +0A the wait counter.
  +0B/+0D/+0E hold the C3 animation pointer and timer. +0F holds the attributes (bits
  1-3 palette, 4-5 priority, 6 animation frozen, 7 world coordinates). +10/+11 hold
  the tile offset (bit 14: 32x32 pieces; bit 15: draw last), +12..+19 X/Y in 16.16,
  +1A..+21 the velocity, and +32 the first-visit flag. The dispatcher C2:051D visits
  slots in order; a set carry deletes the object.
- Spawns C2:048A (slots 4-63) and C2:04CD (slots 0-3) copy the parent's +5..+3F.
- Script VM C2:0F63, opcodes C2:0F91 (0x00-0x52). Handlers return the step (0 yields).
  Jump `1A` stores the target minus one; call `36` targets its operand; branches are
  signed bytes from the opcode.
- Animation C2:0E1D (C3:E000 table): 00/01/02 clear, increment or decrement an object
  byte; 03 jumps; 04 shows a frame (duration 0 holds); 05 waits; 06 queues a VRAM DMA;
  07 ends.
- Sprites: C2:0B53 keeps a list ordered by attribute bit 0, then descending Y, with
  +11 bit 7 last. C2:0D08 draws descriptor pieces as (dx, dy, chip word), 16x16
  (OBSEL 0x60), relative to `$22/$28` and wrapped at 0x600/0x400.
- Camera: `$20/$22` and `$26/$28` are the BG1/BG2 scroll, `$E3-$E9` the scroll / 8, and BG3
  is `$24/$2A`. The op 32 pan (C2:0568/066C) moves by the accumulated integer step
  and adds it to BG3 unless `$1BA7` b4, `$1BAA` b5 or `$1BAF` b2 is set.
  Drift C2:75C3 moves BG3 (-1 X every 4 frames, +1 Y every 8) plus the camera's
  per-frame step `$1BF1/$1BF3`. C2:75FD (600 A.D.) moves both axes every 4 frames and
  also shifts the wave window.
- The 600 A.D. wave (C2:7652): HDMA writes BG3HOFS per line. Word k =
  `$24 + S(p+16k)/4`, where S is C2:225E's sine (C0:F900) and p advances once
  per frame. Line L reads word `(top + L) & 63`.
- The 2300 A.D. ripple (C2:7759): HDMA writes BG3HOFS per line from `$7E:8B56`.
  Even lines hold `$24`. Odd line L holds `$24 + S(p + L/2)` at the sine's full
  strength, 255 pixels each way, and p advances by 4 a frame. 240 captured
  tables match this without exception.
- 2300 A.D.'s lightning (`$7F:0577`): the fixed colour goes to 30 on all three
  channels, 8 frames after sound `$7B`, and falls by 2 a frame. CGADSUB `$3F` adds
  it to every layer and to OBJ palettes 4-7. The year placard and the place names
  use palettes 0-3 and keep their colours. Sound `$7C` follows 32 frames after the flash ends.
- Palette cycle C2:1DD4 copies 16 colours from `$7E:C000+` (C6:FEA0 `d[0x0B]`) to
  CGRAM staging row `+32`. Fades C2:2105/20A2 step `$1D` every N frames. Sound
  goes from `$1BE8-$1BEB` to `$1E00`. Random numbers come from C0:FE00[`$1B30`++].
- Color math: CGADSUB `$46` is 0x44 in 1000 A.D. (BG3 half-added) and 0x04 in 600 A.D.
  BG3 priority mode puts the high-priority BG3 chips above every OBJ.

## The port

- `tools/extract_world_ambient.py` reads, per era: the script, BG3 chars and map
  (all low-priority chips are proven blank), the four OBJ packets, the palette and the
  cycle rows. It also reads C3:E000-FFFF, C0:FE00, C6:F640 and C0:F900. Each source was
  compared byte for byte with the oracle's VRAM/WRAM during the opening.
- `src/world/world_ambient.c` is the engine: the VM, the dispatcher, slot allocation, the
  animation program, sprite records, drift, wave, palette cycle, fades and the bird
  routines. Its registers are named in `src/world/world_registers.h` and kept in four blocks
  (direct page, location, party and vehicles, and `$0920-$1BFF`); an address in a script
  operand resolves to its register through `world_ambient_register`. Classes the port already owns (player, banner, year
  placard, overview) keep their slots but are inert. Music routines are left to
  `audio_scene`. Routines the port does not run are counted in `skipped`;
  none is reached in the opening or in the story scenes below.
- `world.c` starts the engine on every world load, feeding it the native camera
  (SNES view = GBA camera - (8,32), centred). `world_intro_begin` (called after New Game
  naming) runs the opening with `$0104 = 0x80`: the script owns the camera and
  brightness, the player and labels are hidden, and op 05 enters scene 271.
- The party's camera is BG2, which holds the land in every era. 12000 B.C.'s
  clouds are BG1, and class 7849 moves them a pixel every fourth frame whether
  or not the party walks. A camera read from BG1 would slide the land away from
  a party standing still. The SNES keeps BG2 at (792,552) for a party at
  (920,664) while BG1 drifts. There the party's OBJ attributes are $B8, not $A8
  (C2:34FF), which puts it in front of the islands.
- `render.c` shows BG3 as GBA BG3 (char block 2, screen blocks 26-27, 64x32,
  priority 0), alpha 8/8 or 16/16, and the wave through the HBlank register
  raster. Ambient OBJs go through a 24-slot 16x16 piece cache at the top of OBJ
  VRAM. BG palette rows and OBJ palettes follow the cycle. World maps now plan three
  map layers (`gba_video.build_scene(max_layers=3)`), merging BG1/BG2's high bands
  (three composite cells per era).

The ripple uses the same raster as the 600 A.D. wave. On the 2300 A.D. map it adds
31,000 cycles to a frame (median 59,100 to 90,400 of 280,896, highest 98,400), and
1,500 refreshes of walking show 1,500 pictures. With each console's shifts undone,
100 frames give one dust pattern on both, on the same lines and at the same angle. A
flash's mean brightness follows the SNES's to within a level on each of its frames.

### The time gauge

The Epoch's time gauge (`$027C` = 8) is the original screen.
`src/world/world_gauge.inc` runs C2:261D's steps: the world's fade-out script
C2:2EC1 and $12 frames, then C2:7389's objects (needle C2:6AC8, dial and
glow script C2:74B8, plane cycle C2:7504, swirl C2:6F85, seven labels
C2:7143, fade-in C2:74AE); when the needle leaves `$027C`, C2:74B3's
fade-out and $12 frames, then the world's fade-in C2:2EC4 and $11 frames
before `$027C` returns to 1. The world's objects keep their slots; while
the gauge shows, only the objects it started run (`gauge_slots`), and
closing it deletes them. The gauge's CGRAM goes into staging row 0 and the
OBJ rows; on close the world's row 0 is put back and its OBJ rows are
loaded again from the era, the Black Omen and the party, as C2:2C93 does.

The needle's corners are C2:6CC1's: C2:6F2D's three offsets turned by the
angle with C2:6F33's signed products, stored like `$1BB8-$1BBD`. The swirl
keeps +18 of C2:6F85; the matrix on SNES line y uses angle
`+18 - $384 + 4y` (C2:225A/225E, A = D, B = C).

`src/render/render_time_gauge.inc` owns VRAM while the gauge shows (`VRAM_GAUGE`):
mode 1, the plane as affine BG2 (8bpp characters, the 32x32 cells wrapping
onto the 1,024-pixel plane), the OBJs in the original 2D tile layout with
OBSEL $03's sizes, and a solid BG0 of the fixed colour (15,15,15) added to
the plane and OBJs inside window 0, the needle. Each line's matrix,
reference point and window come through the HBlank raster pages of the
time tunnel. The view is SNES x 8-247, y 28-187, which holds every OBJ the
gauge draws.

### Story scenes with lights

The era scripts play short scenes that light, darken or shake the map: the cave
lights of 600 A.D., Lavos over Tyrano Lair, Zeal's beams, fall and wreckage, the
Ocean Palace rising, the Black Omen's arrival, storm and end, and the day of Lavos.

On the SNES each light is a colour window. C3:0077 builds a circle's left and right
edge for every scanline, the routine that asked for it reshapes the table, HDMA
channels 1 and 2 feed it to the two windows, and the fixed colour is added inside.
Channel 3 can change the fixed colour's strength from line to line.

- `src/world/world_effects.inc` runs the C2 and C6 routines those scripts call. A light is
  kept as a shape, a centre, a radius and a length (`WorldLight`); no table is stored.
- `src/world/world_light.c` turns a light into its edges: disc (C2:7911), dome (C2:7981),
  oval (C6:E368, E391) and beam (C6:E498, E4BE), and gives the fixed colour's levels
  (C6:E170, E072).
- `src/render/render_world_effects.inc` draws them. While a scene has a light, the cloud
  layer holds one solid tile in the fixed colour, shown only inside WIN0 and WIN1 and
  added to the layers the SNES lights. The HBlank raster feeds the windows' edges, the
  strength and the swaying layer's scroll. Edges are built again only when a light
  changes.
- `tools/extract_world_ambient.py` adds the scenes' pictures (C6:E64A, E66F) and the
  storm's silhouette with its outline. Its gaps take the silhouette's third colour,
  which never flashes, so that nothing behind them shows through.

One thing is approximated and one is missing. Lavos's fall (C6:E072) darkens
the sky by scaling colours, where the SNES subtracts a level from each. The Epoch's
flight in the 1000 A.D. ending branch (`$1F3` bit 2) uses Mode 7 and is not drawn.

`tests/test_iris.c` checks the shapes against window tables read from SNES9x WRAM, and
`tests/test_world.c` plays twelve scenes from map load to exit and requires that no
routine is skipped. The Black Omen's end draws 72 object pieces and two growing lights;
69 of its 517 measured frames miss a refresh, where 338 did before. Every other scene
stays inside the 280,896-cycle frame except one frame of the day of Lavos, which was
late before as well.

## Verification

The normal world leader now uses the C3 miniature descriptors and the same
party-specific source tile and palette slots as the world object engine. The
leader cache is invalidated when the party changes. After 240 still frames
the leader plays A2 in every facing, as C2:35CB does: it turns to the camera
and raises its arms (see `docs/world-map-text.md`, Long idle). `tools/checks/world_leader_regression_test.py` compares all seven leaders and
four directions to source tiles and palettes, including an isolated party change.
It also samples one A2 cycle after the 240-frame wait and requires the same
camera-facing frames from all four directions.
The year placard is sized and centered using the font's advance widths;
`tools/checks/world_date_center_test.py` checks the actual rendered question-mark and
year-label pixels against the original frame artwork.

- At matched opening ages 120 and 1000, every live object (class, age, script pointer,
  position, attributes), the camera and the random index were identical between the
  GBA cartridge and the SNES oracle (`cmp_objs`-style probe through `g_world.ambient`).
  Frames at matching times match visually: camera, clouds, ferry, birds, fireworks.
- The opening reaches scene 271 at opening frame 1555, plays Mother's dialogue and
  continues into the bedroom.
- A 600 A.D. comparison now uses `fantasyanime/ctsave04-masamune.srm` slot 2,
  loaded through the original title screen. At world position (424,576), the
  SNES frame is `build/oracle/world-600-snes.png`; the native prepared state at
  the same coordinates is `build/previews/world-600-matched.png`. Both show the
  same terrain and mist layer. The two captures have independent animation
  phases and slightly different framing; this is a visual comparison, not a
  frame-exact visual comparison. A second capture loads fantasyanime ctsave01
  slot 1 at (440,216), matching the `600ad-world` preset. Comparing all 64
  C2:7652 wave words after removing the horizontal base and rotating for the
  independent phases yields zero difference in their shape. The SNES's
  CGWSEL/CGADSUB are 02/04; the GBA sets alpha blending with 16/16 coefficients
  and the mist over the map and objects. Exact phase timing and the ordering of
  ambient OBJs against the miniature party still need aligned verification.
- Field loads now stop the previous scanline DMA before rebuilding VRAM. A
  world-to-building load previously let the 600 A.D. wave restore old display
  registers during the upload, exposing a purple corrupted frame. The general
  field handoff uses `platform_video_blank`; `tools/checks/world_transition_regression_test.py`
  captures every frame of the residence and market transitions and checks for
  the reproduced flash.
- Memory: the engine runs from ROM. Each ROM helper called from `render_frame`
  costs a long-call veneer, so ambient rendering uses one entry point
  (`ambient_render`).

### Frame cost

The opening used to overrun the GBA frame. 503 of its 1,197 presented frames
took two VBlanks, so the pan stepped at irregular 4-8 VBlank intervals. That
was the visible lag and camera jitter. The object VM alone cost 107k-280k
cycles a frame. Built at `-Os`, every object byte access was a ROM call, and
an opcode averaged ~2,000 cycles. The budget left after the ~100k-cycle audio
IRQ is about 180k.

- `world_ambient.c` is built at `-O2` with inlined accessors. The running
  object is a pointer, even fields use halfword access, and the sprite list
  inserts without `memmove`. The VM now costs 17k-77k cycles.
- `ambient_sprites` culls each piece before looking up its tile and palette
  slot, so off-screen birds no longer take slots or queue uploads. Each OBJ
  palette row is looked up once per frame.

The opening now presents all 1,554 updates on consecutive VBlanks. Worst-case
work plus IRQ is 209k of the 280,896-cycle frame (it was over 400k). The
1000 A.D. and 600 A.D. maps had also dropped 19% and 31% of frames; they no
longer drop any. A per-tick checksum of the whole `WorldAmbient` state is
byte-identical to the previous engine over the full opening and over walks on
both world maps. The camera and BG3 scroll match the SNES oracle on all 1,553
overlapping opening frames. The pan steps every 4 frames. The clouds' uneven
1-then-3-frame steps, where the pan and the drift land on adjacent frames, are
original.

The headroom has since shrunk. Through the New Game path the worst frame's
work plus IRQ is 276.6k cycles under the mGBA 0.11 libretro core and 271.5k
under desktop mGBA 0.10.5 (measured through its GDB stub), against the
280,896-cycle frame. Every update still presents on consecutive VBlanks in
both, and captured frames show the whole screen moving 1 px every 4 frames
with no other shifts. Adding work to the opening's frame will bring back the
two-VBlank frames described above.

A steady 4-frame step can still look uneven on the host. A 59.73 Hz game
shown on a display that is not a multiple of 60 Hz (99 Hz, for example), or
paced by audio sync alone, holds frames for unequal numbers of refreshes, and
a slow pan makes that visible. Video sync on a 60 or 120 Hz mode, or a
variable-refresh display, shows the pan as evenly as the SNES.

## Buildings and ground that the story changes

Each era's script edits BG1 and BG2 when the map is entered, by story value and
world flag: op 07 sets a block and op 4F copies a rectangle. This is how Zenan
Bridge, the forest and shrine of 1000 A.D., the Tyrano Lair and its crater, and
the ground changes of 600 A.D. and 12000 B.C. come and go. The
port runs the same scripts, and the resulting maps equal the SNES's byte for byte
in the 125 story and flag combinations of the seven eras that stay on the overworld;
the 24 others leave for the same rooms.

`era_map_states()` in `tools/world_script_walk.py` makes those edits when the
cartridge is built, so the tiles of blocks that only a script places are stored:
12 more in 1000 A.D., 4 in 600 A.D. and 68 in 65,000,000 B.C. The Select map draws
from the same edited maps ([field-menus.md](field-menus.md#area-map)).
