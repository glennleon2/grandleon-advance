# Boss stage: 2.5D Magus fight

`src/battle/battle_stage.c` (camera, projection, raster) and the "boss stage" section of
`src/render/render.c` (VRAM, registers) show Magus's room, scene 172, as a perspective
stage while its fight runs. The reference is `Magus Battle.mp4`, an HD-2D take on
the same room. Only the picture changes: battle rules, positions and scripts keep
field coordinates.

This fight is the one exception to matching the ROM in mechanics; see `AGENTS.md`.
The Dream Devourer's fight uses the same stage code for its picture only: see
[The Dream Devourer's arena](#the-dream-devourers-arena). So do the three rooms of the fight
in 1999 A.D.: see [Lavos in 1999 A.D.](#lavos-in-1999-ad)

## What is taken from the video, and what is not

| Video | Here |
| --- | --- |
| Floor disc in perspective | Affine BG2, one row of registers per scanline by HBlank DMA0; a wider focal length flattens the ellipse |
| Walls and pillars with depth | BG2 above the floor line, verticals upright (the floor's level camera does not converge them). The map holds the full art from the middle pair's arches to the bases. The innermost pillars keep their high bases, the furthest, a cell nearer the statue, and are a cell shorter again (shaft room rows 6-13, render.c STAGE_INNER_SHAFT), their bricks behind the side candlestands |
| Statue at the back | BG1 through an opening in the wall, 1:1, at the very top of the screen, moving with the wall, hazed. The centre candlestand is redrawn at .85x at load, found by its gold |
| Flames on the floor | The room's seven at their original angles, on the rim (south open), as affine OBJs shrinking with depth, 1:1 at most |
| Pillars nearest the camera | Cells 0-1 each side on BG1 at full size, bases level with the party. Cell 2 belongs to the middle pair (with cells 6-7, under their arch) and stays on the wall |
| Characters on the floor | Upright OBJs at projected feet, in depth sizes, affine: Magus 7/8, Lucca and Frog natural, Crono 5/4 (see Pieces that meet). Magus hovers and bobs |
| Short eased moves to the actor | Three shots: wide, party, boss. The wide shot drifts slowly. Nearer things shift more in a pan. A small turn rotates the floor; the wall and statue shift as the floor's far edge does. A full orbit is not possible with a flat wall |
| Camera move at the start | Removed: the stage loads on the wide shot, straight on (12 and 6 o'clock one vertical line), and holds still for 72 frames (battle_stage.c HOLD) before any shot can pan or turn it |
| Big close-ups, long orbits | Left out: they show pixels, and a tile wall cannot orbit |

## One affine layer, two jobs

Mode 1 has a single affine layer. DMA0 streams nine words per scanline from BG2CNT
through BG2Y, so BG2 changes tile set and map at the floor line:

| Rows | BG2CNT | Tiles | Map | Wrap |
| --- | --- | --- | --- | --- |
| Above the floor line | wall | Char block 0, tiles 144-255 (past the scene's own) | Screen 4, 16 rows | On, so a pan never runs out of wall |
| Floor line and below | disc | Char block 1, up to 255 tiles | Screen 3 | Off, so past the disc shows BG1's floor |

A program's windows need WIN0H/WIN1H further down the registers, so while they run the
rows are copied into a 14-word stream. BG0 is only the effect layer, so an effect takes nothing
from the room. A windowed colour-tint layer (docs/color-tint.md) uses BG0 too, unless an effect's BG3 has it.

The statue's flames and candle posts sit in BG1 as opaque copies on the floor's nearest colour
in their palette: the backdrop behind a transparent pixel is one colour effects cannot fade.
The flames' copies are refreshed every fourth frame, since they animate.

## Staging

`stage_project` is this fight's own: the party's rows come forward of the disc centre,
far more in the middle (Crono stands at the top of the HUD, Lucca and Frog near 3 and 9
o'clock), and rows above field y 150 hover clear of the far flame. Effects
and popups use it too, so they stay on their targets.

## The disc

Built from the original map cells when the fight starts: the squashed 96x80 disc is
unflattened to 136x136 with EPX doubling, which adds no colours, so effect palette
fades still apply. It takes 249 of the 256 tiles an affine map can address. The rebuild
happens behind one blank cut.

## Flames

They were BG tiles standing on the floor. One flame is centred into a 16x16 OBJ every
fourth frame, and each position draws it with its own affine matrix, never past 1:1:
double-size OBJs cost twice the scanline's sprite time, and flames were being sliced. Matrices
are written after the OAM sort, which moves objects but not matrix slots. They take OBJ
palette 10, leaving the actors 10 palettes, and the Gato song's tile slots. Effects colour
them as BG art: fades follow their BG bank, and BLDY, which cannot pick them out from the
actors, is baked into their palette.

## Cost

`menu_cache` holds the raster pages: EWRAM has almost nothing spare, and no menu opens
during a fight. Measured in mGBA, net of VBlank. The flat row is 1800 frames, the stage row 3000. Audio takes
about 97,000 more each frame, so the true room is nearer 184,000:

| | Median net cycles | p99 | Frames over 280,896 |
| --- | --- | --- | --- |
| Flat field battle | 85,068 | 463,657 | 128 |
| Stage | 141,312 | 288,239 | 31 of 3000 |

Rows rebuild only when the camera's whole-number position changes, so the idle drift
rebuilds them a few times a second. The largest single frame (3.4M cycles flat, 3.7M
here) is an effect's own load, present in both. IWRAM has no room left, so stage code
stays in ROM.

## Known limits

- Scene 172 only. Another room needs its disc rectangle, opening and flame rows.
- A BG3 effect and its windows scroll with the arena, not the projection, so they can sit
  off target in a moved shot.
- A scaled character is several overlapping OBJs, so its art shifts slightly at their joins, and affine OBJs cost more of a scanline's sprite time.
- The walls are flat. A scanline has one scale, so a tile layer cannot recede across the
  screen. Each pillar as scaled OBJs would cost about 74 of a scanline's 1210 sprite cycles per
  32-pixel piece (roughly 450 for six pillars), and flames were already being sliced by that limit.

## Rejected: pillars as scaled sprites

Tried as a demo: six scaled OBJs in a colonnade, 162,806 median net cycles against 151,950,
222 frames over budget against 206, and the Cyclone's tile space.

## Approach and swords

The approach's script replaces the fade holding the room black with one that is not active
until its first step, 8 frames later. `fx_fade_scan` holds the old fade here so the room does
not show lit. Swords drawn before the fight get their weapon colours from `battle_field_weapons`,
which every field scene uses.

## Effects on the stage

Everything above field y 172 (Magus and every effect aimed at him) shares one transform: full
hover, the shift onto the far flame, no forward step. Effects that start on one of the room's
own flames are drawn at that flame's rim spot. Geyser (message 45) launches its ghosts from the
blue flames, one each, blending into their programmed paths over 40 frames.

Windows: the SNES has four regions (inside both windows is the fourth); the GBA has three. When
inside-both takes the outside's flags (an XOR ring, as in Magus's water spell), each line's ring
is split into two spans for WIN0 and WIN1. This fixes the solid blue fill in every fight.

## Frame budget work

- Half-plane windows walk a quotient table instead of dividing per line (bit-exact).
- Effect sheets go up a quarter-sheet a frame through a pixel table.
- The effect layer is keyed to its program and the script's restart, not the battle revision,
  which menus and gauges move: before, it was cleared and reloaded mid-spell.
- Effect map blocks are cached as finished screen words in the attract demo's raster rows
  (28 KB, unused during battle; attract_begin releases them). A hit is one DMA copy.
- usable_mask (Tech/Combo lighting, about 120,000 cycles) returns its last answer while an
  exact signature of everything it reads is unchanged.
- Window clears and copies are word-wide; quadrant writes are two words per entry.

- The command panel reads usable_mask's bits (b->usable) instead of rescanning.
- A status panel whose inputs are unchanged is copied from the HUD page on screen (36 tiles)
  instead of redrawn; text drawing is built -O2.

Left over (31 of 3000 frames, each a single frame): HUD redraws when HP or menus really change
(55,000-123,000 cycles of glyph drawing from ROM; IWRAM is full), effect starts, and lightning,
where sprites, the effect layer and window rows add up just past the line.

## Magus, pans and layers

- Magus has his own placement (`stage_project_boss`): at his post (field y 160) he hovers over
  the far flame, 2 px right of his earlier spot; his attack brings him down (y 176) to just in
  front of the 12 o'clock flame. Everything attached to him follows, at his size, which he keeps.
- Effects are drawn relative to the combatants near them, so they stay on their targets. A
  script object is placed by the centre of its frame's cells, not its origin. Windows
  and the effect layer are shifted by the target's stage offset (`stage_effect_dx/dy`).
- The boss shot pans only for a single party target, and only as far as the edge needs.
- Scaled sprites: each piece's edges are scaled about the feet and floored, with a matrix per
  piece size, so neighbouring pieces meet exactly (no seam). Matrices are given out per frame.
- Magus faces the one he attacks (SNES). His idle animation runs again now that it cannot split.
- A windowed tint uses BG0; when an effect's BG3 has BG0, there is no free layer (BG1 holds the
  statue and the near pillars), so the tint falls back to brightness inside the window.

Real pacing, audio included (`drops.py` in the session notes): the stage presents about two
frames in three on time in this fight; the flat view about seven in eight. This is the open
problem, not the cycle counts above, which leave out the ~96,000-cycle mixer.

## Frame pacing with audio

Measured as VBlanks per presented frame over 3000 fight frames, audio mixer included:
2060 on time at the start of this round, 2568 now (flat view: 2822).

- Cold helpers (load_field, gate_frame, field_layer_designation) are noinline, so they
  no longer sit inside render_frame in IWRAM: 1.75 KB freed.
- That IWRAM now holds stage_size_actors, the window line loop (fx_window_lines) and the
  half-plane window op. IWRAM is at 30,720 of 30,720 bytes.
- Depth scaling divides by table; the floor flames and the lit candle tiles are rebuilt a
  row word at a time (checked identical to the per-pixel versions).
- Lightning's windowed yellow, with no layer free on the stage, shows through a tinted
  backdrop: inside the wedges the scenery layers hide and the characters (and bolts, when
  the program asks) are added onto it. The HUD strip is kept out of the windows.
  Lightning II's radial rays can be clamped entirely onto column 0 or 255
  (SNES routine CE/EA7E). These one-pixel intervals are treated as empty before
  the stage clips the windows, so the camera cannot stretch them into yellow edge strips.

Still costly: character sprites (~24,500 a frame), circle windows (op 8B) in shadow and
water spells, and the floor-row rebuild while the camera moves (~30,000).

## Bound points are store bytes (all fights)

The script's six points are `$5DA0..$5DAB` = `$5D80[0x20..0x2B]`: bytes of the store, so a
store op (`30 20 78`) sets a point. Geyser's script places its column that way, at the
arena's (120, 168); the port kept the points in a separate array, so they stayed 0, the
program clamped them to (8, 8) and the column drew in the top-left corner, in every fight
that uses it. The points now live in the store, and the effect program clamps them in place
as CD/2436 does. Probe builds can force an enemy's next tech (`g_force_tech`: id<<16 |
message<<8 | tech; Geyser is Magus's 0x6C, message 0x2D).

On the stage, an effect that hits several targets is shifted by their centroid's staging,
so one placed on the middle of the arena stays in the middle. Geyser's ghosts each rise
from the blue flame nearest their path's start, from the centre of the flame's art (this
fight only). Its window 1, a column on a half-ellipse (shape 2, 128 px), is replaced on the
stage by a cylinder standing on the floor disc: sides on the disc's left and right edges,
foot on its front edge in perspective, grown with the program's radius (this fight only).

## Still camera and Magus's mark

The idle drift is gone: with nothing happening the camera holds straight on (12 and 6
o'clock one vertical line) and rebuilds no rows. The opening dolly no longer turns. Magus's
helmet sits about 0.7 px right of the candlestands' midpoint (BOSS_RIGHT = 3 disc units,
about 0.8 px each).

## Geyser cost, spells on Magus, the approach

Geyser, measured over its 440 frames (audio included): 229 presented late before, 208 now;
222 over 280,896 net+IRQ before, 178 now.

| Per frame, heavy phase | Before | Now |
| --- | --- | --- |
| Cylinder window | 36,000 | 12,700 |
| Circle op 8B (two logic ticks) | 17,900 | 7,200 |
| Ghost sprites | 41,000 | 19,000-22,000 |

- The cylinder's foot is a quarter-circle table walked a line at a time (approximate; this
  fight only), its edges projected again only when the camera moves, its lines written in
  three straight runs.
- Op 8B (every fight) reads each radius's rows from src/battle/battle_window_rows.h, written by
  tools/checks/gen_circle_rows.py from CD/31AA's walk (exact: checked against it for every radius,
  shape and centre; `--check` reports a stale header). Rows are stored as halfwords.
- An effect object is projected once, not once per 16x16 cell. A ghost that has finished
  rising returns at once, and rising ones read the flames' kept screen positions.
- fx_cell remembers the slot a code was last seen in (32 bytes) before scanning all 48.

Measured later on the same 440 Geyser frames: 89 late, 44 over. Fire 2's 498
frames: 67 late (97 before the row table), 33 over.

- One ghost per blue flame: a ghost takes the nearest flame no living ghost holds, or is
  not drawn; it rises straight from that flame with its path's vertical motion only, and is
  projected only to choose the flame.
- Geyser names only window 1 (for BG3), so the shared span pass is skipped and the cylinder
  writes whole lines; the program's own column (window 1's shape record) is not drawn
  either (battle_window_host_shapes). The foot stays a per-line curve on the floor circle:
  two fixed rectangles were tried and refused as too jagged.
- Dark Matter's triangles turn about Magus at half size (battle_window_model_shrink): their
  radius is about 98 px and the field above the HUD leaves 50 below him.
- Where one window lies inside the other on every line (Dark Matter's white triangle inside
  its starfield, every fight), the inner window takes inside-both's flags.
Still open: the 14-word line stream any windowed effect needs on the stage (about 6,000 more
than the 9-word one), and audio (~95,000).

Fixes found on the way:
- OAM's priority sort runs after field_registers now, which writes the stage's affine matrices
  (stage_matrices); it copies attributes 0-2 only, so the matrix words survive (the flames
  had drawn as white squares).
- background_palette (the live CGRAM page and the map's palette bindings) leaves CGRAM 24-31
  alone while an effect program's BG3 is loaded: animated room colours had been overwriting
  the effect layer's colours, which hid Geyser's column (every fight).
- Window edges at the SNES screen's own edges (0, 255) stay at ours (0, 240) whatever the
  camera offset, so a full-screen window leaves no strip at the edge in a pan.

Lightning had slipped to 182 of 482 frames late: the stage's own per-frame work had grown by
about 20,000 cycles, which pushed its heavy frames into the catch-up spiral (two logic ticks a
frame). Now 111. Same results, less work:
- background_palette compares a fully marked byte of the CGRAM page as four word pairs (all
  128 colours are marked in this room): 12,000 to 3,200 a frame.
- stage_flames rebakes the flames' and stands' colours only when their inputs change, keeps
  each flame's 2048/pa (stage_flame_lift), and hashes the stands' 64 tile words only after
  stage_lit_animate or a room tile upload: about 9,700 to 6,000.
Geyser: 87 late of 440. Fire 2: 77 of 498.

The stream's first row (stage_row0) has two pages. On a late frame the VBlank restarts the
stream from the page last presented while the next frame is still being rendered; with one
page it caught stage_registers mid-write (windows off, the non-effect blend), and the whole
screen, HUD included, flashed grey for a frame: 7 times in Geyser's first 260 displayed
frames, none after over 470.

Magus's own spells are centred on his sprite as the stage draws it: while an effect's centre is
on him (a ring drawn about his feet, or op 97's half-plane fan, which turns about (80,70)),
stage_boss_anchor moves the windows and BG3 so that centre is his feet's x and his body's
middle. Lightning 2, the Fire 2 and Ice 2 rings, and Dark Matter's spinning triangles (a 3-D object
with its origin at (128,112), on him) follow; Dark Mist's dome and Ice 2's sweep, centred on
the party, keep the target's shift. The program marks a drawn half-plane (`radial`) and the
3-D object whose triangle it drew (`model`), as the object block is not cleared between effects.
A third byte added to CtBattleProgram stopped Dark Matter's triangles drawing at all, cause not
found; the host's settings live in battle_window.c instead.

The Magus checkpoints (Boss: Magus, Magus's Lair) start at level 25 with Spekkio's magic
(global $1E0: Crono, Marle, Lucca, Frog), so the level's TP teaches techs by the ROM's costs
(Lightning 2, Fire 2, Water 2), and Frog holds the Grandleon ($2769). tools/checks/boss_checkpoints.py
keeps this in PREP.

The approach: as its last flames light, the scene puts a colour cycle in the slot of the fade
holding the room black for one frame before the new fade. The port reapplies fades from the
source palette, so that frame showed the room fully lit; the held fade now covers it (the
SNES's CGRAM simply stays faded). The slow fade in is FD/E39C's: a step of 8 every 12 frames
(rate byte 12; the routine steps when its counter reaches the rate), 31 steps, 372 frames,
as on the SNES. Crono's walk: the scene starts from Magus's talk function (A), not on touch.
Holding a direction into him walks in place until then (C0/A171 walks from intent when
blocked); the walk stops on the frame control is taken, and after the script's walk-up.

## The opening and Magus's appearance

- The fight's opening cut (backdrop while VRAM is rebuilt) was 77 frames: floor 23, wall 50.
  The wall decodes its source columns once into an 8bpp image and finds equal tiles by a hash
  of their words; the floor builds one cell row at a time with each row's circle span. Both are
  -O2. About 34 frames now (floor ~19); VRAM after the load is byte-identical to before.
- The camera then starts overhead (disc 96x80 px where the field had it: depth 397,
  k = 80(d^2-68^2)/136) and tilts into the wide shot over 72 frames. Floor rows past the
  reciprocal table divide; that happens only in the opening.
- Magus (stage size 0, his alone) is drawn at .9x.
- In the approach, Magus appears (frame ~848 of the Boss: Magus checkpoint) with his palette row
  lit, and his darkening ramp steps 5 frames later, while the room's held fade covers BG
  colours only. While that held fade is black, a non-party OBJ palette whose row still holds its
  source colours takes the held fade too, until such a row's colours first change.
- The side candlestands stay full size: shrinking them needs either more OBJ tiles and a matrix
  or a per-animation-frame software rescale, which costs more than it shows.

## Curtain, Magus's idle, the centre stand's flames

- The opening uses the attract demo's curtain (C3/01E4; the field's FF92-95 wipe,
  field_wipe_step): it closes over the field from the right as the fight starts, the stage
  loads behind the closed curtain (both show the backdrop), and it opens from the left over the
  stage while the camera tilts. Each runs at most 32 frames and stops once every edge is at its
  end. On the stage its WIN0 lines go through the 14-word row stream, as an effect's windows do.
  The edges reuse the iris scratch (idle in a fight).
- Magus's cape flutters while his body holds still. In the ROM his two idle poses differ only
  in the cape (and, facing sideways, a lock of hair). Drawn at 0.9 of his size, poses packed
  into different OBJ shapes lose different art rows, which made the loop flicker across his
  belt. The extractor therefore cuts both poses of a facing into the same pieces
  (`STAGE_SCALED_SPRITES`, `shared_cuts` in `tools/gba_video.py`), so the body scales alike in
  both, and he runs the ROM's idle loop: 20 frames a pose, held during an action.
  Magus checkpoint, 1,500 video frames of `stage_pacing.py`: 1,499 updates, one late, with the
  held pose and with the loop; median render 77,474 against 77,478 cycles.
- `stage_point` runs from the cartridge. In the battle work bank it was called through
  `field_to_screen` while the window code held the bank, which hung the fight 82 updates in.
- The centre stand's redraw marked its pixels by colour (gold); the flames' orange tips failed
  that test and stayed behind. Orange pixels touching the gold from above or beside now go with
  the stand, so all three candles keep their flame tips.

## Slowdowns and torn frames

Measured with the timing probes (g_frame_costs, per-function stamps) on Magus's own spells. A
frame is late when work plus the VBlank interrupt passes 280,896 cycles; the interrupt is
mostly the audio mixer, 89,000-104,000 a frame (mix 47-63k, sequencer tick 16k, echo and
output 22k), which leaves about 175,000 for the game.

- Every page the HBlank stream reads is now double-buffered: the first row (stage_row0), the
  raster rows and the 14-word wide stream (two pages each, tagged with the camera build and
  BG0/BG1 scroll they hold). A late frame's VBlank restarts the stream from the page last
  presented, so a frame never shows another's half: the single first row had flashed Geyser's
  whole screen grey (windows off), and the wide stream mixed two frames' window edges in
  Lightning's wedges below a scanline.
- flush_palette maps every colour once, in IWRAM, through the composed curves of its span
  (brightness and F1's colour, each program fade, the tint; fx_palette_plan, tables in the
  stage's scratch at menu_cache word 1024), and keeps the plan while the fades do not change.
  Dark Matter's three fades: 52,000 to 18,000 a frame; palettes byte-identical every frame.
  Field fades (map bindings) and the scripted-loss rows keep fx_fade_apply's loops.
- A new scroll (Dark Matter's shake) patches the two scroll words per line instead of copying
  the 160-line wide stream again: stage_registers 42,000 to 11,000.
- Op 97's half-plane (Barrier change, Lightning) writes a line's span as one halfword in one
  loop (checked against the old loop for all 256 angles); window edges are read a line a
  word; the nesting test reads only the lines on screen, in IWRAM (Thumb).

Late frames, same inputs: Dark Matter 447 to 283 of 560; the unforced fight 669 to 620 of
4000. Barrier change's heavy phase (the candles flaring) is still about 5,000 over: fan,
window conversion and the stage's own ~120,000 a frame. What is left is structural: the
actors (~50,000 a frame, stage_size_actors and stage_flames included) and the audio mixer.

The audio mixer was profiled (Magus's song, $28) for cuts that keep its output bit for bit:
its sample loops (~42,000) and echo (~17,000) are already hand-scheduled ARM in IWRAM, and
what is left (merging echo and output, trimming the per-tick voice work) is about 5%. Its
cost is the voices and the echo themselves; nothing was changed.

## The near pillars' arch springing

Seen only in a pan: beside each near pillar, the springing of the arch (BG1 cells 30-31, its
mirror 62-63) stepped up a pixel at its outer cell. The room's art in cell 31 stands a pixel
higher than cell 30's and the capital's, but its bottom border (y 83) is level with them. So
only the band moves: cell 31's rows 7-8 and row 9's first line are redrawn a pixel lower, taking
up the blank line above the border, into the stage's last BG1 tiles (STAGE_SHIFT_FIRST, after
the lit candles, whose slots now stop there; 22 of 28 used), padded with the room's dark fill.
The last of those tiles is cell 30's row 8 with its top-right pixel cleared: that pixel was the
step up to cell 31's old band and would stand alone above the lowered one. Cell 62/63 use the
same tiles flipped.

Also at the furthest pans, at the screen's top: the middle pairs' arch, where it comes down
into the outer pillar (wall x 222-223, and x 16-17 mirrored), stepped in over the wall's first
row. In the room that edge meets the near pillar's arch; here the near pillars stand elsewhere.
stage_build_wall copies those two columns' next eight lines up into the first row, so the
moulding runs straight to the top.

## The stage's IWRAM bank

While the stage is up its code runs from a fifth IWRAM bank, PLATFORM_BANK_STAGE
(`.fast_stage` in gba.ld; render.c STAGE_HOT), in the window the field, sequence, recorded and
Lavos banks share. The main loop first asks render_stage_frame_ready, which lives in the
cartridge outside every bank, and only then selects a bank: the stage's for
stage_render_frame (render_frame's path for a fight on the stage), otherwise the field's.
A frame that is not the stage's (a menu, a warp, naming, the fight ending) therefore loads
no stage code; the field bank's render_frame draws it, releasing the stage.
render_frame never draws the stage: on the frame stage_update loads it, it shows the backdrop
(as the load's cut does) and returns.

- In the bank: stage_render_frame, stage_size_actors (moved from resident IWRAM), stage_flames,
  stage_registers, stage_wide, stage_matrices, stage_geyser_window, and the stage's copies of
  battle_script_effects and fx_window_registers (the body is shared, always inlined; every other
  fight keeps the cartridge copy). Only code that runs while the bank is loaded may go there;
  NOCROSSREFS makes the linker refuse a call into another bank.
- The bank is 7,368 bytes; the Epoch crash's bank (7,432) sets the window's size. The stage
  writes its HUD text with the shared `.work_window` glyph writer, as every other fight does.
  IWRAM is 30,680 of 30,720.
- The effect layer's map blocks (fx_bg_upload) are queued for VBlank instead of copied at once
  mid-frame, as the SNES uploads them: the screen had shown a new block below the scanline and
  the old above it, cutting Lightning's bolts along a line.

- Ablation builds (one piece compiled out at a time) put Barrier change's heavy phase in
  field_registers: the window line conversion about 19,000 cycles a frame (its windows are an
  XOR ring, mode 2), stage_registers about 7,000, fx_bg_registers about 3,700. The line
  conversion keeps a line's four edges in registers (two-element arrays had gone through the
  stack) and clears the lines past the SNES screen without a test per line. It is too big for
  resident IWRAM now, so it has two copies, one in the field bank (every other fight) and one in
  the stage bank; the shared fx_window_registers body is handed its own bank's copy, as
  NOCROSSREFS requires.

Late frames, same inputs (session start, before the bank, now): the unforced fight 669, 620,
507 of 4000; Dark Matter 447, 283, 259 of 560; Geyser 240 before the bank, 220 now, of 983
updates. Barrier change's casts: 141/137/122, 107/74/63, 132/145/139, 126/114/53. Its heavy
phase sits at about the frame budget (280,700 of 280,896 median), so the casts with more sound
effects playing still drop frames. IWRAM 30,496 of 30,720.

## The loss cutscene keeps the party down

A loss here continues the room's script ($2A1F bit 0x20; the script reads $7F01EC and runs
the loss branch at body 0x3F6, which animates only Magus). battle_finish restored every
actor's pre-battle field state, so the party stood up for it. In this fight only, a party
member who is down at the end of a lost battle keeps the collapsed battle pose (animation,
held mode and facing) through that restore. Checked by losing with every sheet poked to 1 HP.

## Circle windows past the SNES screen

CD/31FE clamps every shape row (op 8B) to 0-255, and the window conversion pinned an edge at
0 or 255 to the GBA screen's edge. Panned, the SNES limit lies inside the stage's view, so a
growing circle (Barrier change's XOR ring) kept its curve up to the old limit and then jumped
to the screen edge on the rows past it, which read as a second circle growing from there.
battle_window_true_edges recomputes those rows' true ends from the shape each buffer was
drawn with (kept per buffer, and carried with op B2's copy from the shown buffer), checked
against the stored bytes; the stage's copy of the line conversion uses them
(stage_true_edges, in stage scratch between the fade plan and the raster rows). Every other
fight keeps the pin. Checked with Barrier change (fire) at a pan of 40 either way.

The opening's still frames rebuild no raster rows (the tilt had rebuilt them every frame);
no later per-frame work was found that could be computed ahead in them.

## The stack and the stage's code bank

The application stack is 1,536 bytes (`$03007800-$03007E00`, startup.s) and the IWRAM code
banks lie directly below it. The stage's bank is the largest and ends 64 bytes under the
stack's floor, so anything that overruns the stack writes into the stage's code, and the next
stage frame runs it. The fight froze this way in two places:

- A party member walking to Magus for a melee hit (script op 18). The walk router kept three
  256-byte grids and two 256-byte frontiers on the stack five calls deep and reached 1,988
  bytes. It now keeps one static grid and one queue (battle_script.c, walk_route), and the
  walk's first step no longer floods the route twice.
- The stage's own load. stage_build_floor kept three per-row tables, 880 bytes, under
  render_frame. The source row, the source column and each row's half-width are now stepped
  as they are needed, with the same integer results.

Two more frames on the fight's paths were cut for margin: item_mask copied eleven combatants'
stats (696 bytes) where only the three party seats can be targets, and the actor sort's three
arrays were words (768 bytes) where a byte, a halfword and a word hold their values (448).

world_tick reserved the shop page's 512-byte item list in its own 608-byte frame on every
call, under every battle and event call it makes. The Lavos fight's exit then left 0 bytes
(the event chain world_tick, event_tick, step, event_enter, with the VBlank handler's audio
mix on top), and this fight 28. The page is now its own function (world.c,
world_shop_tick), so the list takes stack only while the shop is open. Measured with
`stage_pacing.py`: Lavos (boss-lavos-ocean-palace, 900 frames) 0 to 488 bytes left, Magus
(boss-magus, 4,000 frames) 28 to 252.

`tools/checks/stage_pacing.py` reports the stack's low-water mark (startup.s paints the stack) and
compares the loaded stage bank with its cartridge image every frame; it exits non-zero when
the bank differs. On the unforced fight over 6,000 video frames: before, the bank was
overwritten at video frame 98 of the fight and the game stopped presenting; now the bank is
intact and the stack keeps 180 bytes. Frames still late in that run: 807 of 5,181 updates.

The stage's opening is the same once it settles (the last 200 presented frames of a
4,700-frame run equal a cartridge from before the floor change). During the opening tilt 39
frames differ: the load takes a different number of frames, so the tilt meets the flames'
animation at another phase.

The largest frames left on these paths (`-fstack-usage`): actors 448, battle_script_bg3 552,
fx_palette_plan 448, stage_size_actors 400, world_tick 352, walk_next 312, main 200. The
1000 A.D. world map still touches the stack's floor in the world replay
(`tools/checks/world_engine_replay.py`); no bank is overwritten there because the field bank ends
480 bytes lower, but it has no margin.

## Window and shake cost on the stage

Profiled with `tools/checks/stage_pacing.py` and stamps around the stages of field_registers. The
frames that ran late were almost all windowed spell phases, and nearly all of their extra
cost was in two places, neither of them drawing anything new:

- **True edges nobody could see.** stage_true_edges walked every shape row of both windows
  each frame (50,000-70,000 cycles) to find the true ends of rows CD/31FE had clamped at
  column 0 or 255. The view shows SNES columns ox to ox+239; while it lies inside the SNES
  screen (0 <= ox <= 16) a true end is off the view on its side and clips to the edge the
  pin already gives. The pass now returns at once in that case, which is every frame of a
  spell cast with the camera near its centre. Outside it, a shape whose widest row stays
  inside the SNES screen is skipped, and the row walk is inline (battle_window.c).
- **A shake rebuilt the room.** Any change of an effect's shake set the camera's moved flag:
  161 perspective rows rebuilt (about 30,000) and both wide pages copied whole (about 35,000
  each). A shake only adds a constant to each row's reference point, so the other rows page
  takes the difference (stage_shake_rows: whole pixels on the wall, the shake turned by the
  camera's angle on the floor, the words stage_build_rows would write) and the wide page
  copies those two words a line.

Per frame in the heavy phases, before and after:

| Phase (enemy script selector) | Window stage | Rows and stream |
| --- | --- | --- |
| Selector 6A, shaking | 65,000-78,000 to 18,000-19,500 | 77,000 to 29,000 |
| Selector 9D, ring past the screen | 86,000 to 21,700 | 5,800 (unchanged) |
| Selector 9E | 64,000 to 18,200 | 5,900 (unchanged) |

The unforced fight over 6,000 video frames: 807 late of 5,181 updates before, 633 of 5,357
now; frames over the 280,896 budget 677 to 444. These changes, and the two below, were
proved with a self-check build (see "Proving a stage change"); frame comparisons cannot
prove them.

What is left is spread thin. The baseline stage frame is about 95,000-100,000 cycles of
render (set-up 11,000-14,000, HUD and popups 9,500, actors 26,500, sizing and flames 20,000,
palette and registers 15,000-25,000) and 28,000 of logic, beside the mixer's 90,000-110,000.
Of the 444 frames still over budget, 196 are over by less than 20,000.

## The row builder: locals, not IWRAM

stage_registers costs about 30,000 cycles on a frame the camera moves, which looked like the
row builder. Timed alone, stage_build_rows was 24,400 of it, and most of that was reloads:
every store to the rows (EWRAM) may alias the camera, so read through its pointer the
compiler fetched about ten camera fields from EWRAM again on each of the 161 rows. It now
reads them into locals first; the arithmetic is the same.

Moving it into the stage bank as ARM was tried, with fx_window_registers_stage's set-up
(1,872 bytes) moved out to make room, and measured over the same 6,000-frame fight:

| Median cycles | Before | Locals, bank as it was | Locals, row builder in the bank |
| --- | --- | --- | --- |
| stage_registers, camera moving | 31,551 | 28,716 | 25,247 |
| Window stage, heavy windowed phases | 18,129-21,705 | unchanged | +600 to +1,100 |
| Window stage, every other frame | 331-428 | unchanged | +50 to +100 |

The frames that run late are the windowed phases, and in the two most-late ones (enemy
selector 6A while it shakes) stage_registers is 28,900 in all three builds: there it is the
shake path (the rows page patched, its scroll words rewritten, the wide page's four words a
line), not a rebuild. Camera-move frames are rarely late (5 of 164 in the plain move phase).
So the bank move would have saved 3,500 cycles where they are not needed and cost up to
1,100 where they are; it was not kept.

## A shake under an effect's windows leaves the rows page alone

While an effect's windows are on, the screen reads the wide page, not the rows page. The
rows page is now left at its old shake and scroll on those frames: the wide page moves its
own reference points by the shake's difference (stage_shake_lines over its 14-word lines)
and rewrites its own scroll words, and line 0 (the first raster row) takes its reference
points from a corrected copy of the rows page's first line (stage_row0_shake). A wide page
copied from a rows page that is behind records that page's shake and scroll, so the patch
that follows brings it up to date. The rows page catches up on the first frame without
windows, through the path that already did that work (stage_shake_page). The bookkeeping
sits in the cartridge (stage_wide_patch); the bank is 8,288 bytes, 56 free.

Measured on the same 6,000-frame fight, median cycles:

| | Before | After |
| --- | --- | --- |
| stage_registers, selector 6A shaking (two phases) | 28,920 / 28,839 | 19,773 / 19,687 |
| Net work, the same phases | 198,588 / 184,384 | 191,912 / 176,532 |
| stage_registers, every other frame | 1,824-6,303 | +24 to +52 |

Late frames 627 to 613 of about 5,370 updates; over budget 447 to 428.

## Fire barrier change: a faster ring and half the explosions

A redesign for this fight only. Magus's fire barrier change (enemy script 9D, effect
program 1C, "Barrier change / Only Fire damages") was the slowest part of its phase: its
ring is two circle windows grown by op 89 (radius +2 each, every other frame) over 62
passes, and each frame's window work (about 22,000 cycles) and the program's circle
drawing (7,700 growing to 23,900 as the circle widens) made most of its 128 ring frames
late. After the ring the program shows 12 BG3 blocks of explosions, 6 frames each, 29
explosion places in all; each new block cost the stage frame a decode and a cartridge
conversion, a 180,000-220,000-cycle frame every 7 frames.

- **Ring.** `battle.c` sets `CtBattleProgram.fast_steps` when the scene is 172 and the
  program is 1C. Each op 89 then runs twice and each op 83 loop half its passes (rounded
  up), so the circles reach the same radius, 124, in 31 passes: the ring takes about 62
  frames instead of 124. Every other effect leaves `fast_steps` at 0.
- **Explosions.** Each explosion is a 2x2 group of map entries. Before a block of
  program 1C is converted on the stage, `fx_thin_explosions` claims the groups in
  reading order (the first unclaimed entry is always a group's top-left) and clears
  those whose top-left (row + column) is odd: 15 of the 29 places stay, spread over the
  whole screen as before, and an explosion keeps or loses its place in every block, so
  none flickers.
- **Explosion blocks.** The stage frame now also decodes the next block ahead
  (`fx_bg_prefetch`, with the cartridge `fx_bg_words`), in the scanlines a frame has to
  spare; the stage bank grew by 24 bytes for the call (8,232).

Measured with the same inputs over 4,000 frames, the fire barrier change's own commits:
46 late of 489 before, 30 of 427 after; its frames with an effect window 128 to 66.

## Shadow barrier change: the target in negative

A redesign for this fight only. Magus's shadow barrier change (enemy script 6A, effect
program 21) ends with a pale circle swelling over one party member. While that circle is
up, the member shows in negative, as his ice and fire spells tint theirs: every colour
channel c becomes 31 - c. The circle's span is the program's colour math: its op 93
turns CGADSUB on as the circle starts and the program clears it as the circle ends
(about 220 frames in the measured run). `stage_negative_scan` (stage frame, before the
actors) takes the script's primary target, a party seat; `obj_palette` then gives that
member's sprite the inverted colours as a third sprite-palette effect beside the hit
flash and the dissolve, with its own revision (64), so the palette cache never mixes them.
A hit flash still shows over it. IWRAM: `obj_palette` grew 48 bytes, the stage bank 24.

## Party techs on the stage

Each party tech and combo cast once on the boss-magus checkpoint (Magus acting as usual):

| Action | Frames | Late |
| --- | ---: | ---: |
| Cyclone (Crono) | 323 | 86-95 |
| Wind Slash (Crono) | 186 | 8 |
| Flamethrower, Hypnowave (Lucca) | 213-246 | 2 |
| Fire (Lucca) | 316 | 9 |
| Slurp, Slurp Slash, Water (Frog) | 186-407 | 1-14 |
| Fire Whirl (Crono, Lucca) | 435 | 235 |
| X-Strike (Crono, Frog) | 236 | 95 |

The slow ones all move Crono around the arena. On their late frames (medians, Cyclone /
Fire Whirl): the room's rows 33,500 / 30,100 (the camera follows the spinning Crono, so
`stage_registers` rebuilds the perspective rows each frame), actors 43,800 / 45,000
against 26,600 in a quiet frame, their sizing and the flames 27,300 / 24,000, and the
palette pass 17,500 / 18,100; render 151,000 in all against about 100,000.

## Camera and shake, cheaper

A redesign for this fight only (`battle_stage.c`, `render_stage.inc`):

- **Party shots follow the starting seat.** The camera takes the acting member's
  starting field position (`CtBattleUnit.saved`) for its turn. This keeps the room's
  161 rows stable as the member moves during a tech such as Cyclone. A basic Attack
  from a side seat also pans by one tenth of its floor offset, half the previous
  party pan. The center seat and techs retain a centered pan target.
- **The camera settles every other frame.** The eased place still moves every frame,
  but the camera's whole-unit values (whose change rebuilds the rows, about 30,000
  cycles) are taken on even frames only.
- **Shake at half strength, taken every other frame.** The program's shake is halved but
  never below a pixel in its direction, and a new value is held for a second frame, except
  that a shake starting or stopping is taken at once. Each change re-patches the rows page
  (about 20,000 cycles). Magus's ice and fire barrier attacks arm no shake.

One cast each, same checkpoint and inputs:

| Action | Late before | Late after |
| --- | ---: | ---: |
| Cyclone | 86-95 | 40 |
| Fire Whirl | 235 | 222 |
| X-Strike | 95 | 88 |

Fire Whirl's and X-Strike's late frames are their own effect windows (19,000-20,000
cycles of `fx_window_registers_stage` against about 6,000 of `stage_registers`), and the
spell phases' late counts did not move: there too the windows, not the shake, carry the
cost.

## Effects on the combatants where the stage draws them

A window effect is drawn in arena coordinates and moved as one piece by its target's
staging (`stage_effect_dx/dy`). Shapes that run between combatants could not follow: X-Strike's
trails run from Frog's and Crono's places to Magus, and the stage draws each combatant at
its own depth (Magus hovering at the far flame, the middle member stepped forward), so the
trails crossed below Magus. On the stage the effect program now draws from a copy of the
script's six points, each moved (`stage_map_points`, through `battle_script_point_map`) to
the arena point that the target's shift carries to where `field_to_screen` places it: at
the combatant it belongs to, staged. The target's own point maps to itself. The script's
stored points are untouched.

`stage_boss_anchor` can re-centre a Magus effect on his drawn sprite when one of its
shapes is close to him. Shadow barrier keeps the marked party member as the dome's
anchor. The dome is window 1 and keeps its size as it goes. Window 2, a second circle,
travels 48 pixels toward the member and cuts the dome away from the top, so what is left
is a crescent with a concave upper edge. The stage draws both windows as the program
leaves them. The script controls when they and the target's inverted colors end.

The staged dome keeps the marked member at its horizontal center in all three
seats. The center-seat cast and Lightning II both completed without a late commit.

`field_to_screen` places a point by the combatant within 64 arena pixels of it. A script
object's origin is its frame's top-left corner, so a large frame was placed by whoever stood
nearest that corner. Water's 64x64 burst on Magus has its corner at (88,111) and its centre
at (120,143). The corner is 81 pixels from Magus's feet at (120,160), so it took the bare
floor projection and the burst fell on Crono below him. Sword Stream's burst did the same.
On the stage the object is now placed by the centre of its cells' box. The cells keep their
offsets from the origin, so the sprite stays rigid.

Player techs aimed at Magus place travelling objects along their original
slide. The renderer blends the projected launch and landing positions with the
dominant-axis progress already stored by CF/F503. It uses the casting party's
home points so a caster who jumps after release cannot pull the projectile along.
Flying objects keep the script's hop height and sprite offsets, and party techs
pass through the room flames' coordinates without adopting their rim positions.
Napalm's grenade uses CE/16E0 and Sword Stream's bubble uses CE/3D96.

In the Magus checkpoint, the largest one-frame move during flight fell from
47.4 to 4.5 pixels for Napalm, 39.9 to 2.8 for Sword Stream, and 18.1 to 4.5
for Water. The stage gathers its combatant anchors in one pass and computes a
centroid only for actions with multiple targets. Across 4,446 updates of ten
casts, late commits dropped from ten to nine, all during Delta Storm. The median
render cost fell by 447 cycles for Napalm, 987 for Sword Stream, and 318 for
Water. Both controller replays committed all 4,000 frames on time. The cartridge
added 1,192 bytes with the same RAM allocations. All 106 checkpoint captures
matched pixel for pixel.

Magus's techs that change his barrier first record him as their victim; the member they
then strike is the script's primary target (`role[3]`), and the stage aims his effects at
that member.

## The boss shot keeps the party whole

The boss shot moves closer than the wide shot (dist 206 against 220), turns 10 units to
one side and pans toward the member Magus strikes. A pan of -20, as Lucca at 9 o'clock would
ask for, runs Frog's sprite past the screen's edge. The shot therefore works out its final
pan before it moves, from the party's home seats, so that every member stays 24 pixels from
both edges. It aims at the struck member's home seat, not the live position, so a hit's
recoil does not shake the pan.

The camera gathers speed, cruises, and slows as it nears its target (`ease`). Between actions
it rests on the last shot for 16 frames before it starts home. Over 6,000 frames at three
input rates, the largest move of a seat on screen in one step is 2-3 pixels, and moves of 3
pixels or more number 0-7.

Effects that invert the colours keep their half blend on the stage. `fx_invert_colours`,
which finishes that look elsewhere, does not run here, and a full blend would show a solid
shape in place of Magus's barrier dome.

## Proving a stage change

Frames cannot prove a change to this stage. Its camera, flames and fades advance once per
presented frame, not per logic update, so when one build is late on a frame the other is
not, the same update shows the camera a step apart. Even with inputs keyed to the update
counter, two builds of different speed show different frames from the first late frame on.
(`tools/checks/world_engine_replay.py --only boss-magus` does not reach the fight at all: its random
inputs disturb the checkpoint's walk-in.)

The changes above were proved by a self-check build instead (a patch applied to a copy of
the tree, not kept in it): after stage_registers, every frame, it rebuilds the rows from scratch with the
row builder as it was before any of these changes, and compares every word the screen reads
(row 0's control and reference words; on each of the 160 lines the control, scroll, matrix
and reference words, from the rows page or the wide page, whichever the raster names). After
the window conversion it runs the conversion again with the true edges computed, and
compares every line. Over the unforced fight (6,000 frames with A presses, and 6,000 updates
of seeded keyed input) and 3,000 frames with Geyser forced: no mismatch, on 3,902-4,041 rows
frames, 304-600 window frames, 82-230 frames where the skip left out true edges that existed,
and 208 frames shown while the rows page was behind.

## Delta Storm palette

FD/E39C writes each record from the base palette. Delta Storm's darkening
overwrites the arena flash, and D1/8088 overwrites the first BG3 palette with
the triangle fade. D1/8097 and D1/80A7 reload both BG3 palettes. The Magus
stage selects the owning record for each range before building the existing
palette tables. The camera, sprite placement and window raster follow the
same path throughout the cast.

At the matching triangle pose (SNES frame 497, GBA action capture 476),
both BG3 palette rows match the SNES words, including `7FFE 722E 55AE` for
the lavender triangle. The cast finishes in 891 updates with zero late
commits. Median render cost is 92,644 cycles and the peak is 172,834 cycles
(previously 93,537 and 172,760). Across the 18-action timing matrix all
11,535 updates commit on time. The other 17 actions match the earlier
framebuffers. The cartridge adds 288 bytes without changing RAM allocations.
On the unforced Magus replay, all 81 late commits among 4,000 video frames
occur at the same frames as before. Of the 106 checkpoint captures, 105
match directly. The Magus difference follows the seeded curtain edge.
Frames 50 to 53 after that capture match pixel for pixel once it clears.
Evidence is in `build/tint-speed-current/magus-delta-final/`.

## Delta Storm frame pacing

The opaque candle tiles share their unmirrored copy. BG1's tilemap applies
each cell's original flips. For a tile with one animation writer, the stage
reads the last committed animation phase and reuses the opaque tile it
prepared for that phase. The cache fits in the first 3,696 bytes of the
existing stage scratch below the effect edges, and builds each entry on first
use. A stage fade with one colour curve can copy it straight into the palette
plan when brightness and fixed colour are both neutral.

Delta Storm went from nine late commits to zero over 891 updates. Median
render work fell from 91,699 to 89,454 cycles. Casts delayed by one, three, or
seven updates each still have one late commit during effect setup. The
rotating windows commit on time at all four tested timings. BG1 tile indices
and flips normalize to the same pixels on all 891 updates of the first cast.
The cartridge adds 288 bytes and leaves RAM and overlay allocations unchanged.

The stage queues animated opaque candle tiles and the candlestick sprites for
VBlank so any displayed frame uses one tile phase from top to bottom. The
opaque copies use the source tile's queued phase. Delta Storm leaves a marked
live CGRAM backdrop to the room palette update, avoiding a palette rebuild
when the intervening haze write would be overwritten before presentation.
The hidden effect sheet waits for enough time to prepare the camera raster
during the script's lead-in. The standard replay and inputs delayed by one,
three, and seven updates each committed all 891 frames on time. Median render
cost for the standard replay fell from 90,403 to 76,568 cycles. Two builds
with different render timing produced identical Delta Storm framebuffers
with the queued candle uploads. The cartridge adds 96 bytes and uses the
existing stage scratch for the queued sprite tiles.

## Basic Attack pan timing

The Magus checkpoint's center Attack kept a zero pan, and the two side seats
settled at −8 and +7 floor pixels on the standard cartridge. All 474 basic
Attack updates, both controller replays totaling 9,000 video frames, and all
11,535 updates of the 18-action matrix committed on time. Delaying tech input
by 1, 3, or 7 updates produced the same existing late commits in Fire Whirl and
Delta Storm as the centered camera build. The Delta Storm reference frame and
all 106 checkpoint captures matched pixel for pixel. The change adds 32 ROM
bytes with the same RAM and overlay allocations.

An additional 2,516 updates of Cyclone, X-Strike, Flare, Water II, Fire Sword II,
and Sword Stream committed on time in the Magus checkpoint. The full-distance
comparison also completed both replays on time. Half distance lowered median
action render cost by 32 and 40 cycles in the two replays, respectively.

## The music before the fight

Magus's theme (song 28) opens on wind and swells into its main part about 24 seconds in.
On the SNES his first pose, wrapped in his cape after "The black wind begins to blow", comes
as it swells, and his flourish after "If you're prepared for the void!" comes just after the
main part enters. The script plays both with effect `0A`, so its frame measures them.
Nothing in the script waits for the music: the lengths of the pages alone set the timing.

The DS holds (192 and 256 frames, against 90 and 120) made both poses late. Messages 5A-5C
now use the SNES holds, and "Very well." follows the black winds in one window. The last
hold of 5B and that of 5C are one 15-frame unit longer than on the SNES, since the DS lines
are shorter (`timing` in `data/dialogue-restorations.json`).

The Config text speed also moved the poses, by about 160 frames each way. In this scene a pause
therefore makes up the difference (`dialogue_hold_frames` in `src/render/render_window.inc`), and
timed pages last as long as at Normal.

| Frames after song 28 is requested | SNES | DS holds | Now |
| --- | --- | --- | --- |
| Main part of the theme enters | 1,488 | 1,437 | 1,437 |
| First pose | 1,241 | 1,630 | 1,192 |
| Flourish | 1,517 | 1,986 | 1,460 |
| Flourish, after the main part | +29 | +549 | +23 |

The theme enters 51 frames sooner on the GBA because the SNES first loads the song's samples.
The column for the port is the same at every text speed, within six frames, and with A pressed.
The SNES frames come from the `battle-magus.ctm` movie.

## The party's shadows

Each party member has a shadow on the disc: one 32x8 OBJ (`stage_shadows`). Magus and the
effects have none. It stays on the floor under the feet: the actor's fixed position is the
floor's, and the pixel position adds a leap's height, so a member who rises leaves the shadow
below, a pixel narrower for every 8 of height (12 at least). `stage_hover` takes back the
hover given to everything aimed at Magus. The width also follows the member's depth size.

The shadows come after every other object in OAM, so a flame, a fighter or an effect covers
them. They use the flames' palette, whose first colour is the room's black and takes the
floor's fades, and the four OBJ tiles of the last status icon slot, as this room shows no
icons. The SNES leap poses have a small shadow of their own in the art; it falls on this one.

A shadow is placed again only when its member or the camera moves. A member who stands has the
floor's row in the feet already placed this frame; only a leap projects a second point.

The Dream Devourer's fight has them too, in the fight only. Its status icons use those four
tiles, so the shadow is a 16x8 picture in OBJ tiles 1022-1023, drawn twice as wide by its
matrix, in the HUD palette's near-black, which does not follow the floor's fades. The tiles
are loaded on the fight's first stage frame, as actors may hold them outside a fight. A member
over the shell casts the shadow on the row before its claws.

Schala is drawn at 90% in this fight, scaled about her middle (`stage_schala_size`), as the
shell leans away and she floats high on it; the exact ratio there is 81%, where her face loses
too many pixels. As the fight's view takes over from the scene's she goes through the 94%
step, over about 20 frames; the scenes around the fight show her at full size.

Each fight's frame takes back what these cost, with the same picture:

- `eclipse_project` places a point on the shell only for a row that uses it, and `staged`
  divides only where the result is used. A division by a constant is a library call here.
- An actor parked far below the view is not prepared (`STAGE_PARKED_BELOW`). The Devourer's
  arena keeps one at field row 493, at 2,700 to 4,500 cycles a frame.
- `battle_gato_song`, `ambient_render` and `battle_popups` ask first whether they have
  anything to show, and `stage_stand_colours` compares two colours at a time.

All 116 party techs, each cast by a party that knows it. "Without" is the same source with no
shadows, Schala at full size and none of these savings:

| | Without | With |
| --- | --- | --- |
| Magus's stage, late pictures of 50,028 | 14 | 14 |
| Dream Devourer's stage, late pictures of 50,924 | 2 | 0 |
| Techs 54, 75, 79, 102, 109 on Magus's stage, mean net cycles | 119,185 | 119,645 |
| Techs 25, 88, 93, 112, 113 on the Devourer's, mean net cycles | 117,458 | 116,708 |

`g_frame_costs` holds the last 32 pictures by commit serial: the current one is entry
`serial & 31`.

### Work taken out of every fight frame

These apply to every battle and draw the same picture:

- Timed background animations are looked at again only when one is due
  (`field_animation_hold`).
- `status_tick` skips empty seats, and `hud_pulse` mixes its colours once per step.
- `background_palette` compares eight colours at a time, and the layers' scroll is worked
  out once when they all follow the camera (`background_follows_camera`).
- Window rows are filled four at a time (`fill_window_pair`), and the stage flames shift
  32-bit words, not 64-bit ones.
- The script's movers, `slot_run`, `script_sync` and the target box are built at O2.
- A palette row for every line comes from HBlank DMA3 where that channel is free
  (`palette_dma3_start`). Where it is not, as on the Devourer's stage, a short ARM handler in
  resident IWRAM writes the row (`platform_hblank_palette_row`).
- An actor's priority mask visits only the rows each cover reaches, in blocks of 32 by 32
  pixels (`work_mask_source_rows`): 13,000 cycles a frame where it took 19,000 to 24,000.
- Tile copies, the palette map and the pitch-modulated voices are ARM loops
  (`platform_copy_tiles`, `palette_map_span`, `audio_mix.s`).
- During a battle script the mixer puts up to two more pages of sound by in frames with time
  to spare ("Reserve pages" in [audio](audio.md)).

A frame could also be late with little work in it. BIOS `IntrWait` halts again after each
HBlank interrupt, so a VBlank that came just before it did so was slept through, for a
whole refresh. `platform_present_end` uses the plain BIOS `Halt`, reads the scanline before
it tests for the VBlank, and spins through the last two lines.

All 116 party techs in each place:

| | Pictures | Late before | Late now | Mean net cycles before | Now |
| --- | --- | --- | --- | --- | --- |
| Magus's stage | 50,028 | 22 | 0 | 109,295 | 102,200 |
| Dream Devourer's stage | 50,924 | 5 | 0 | 102,657 | 96,811 |
| `boss-heckran` arena | 50,390 | 19 | 0 | 94,721 | 86,830 |
| `boss-golem` arena | 51,323 | 1 | 0 | 89,452 | 82,499 |

The techs nearest the limit were also cast from eight places in the music, since the mix
costs a different amount in each: none of those 50,400 pictures is late.

The palette DMA, the masks and the reserve pages leave every picture of the last three arenas
as it was. On Magus's stage 368 change, in techs 40, 57, 71 and 75: the colour bands had been
drawn one or two lines late, because an HBlank interrupt that came during another was lost.
With the DMA each line shows the row prepared for it. Every differing pixel of nine such
pictures was checked against the colour table.

Why a saving on one stage can cost another, and how a change is judged, is in "One frame
budget for every fight" in [performance](performance.md).

## The Dream Devourer's arena

Scene 592 is always shown on the stage: the scenes before and after its fight as well as
the fight, with any party. Rules, field positions, scripts and music are untouched. While
the stage's graphics go up on the scene's first frames, the screen shows the backdrop.

| Layer | Content |
| --- | --- |
| BG1 | The arena's own shell art, laid back about its feet (`STAGE_SHELL_LEAN`), 149 tiles. The top of the screen cuts it. It slides with a pan or a turn, since it is one flat picture |
| BG2 | An affine texture of 241 cells: the floor, and above the floor line the sky, upright and unscaled |
| OBJ | The combatants at projected feet, and Schala at 90% in the fight; the middle member stands just above the HUD |

The floor is a whirlpool of evenly spaced arms in the teal of the arena's own rays. Three
palette rows of 14 colours turn one place every six frames, so it moves with no tile
writes. `tools/eclipse_stage_assets.py` draws all of it at build time. The camera holds the
wide shot at first, then eases closer and turns a little toward whoever acts or is struck.

The member in the front seat is drawn at 5/4 of natural size, as on Magus's stage. The two
side members stand level with the shell and keep its natural size. In every shot the front
seat lies 146 to 157 deep and the side seats 174 to 185, so the steps between
(`eclipse_project`) fall where nobody stands and no size flickers. The scenes around the
fight draw everyone at natural size, and the sizes come in with the fight's view.

The scenes around the fight need three things the fight does not:

- They walk and leap across more of the room than the seats cover. The floor's perspective
  would bend Magus's straight leaps, push the Gate off the left edge and bunch the party as it
  leaves the Gate. A scene therefore keeps the flat arena's distances, measured from the
  middle seat's row; past row 208 it goes down at half the pace, so whoever stands at the
  Gate is in view. `CtStageCamera.scene` eases between this placement and the fight's over 32
  frames, so nobody jumps when the fight starts or ends.
- The Gate's swirl stands behind the room and shows through a round window. The room's
  layers take priority 2 there, and the window's centre moves with the swirl.
- The blast that throws Magus back is a coloured window (event opcode FE). Its corners are
  moved to where the stage shows those points of the room, and BG0 carries the colour.

Entering takes the shell's tiles and map in the VBlank that raises the stage. Leaving
draws the flat screens into the space after the row pages and queues them with the flat
tiles, so neither change shows a mixed frame.

A flash that whitens the arena leaves the mouth and Schala their own
colours, and some attacks turn the party solid white. The SNES does both in the shell fight
(scene 467): the shell is background, the mouth and the party are sprites.

### Cost

- A row is four words (BG2PA to BG2Y) where Magus's is nine. An effect's windows go to
  WIN0H/WIN1H from their own table by HBlank DMA3 (`g_video.window_lines`), in place of
  Magus's 14-word page. A word a line costs about 1,100 cycles a frame of DMA from EWRAM.
- Effects keep the window edges they have on the flat arena: the views stay too near it for
  the edges past the SNES screen to show.
- Aura Whirl's colour bands write a palette row on every line from the HBlank interrupt, since
  the floor and the windows use both HBlank DMA channels. The handler is in resident IWRAM.
  From the cartridge it had cost this tech 47 late frames of 422.
- An action's first frame loads its graphics (up to 263,000 cycles of net work on the flat
  arena), so the camera and the floor's colours wait for a later one.

All 116 party techs and combos that a living target accepts, each cast by every party that
knows it (98,193 updates, same inputs): none late. The flat arena has 7 late updates there.
The Devourer's own turns (2,400 updates), menus under a fixed A press (12 parties of 2,400
updates) and the scene from its load to its last picture (8,200 updates) have none either.

Magus's fight draws the same 2,707 frames as before the change, pixel for pixel, and costs
about 0.6% more a frame (700 cycles).

### The last late frames

With the stage in place, the 98,193 updates above still held 5 late ones, menus up to 5, and
Magus's fight 36 over seven press periods of 3,000 frames. All of these runs now have none.
A sampler on timer 1 (one program counter every 2,401 cycles) gave the causes:

| Change | Measured effect |
| --- | --- |
| The combo list walks the learned bits instead of pricing and dividing for every combo | A menu's first frame, 379,000 cycles at most, now 236,000 |
| The mixer works ahead on a late frame too (`audio.md`) | One miss no longer makes the next frames miss |
| State only the test tools read is not written while the loop trails the display, but at least on every fourth update (`platform_exports_due`) | 5,000 to 7,000 cycles on the frames that need them |
| The OAM sort is Thumb assembly (`src/render/render_oam.s`): from the cartridge a Thumb fetch is one bus access, an ARM fetch two | 7,100 to 3,700 cycles |
| `carry_window_pair` and `stage_lightning_spans` are Thumb for the same reason | 2,400 to 1,200 cycles for the first |
| Combatant bounds are kept per pose; the camera asks twice a frame | 2,800 to 1,400 cycles |
| `field_quad_build` fills only the rows a quad covers, and the event memory lookup is built for speed | The blast's frames, 33,000 to 15,000 cycles for the first |

## Lavos in 1999 A.D.

Scenes 467, 475 and 479 are always on the stage, from the frame after they load. Scene 467
is the exception when the story reaches it from the Ocean Palace (`$7F00CE` = 3): that fight
is the flat room, unchanged (`lavos_stage_room`). Rules, positions, scripts, effects, colour
changes and music are the original's.

| Room | Behind | Floor | Front |
| --- | --- | --- | --- |
| Shell (467) | A storm sky, its light a gap in the clouds and the shell's shape going on up through it, upright on affine BG2; mist drifts before it | Water in perspective; it ripples | The room's own shell on BG1, reduced to 205/256 and leaning back |
| Inner body (475) | The room's wall | The room's floor as a disc, with a contact shade under the body | The body and its pipes on BG1, reduced to 236/256; the pipes sway |
| Core (479) | The room's vortex, flat over the whole screen | none | An era's picture, or the second vortex, added on BG1 |

`tools/lavos_stage_assets.py` makes the pictures from the ROM's own art at build time;
`src/battle/lavos_stage.c` holds the camera rooms and places, `src/render/render_lavos_stage.inc` the
layers, `src/battle/lavos_core.c` the last room's colours.

- With the camera at rest the middle member and the enemy share the screen's middle column.
  A pan or a turn moves the near things more than the far ones. In the core's room the
  camera only pans: its vortex is a flat picture with no floor to turn about.
- The shell's room art ends at its top edge. `looming` paints the shell's shading into the sky
  behind that edge, row for row, and larger and dimmer above it up to the screen's top; the
  front layer's first rows are left out, and the sky draws them instead in five palette rows
  (9 to 13) between its own colours and the shell's, three pixels each along a ragged line, so
  the shell fades into its own shape with no pattern of dots. `lavos_blend_colours` mixes those
  rows from the finished palette whenever it is written, so they flash and fade with it. The sky
  has 256 tiles to share with the shell's front layer, which bounds the rows this can take.
- The spines are part of the sky's picture, so the sky's first 40 rows, which hold every
  blended row too, take the shell layer's own scroll (`storm_rows`) and never slide against
  it. Only the clouds beside the shell, below those rows, drift.
- Sky cells that look alike share a tile (`join_alike`), as many as the shared tiles ask for.
  Cells that show the shell are never joined: its lines would break at their edges.
- The mist is a strip in the last three rows of the shell's own screen, which is empty above
  the shell's edge. The scanline stream restates BG1's scroll on every line, so the lines
  above that edge show the strip at a scroll of its own, a pixel in eight frames
  (`lavos_mist_lines`). It is light added to the sky (BG1 over BG2, inside window 1 above the
  edge), in seven strengths of palette row 8, so it has no outline and hides nothing. While an
  effect uses the windows or the blend it is gone, and returns over 64 frames.
  `lavos_mist_colours` takes a flash's own light out of it, as the sky already has that.
- The shell's shadow is the water seen darker (`shadow_on_water`): the water's own picture in
  three strengths on palette rows 14 and 15, turned with the water's five phases. It meets the
  body's lower edge, is as wide as the feet, and before the body swells into an even curve past
  the innermost ripple.
- Cells of the shell's flanks use the blended rows as haze (`hazed`), so the enemies beside it
  stand out.
- The two enemies beside the shell are placed further out and up than the floor's perspective
  gives (`beside_shell`), over open water, at 7/8 of their size. The displacement is part of
  the projection, so effects, numbers and cursors on them go along; a pan stops them at the
  screen's edge. Each casts a shadow on the
  water that stays when it folds its legs.
- The storm, the mist and the shadow are drawn without dithering.
- The party stands nearer than the original rows give: the side members' feet rest at screen
  row 125 and the middle one's at 134, the first row of the battle panels.
- The stage's lines stream from `menu_cache`, where a menu composes its page. `bitmap_frame`
  therefore darkens the screen at a VBlank before a menu opens over a stage.
- The inner body clears its own cells behind the white of its defeat (`LAVOS_FRONT_GONE`). Its
  chamber stays, as the core shows itself and speaks there, and whitens and fades with the
  room's colours before the last scene loads.
- Entering any Lavos room, `stage_forget` drops what Magus's room had counted, so no flame
  or stand of his is drawn from tiles that now hold other art. The three rooms entered after
  his fight, the Devourer's, or each other show the sprites of a fresh start.
- An effect at the edge of the original's 256-pixel screen keeps the edge it had there
  (`stage_true_edges` is Magus's alone).
- A room's front layer is opaque. The original adds it to the layer behind, which is black
  there; here a sky or a wall stands behind it (`lavos_front_covers`).
- The floor's contact shade is palette row 3. Flashes leave rows 6 and 7 alone (CD:0B1E),
  so a shade there would stay dark while the floor beside it turns white.
- The core's room draws a shadow under the core and its two bits as well as the party.
- After the shell's mouth is beaten its opening stays dark until the party walks in, as in
  the original.

### Pieces that meet

A combatant is several OBJs, each scaled about its own middle. Many are part blank, with the
next one laid over the blank part. Rounding each one's size and middle by itself could end its
art a row before the next began: through the core's shoulders for the whole of its entrance,
through the hands of the inner body, and now and then through a member. `stage_size_actors`
therefore starts every piece exactly at its scaled edge and draws it over an even number of
pixels, rounded up (`stage_piece_side`). The art then reaches wherever the next piece begins, for
every offset, size and mirror image; pieces overlap by a pixel at most points instead.

The sizes are eighths (`STAGE_FAR_SCALE` and the rest): 7/8, natural, 9/8 and 5/4, on all the
stages. Sides of 16, 32 and 64 pixels are then even numbers already and are not stretched.

### The core's vortex

`src/battle/lavos_core.c` follows D1/EA4B: the vortex has nine shades of green, one for each eighth
of the core's HP and one for its defeat, and blends between them in 32 steps. Enemy techs 7B
to 7F lay one of the eras over it (D1/ECF3), and the core's defeat runs effect 84 (CD/0DB1):
a second vortex turns the other way, the two join, and the room whitens. An era's tiles are
stored in up to four packets of 128. `lavos_era_tick` expands one a frame and the map last, so
the era appears whole and no frame carries its whole load. The party stays as
it fought, without a victory pose, and the core dissolves (CF:FE20).

### Sprite time in the inner room

A scanline draws 1,210 cycles of OBJs. An affine one costs ten and twice its box's width, and
a member at 5/4 of natural size needs a double-size box: 138 cycles for 32 pixels of art.
Three such members and two reduced arms came to 1,324 on the rows the hands cross, and the
last OBJs, a hand, were not drawn there. The arms are therefore ordinary OBJs at natural size,
which also leaves no seam between their pieces, and the two members at the sides stand further from the camera, where they
are natural size too. Only the middle one is enlarged. The fullest row of an idle fight is 770.

In the core's room all three members are enlarged. A Bit that comes among them to strike would
be a fourth, 1,316 cycles on eight rows, and the last member's legs would be cut off there. No
enemy of that room is drawn above natural size (`stage_core_size`), which leaves 1,136. While
the party walks into the shell's room its three members stand in one place, and the rows then
lost are the mouth's, behind them.

### Cost

| | Shell | Inner body | Core |
| --- | --- | --- | --- |
| Net cycles a frame, median | 79,745 | 79,453 | 96,104 |
| 90th percentile | 106,284 | 118,661 | 115,219 |
| Late frames in 4,500 | 0 in the fight | 0 | 0 |
| Work of entering the scene, against the flat room | +4.4% | +1.2% | +0.2% |

Every party tech, 116 of them over 15 parties, was cast in each room. After a tech's first
picture none is late in any of them. One was, in the inner body's room: in the triple tech 102 a loud passage of the
music and the graphics came to 13,000 cycles a frame over a refresh for 13 frames in a row, and
the last of them was late. Three calculations whose results were not used are left out
since, 3,000 cycles a frame there: a combatant's own place is looked up before any other is
weighed (`stage_combatant_place`), a size of 1:1 is not multiplied out, and a slide at rest
where it landed asks for that end only. After each of the 116 no sprite stays behind.

The picture on which a tech begins also loads its graphics. There the camera sets out a frame
later (the sky's light steps a frame later with it), and a hidden tile sheet waits for 72 spare lines rather than 32 (as long as the script's
lead allows). In the three rooms' 348 casts that leaves 5 late first pictures of 22,
most by 500 to 1,600 cycles; the flat rooms have 4.

In the shell's room 25 of the techs, and in the core's 3, fill a row past the 1,210 cycles for
moments. What a console leaves out there is the last in OAM: rows of the mouth behind the
middle member, or the edge of a shadow.

An era shown or changed every 60
frames under the same techs adds none. What the heaviest techs lost: `stage_blend_anchors`
runs once over the combatants and rejects a far one early, the perspective of a part is an
exact multiplication (`PART_OF`), and the bands of an aura are expanded once
([color-tint.md](color-tint.md#effect-coldata-bands)). The pictures of techs 57, 71, 75 and
102 before and after are the same.

The shell's run also holds the two long updates of leaving the scene, which the flat room has.
The least stack left was 432 bytes. The pictures take 121,199 bytes of the cartridge.

## How effects travel on both stages

An effect placed by its nearest combatant alone jumps when another becomes the nearest. Four
rules in `src/render/render.c` and `src/render/render_stage.inc` keep every flight continuous:

- `stage_blend_anchors` places a point between all combatants within 64 field pixels, each
  counting by the square of its nearness, so an effect on a combatant is still exactly on it.
  Past half that reach the bare floor takes over evenly.
- A scripted slide blends its launch and landing places by how far it has gone
  (`stage_project_fx_slide`), for party techs and the boss's attacks alike.
- Only an effect that appears on a room flame, and is not a party tech's, belongs to that
  flame. It leaves the flame's place evenly over 64 pixels.
- The shift from the flat arena to the stage changes by at most 3 pixels a frame plus the
  effect's own movement (`stage_place_fx`). An effect the script moves more than 24 pixels at
  once is placed anew.
- An effect that rises straight up (Haste's clock) keeps the shift of the spot it left, unless
  one of the action's targets stands above it (`stage_root_fx`). A slide straight down from the
  sky, or up into it, takes the shift of its lower end and starts or ends above the screen.
- A fighter who leaps off the bottom edge keeps the size of the front row there
  (`eclipse_project`): the perspective would grow without bound below the screen.

Largest one-frame jump beyond twice the script's own movement, counting those over 6 pixels:

| | Before | After |
| --- | --- | --- |
| Devourer: 116 techs and its turns | 57 techs and its turns, up to 174 pixels | None |
| Magus: 34 techs of Crono, Lucca and Frog, and his turns | 14 techs and his own attacks, up to 50 pixels | None |

Before, party slides at Magus were already eased; nothing else was.

Sideways lean on the screen of effects that fly straight up or down in the script, over the
116 party techs on each stage, in pixels without and with the straight-flight rule (the largest
flight of each tech):

| Tech | Devourer | Magus |
| --- | --- | --- |
| 13 (Haste) | 38 to 0 | 48 to 0 |
| 3 | 21 to 1 | 3 to 3 |
| 68 | 1 to 0 | 43 to 7 |
| 70 | 0 to 0 | 25 to 0 |
| 108 | 8 to 0 | 6 to 4 |

Every cast keeps its length to the frame, and the late frames are unchanged: none in 50,924
pictures on the Devourer's stage, 12 in 50,028 on Magus's.

Effects that move BG3 line by line (water, heat haze, Ice Sword II's sliced iceberg) do so on
every stage; the route each stage takes is in [Boss stages](color-tint.md#boss-stages).

### Late frames

The same sweep on Magus's stage (30,900 updates) had 8 late frames, all on frames that load a
tech's graphics or redraw the whole battle bar. It now has none, and the longest frame fell
from 376,000 to 263,000 cycles:

| Change | Measured effect |
| --- | --- |
| `hud_number` takes tenths by multiplication, exact for 16-bit values | About 22,000 cycles when every panel is redrawn |
| `fx_band_ring` expands half of each colour ramp and copies the mirrored half | The ring's first frame, 280,000 cycles before |
| Magus's camera, like the Devourer's, moves off two frames after an action starts | About 20,000 cycles of floor rows off the loading frame |

The Devourer's sweep (98,193 updates), four menu runs of 2,400 updates and Magus's eight press
periods of 3,000 frames have no late frame either.

The mixer's envelope ramps (`mix_voice_ramp`) cost more on a note's attack: with them the
Devourer's sweep had 2 late frames, one each in techs 57 and 86, where many heavy frames
follow each other. These bring it back to none, with the same pixels and samples:

| Change | Measured effect |
| --- | --- |
| `stage_blend_anchors` returns at once on a combatant's own place and takes its means from the reciprocal table | Up to 15,000 cycles before on a frame with many objects, a third of it in the division routine |
| The stage's window lines skip an empty window and repeat the last span for equal rows | Tech 57's mean work, 115,100 to 113,800 cycles; 201,439 random lines equal to the plain conversion |
| `mix_voice_ramp` sets its run up once instead of per 8-sample chunk | 5% of the ramp; 3,840 random voices equal in samples, position and state |

The margin is about 4,000 cycles an update: with that much added to every one, a frame of
tech 86 can still be late.
