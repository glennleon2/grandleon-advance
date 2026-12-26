# Title and new-game opening

Power-on first shows the health and safety page (`docs/health-warning.md`),
then runs the original pendulum and assembling title before starting a
new game. The GBA executes a native title interpreter and task list, using the
USA cartridge's animation bytecode, sine table, graphics and palette jobs.
The golden pendulum swings and recedes, the clock face spirals out, the letters
slide into place, TRIGGER ripples into position, the hands flash, and the Square
copyright fades in. The original title song is `$30`.

`src/render/title_render.c` shows the original 256×224 picture 1:1 through the
240×160 screen: original columns 12-251 and lines 28-187. Nothing is scaled,
so the clock numerals and logo keep their exact pixels. The renderer uses GBA hardware only; it does not play captured frames or include
the SNES oracle in the cartridge:

- Mode 7 pendulum and clock face: the affine BG2 (GBA mode 1), with the
  original matrix and scroll. Sprites added onto it from the sub screen use
  16/16 alpha blending.
- SNES BG2 (the clock rim): a 4bpp text background loaded once.
- TRIGGER and its offset-per-tile ripple: each 8-pixel column has its own
  five tiles, 40 consecutive VRAM words, one per screen line. When a
  column's offset changes, its strip is selected from zero-padded logo
  columns in the demo's unused raster workspace. The selected strips and
  map rows go to VRAM together during VBlank.
- Sprites: OBJs in the GBA 2D layout, converted from the original OAM only
  when it changes.
- Brightness: palette scaling, which leaves the blend unit free.
- The register row is double-buffered. VBlank can repeat the previous
  frame's row while the next one is being prepared.

This port deliberately omits the original's opening copyright lines and the
"(c) 1995 SQUARE" logo; the title machine still runs them, and the renderer
hides their OAM entries (`anchorLo/Hi`, `squareLo/Hi`). In the logo's place,
"ADVANCE" is drawn on a text BG at original position (96,137), centred under
the CHRONO TRIGGER logo, 74x8 pixels, in the lettering of the SQUARE logo.
The E and the second A (the red triangle) are copied when the title
starts from the logo's own OBJ tiles (`0x11,0x12,0x53-0x56,0x5a` at original
(120,176)), as per-row column spans; the E's top and bottom bars are
lengthened by two face pixels to match the C. The SQUARE logo has no D, V, N, C or
plain A, so those five are stored as 12x8 character art in
`src/render/title_render.c`, drawn with the logo's italic slant (about one pixel per
two rows) and its edge shading. All seven use the SQUARE logo's palette (OBJ
palette 4: colour 1 silver face, colours 2-5 its darkening edge, colour 6
red) and show exactly while that logo would be, so they fade in the same way.
The letters sit at columns 0, 10, 20, 30, 41, 52 and 64. The V stands one
column closer to the D than a fixed pitch would put it, because its narrow
foot leaves an open gap below. The N stands one column further from the red
A than the closest non-touching position, the C keeps its spacing
from the N, and the E stands one column further from the C.

Once the five logo slides have reached their targets and the subtitle's
silver palette has reached its original full colours, a centred `PRESS START`
appears at LCD (94,148), spanning 52×8 pixels. It blinks for 30 title ticks
on and 30 off, disappears during the exit fade, and resets when the title
restarts. The first visible prompt is title tick 1336; tick 1335 prepares it
for the following VBlank.

The copyright's `1995` is a bitmap, rather than a complete alphabet. The
prompt extends the four-pixel strokes and grey edge pixels from its original
9 and 5 tiles into six matching capitals, using the same SQUARE palette.
It reuses the subtitle's preparation buffer, then places seven static tiles
at 444–450 and their map in screen block 11. Blinking changes only the BG3
enable bit in the VBlank register row.

The linked change adds 680 cartridge bytes and 12 EWRAM bytes, including
alignment, with unchanged IWRAM. Title initialization measures 1,655,831
cycles against 1,592,883 before the prompt. The extra work derives the letters
from the resident copyright pixels while the display is black; the observed
initialization presentation gaps stay the same. No field scene-entry work
is added. Across 1,991 compared title ticks, every pixel outside the prompt
rectangle is unchanged, and the live title retains one-VBlank presentation.
The ARM unit cartridge passes 460,513 assertions. The checkpoint replay
passes 663 checks, and all 106 checkpoint screenshots match the preceding
build.

After the title accepts input, it fades to the original fresh-game choices:
Active or Wait battle mode, followed by Crono's name (up to six characters, the DS limit). Confirming
the name starts the existing scene 271 event sequence, including the calls to
Crono and the bedroom wake-up. Active mode sets configuration
`$2990` bit `$40`; Wait clears that bit, matching original-ROM observations.

Any GBA button can skip the title after the opening copyright task enables
input, about 50 title ticks in. Left idle, the original script blocks Start
(`$6E`), queues its exit task and fades out; the fade ends at title tick 2010,
exactly as on the SNES, and the [attract demo](attract-demo.md) follows. A
button during the demo, or its end, restarts the title from the pendulum.

## Extraction and verification

`tools/extract_boot_assets.py` requires the verified USA ROM and the pinned
SNES9x oracle. It runs the original loader, finds the first live title NMI, then
extracts static data. It checks that VRAM changes only in the animation's live
offset table. Generated graphics, initialization state and reference hashes
remain under ignored `build/generated/`.

The local oracle's first live title state is power-on frame 155; this count
includes this core's loader duration. Comparing title ticks avoids depending on
another emulator's power-on timing. The seed already contains the first
original title update. Native tick zero advances it once, as the generated
reference checkpoints do.

Run:

```powershell
python tools/checks/test_boot_assets.py
python tools/checks/emulator_test.py --unit
python tools/checks/emulator_test.py
```

Seven extractor checks independently decode the emitted original 4bpp backgrounds
and objects, including tile addresses, flips, palette selectors and priority.
They reconstruct the entire original Mode 7 map from its cropped representation,
compare its texels, verify the bytecode and initialization against an unmodified
SNES boot, replay the reference checkpoints from the same cold seed, and validate
generated hashes and byte counts. Restoring the serialized seed matters: a warm
SNES reset can shorten the APU upload and reach the title several frames earlier.
The ARM test cartridge
compares native interpreter state with fourteen original-ROM checkpoints through
the pendulum, spiral, letters, hands, ripple and settled title. It also checks
input gating, fade completion and the title's idle behavior.

The interactive mGBA replay uses controller input to move through title,
battle-mode choice and name entry into the existing opening route. It checks
the original story, music, curtain interactions, house exit and Fair navigation.
Timing is measured against GBA VBlank so the animation and music continue at
their intended rate when a frame takes longer than one VBlank. Measured in
mGBA, a steady title frame takes about 60,000 cycles of title logic and
25,000-37,000 of rendering (the earlier software renderer took 83,000-290,000).
The Mode 7 to Mode 2 switch and the palette flashes take one longer frame.

mGBA captures of the cartridge at title ticks 252, 532, 982, 1282 and 1732
were compared with the original at the same window (before the copyright and
SQUARE logo were replaced). All 38,400 pixels matched within one RGB5 step at
four of them; at tick 982, mid-ripple, 98.7% did.

The queued TRIGGER strips remove the partial visible write at tick 982.
The 381 displayed samples from ticks 760–1140 match the original logo area
within one RGB5 step, including every ripple frame. Each sample presents
within one VBlank. The padded source columns borrow the demo's existing
raster storage and replace the former 7,680-byte title-column allocation.

The native title machine is adapted from the reviewed BelthasarProject snapshot
`9dcdf6261fa1b85ad282bfa82222350008633032`; its MIT notice is preserved in
`third_party/belthasar/LICENSE`. Original game data is extracted locally from
the supplied cartridge and remains separate from that source-code license.
