# Native battle animation controller

`src/battle/battle_anim.c` uses the supplied USA ROM's original assembly poses and
durations. Reference: BelthasarProject commit
`9dcdf6261fa1b85ad282bfa82222350008633032`, `src/battle/battle.c` (MIT notice in
`third_party/belthasar/LICENSE`). Generated E4 / CC banks remain in cartridge
ROM. `CtBattlePose` is six bytes; `CtBattleAnim` has a compile-time test limiting
it to 64 bytes. No framebuffer or desktop emulator state is allocated.

The pose entry law follows C1:42C9 / C1:42F6: only the assembly-pose table has a
facing stride. Duration has no facing term. A zero duration ends an action
window. Action commands use **raw E4 duration bytes**, including enemy
commands; enemy field/battle idle service C1:33F1 instead remaps through
CC:FBCE. This distinction matters for Blue Imp's action07, whose duration
bytes are 15, 5, 31. Its left-facing assembly indices are 14, 15, 16 hex.
An action once/hold keeps its final cell until another command changes it.
Each pose controller enforces the source's minimum two-frame publish spacing;
the original global eleven-combatant round-robin upload arbitration is not
emulated, since native GBA OBJ frames are already available.

The enemy idle API is called per real frame, but its remapped dwell counts
**group visits**. A compact ten-frame divider preserves the source's nominal
visit cadence; its actual alternating13/7-frame arbitration is averaged,
not reproduced bit for bit. C1:3489 reloads the next entry's dwell, so Blue
Imp's3/2 row holds its first cell20 frames and its second30. Action windows
continue to use raw per-frame dwell, with no ten-frame divider.

The first PC physical uses original windows: idle 0C, run18, slashC4, recover38;
victory28, hurt14, fallen20 and low-HP48 are available to the host too. The
source's arrival-relative normal choreography holds run until arrival,
starts slash at arrival+3, marks the visible hit at +19, recovers at +45,
and begins its return at +49. Critical uses a separate leap, C4 and C8 slash
windows, one damage marker at arrival+20 and a second visual beat at +59.
Completion and damage marker bits are emitted once per action. Animation
does not consume RNG; combat resolution chooses critical before dispatch.

The return/hop mover ports C1:65BA / C1:630C and CF:F04E / CF:F0B3: 8.8
dominant-axis steps, truncated step count, the original velocity/gravity hop
law, and a later explicit snap home. Ground coordinates stay in `fixed_y`;
`y` includes the transient drawing offset. Chrono's ordinary approach
currently takes an unobstructed two-pixel route; the source's arena-grid
BFS and curved CC:F494/F594 route segments remain future work.

Enemy physicals now run their ROM scripts (docs/battle-scripts.md, "Positions
against the SNES"); the native variants below are kept for reference only.
Blue Imp physical variants select their original stationary window1C,
instead of walking over and playing generic field action2. The alternate
adds its script's 20:0F pause. Enemy tech7 uses its distinct window1C / 20
windup, hop approach, strike and return sequence from CD:9977. The selected
scripts' rendezvous/effect tracks are collapsed into bounded phases; effect
object tile streaming, the exact tech7 stored-point construction, global
pose contention, and a full arbitrary CD/CE animation interpreter remain
unported. This is a native first-encounter choreography slice, not a claim
of frame-perfect coverage of every attack. Other characters/techs return
unsupported for the host to handle explicitly.

Crono's Cyclone (tech 1) follows its own script, CD:45A6[1] -> CD:5EF0 ->
CE/0909, whose mask 9880 runs four tracks: Crono, the primary victim, the
other victims and one effect object. Crono faces the victim (72 0D), holds
windows 74 and 98 (06 1D, pause 5, 06 26) and hops onto the victim's foot
at 4 px a frame (0C, 98 02 03). Landing is rendezvous 1. Super 1F
(CE/D61C) plays window CC once, loops it, and runs eight 2 px slides
(0B) round the landing point 30 px out: 11 north with no hop, then 99 /
9B legs east, south, west, north, east, south, west, the 9B hops arcing
downward, each hop the earlier 98's amplitude 2. Meanwhile the victims wait
20 frames and blink white four frames in nine (6C 00 04), and track 8
links the whirl object to Crono's foot (1C 00) and loops CE:A994's
animation 0: four 32x32 frames from D1:0060[20] over sheets DA..DD/EF..F0,
each four 16x16 cells with source flips, at their own offsets from the
foot, coloured by CD:692C[1] (palette 08 in slots 5..7). 30 00 00 ends the
blink and 36 is rendezvous 2: the whirl hides, the victims flash and show
damage (supers 00/05), and Crono plays window 38 (26 0E 02), hops home
(98 02 19), snaps there (1B 19), spins once and stands until the primary
victim's 57-frame damage number has finished, then pauses 20. The whirl's
tiles share the corpse-dissolve scratch area, which is never in use
during an action. Sound ops (78 91 / 78 FF) and the 80 screen requests
are not ported. Other techs still use the generic step-in host.

`tests/test_battle_anim.c` checks original ROM pose/dwell fixtures, raw versus
idle duration behavior, retained final victory cell, repeated loop windows,
two approach distances, critical's single hit plus second visual beat,
stationary enemy physical variants, tech7 return, event uniqueness and
unsupported selectors. Emulator integration checks belong to the main
battle/route harness.

## Enemy movement between actions

`CtBattleEnemyMove` preserves native battle feet and a 24-byte segment state.
The source E4:F600 record byte9 supplies mover phase increment and frame
divider; CC:F544 supplies the mode-handler reload. Blue Imp's byte is21 hex:
phase increment1, divider2, reload16. The real per-frame stepper runs before
the four-of-five handler cadence. Segment endpoints use original C0:F300 atan,
C0:F700 facing, and C0:F900 sine magnitudes, including signed floor rounding.
No floating point or per-frame division is needed in this service.

Mode1 ports C1:379A's 32-pixel arrival test. Mode6 ports C1:3A3D's reference
64 pixels away from the live victim, crossed-quadrant reversal (including its
inherited Y borrow), and four-pixel settle test. The host supplies grid/body
collision through a projected eight-pixel segment callback. A blocked segment
retains the source's axis-quantized deflection for its next pass. An ongoing
segment, its phase, and handler cadence survive AI mode requests. Action spans
and pause freeze movement. In a Wait submenu the mode handler and ATB pause,
but CF:EFAF/F978 keeps advancing a segment already in flight; the handler does
not start another one. `tools/checks/test_battle_wait_move_snes.py` reproduces this
with an emulated-WRAM fixture in the original canyon battle: while $99E0 stays
40, the segment finishes a seven-pixel move in 15 frames while its ATB and
mode-handler cadence stay fixed. `tools/checks/test_battle_wait_move_live.py` applies
equivalent temporary RAM setup to the playable GBA cartridge and verifies the
same 15-frame movement and frozen counters; neither fixture modifies a save.

The compact host keeps a saved movement mode and re-acquires a moved victim
directly, instead of reproducing the original class0/mode4 temporary request
handshake. Modes 00–1F use the handler classes in CC:FBAB. C1:4021's mode 19
aims toward arena-local (128,112), arms a segment and performs no collision
or arrival test; modes 1B/1E/1F use charge, and 1C/1D use approach. Tests cover
the ROM-derived Blue Imp speed, exact first segment80→87 over16 frames,
32-pixel approach settle, mode6 return, bounded single-pixel steps and blocked
segment behavior.

Normal approach turns also use the original scheduler gate. C1:84A3 reads
the requested movement mode; modes0,4,6 and0A–10 hex may proceed immediately,
while mode1 requires the arrival latch at `$9829 + slot`. C1:84B8's load and
BEQ skip an unarrived enemy while its ATB remains ready; C1:84BD clears the
latch when the turn actually proceeds. The native host applies this gate to
mode1. The when-hit
counter path bypasses it and preserves the pending normal turn and gauge.
Original cartridge bytes at C1:84B8 are `BD2698 F02F 9E2698` (load arrival,
branch if zero, clear arrival). The reference's position-independent action
opening describes the later dispatch stage after this scheduler gate.

The regression uses one Blue Imp40 pixels from Crono, with the enemy ATB
forced ready. Its normal turn waits through the source cadence's first
38 native frames, then starts on the39th mode pass at32-pixel separation
and clears arrival. A separate queued counter acts from the same unarrived
position without consuming its normal gauge or AI entry. Movement is first
armed near the main loop's start, as in C1:80E8's initial AI evaluation after
the entrance sequence; the intro timer does not represent missing approach
movement.

## Native OBJ effects and animation data

`tools/extract_battle_animation_assets.py` derives the additional data from
the verified USA cartridge, checked against the same pinned BelthasarProject
commit above. `src/battle/battle_animation_assets.h` declares the generated tables;
`build/generated/battle_animation_assets.c` contains local ROM-derived data.
The complete set has 18,851 data bytes before linker alignment and removal
of unused sections, and allocates no work RAM itself. Sixteen host tests in
`tools/checks/test_battle_animation_assets.py` check the palette, motion, original
mask pattern, cell ownership and emitted data.

Crono's sword is part of his existing assembly poses and character sheet.
Strike assemblies 50–54 hex already contain pixels with indices 13–15. The
original C2:F5ED lookup maps the equipped item through CD:6CEC to three
BGR555 words at D1:4B00. Those colours replace PC OBJ palette entries 13–15
for battle, with the previous colours restored afterward. Wood Sword item 1
selects palette 24 at D1:4B90: 239D, 0E3B, 09B4 hex. No separate sword shape,
effect OBJ or additional weapon tiles are invented.

Death animation preserves the pose held when the enemy dies. Original
assembly cells can have independently shifted origins and overlap. The
priority-aware extractor retains each visible source layer's threshold,
colour, and priority after GBA tile packing, including lower layers revealed
as an upper layer clears. The build generates sparse per-step changes for
the enemy sprites included in the port from the local SNES ROM.

The threshold order is derived directly from CD:010A. CD:00C4 clears its
counter; each level calls the routine twice. Every call adds CE:EFEA[7]=23,
uses the low three counter bits to select the plane mask at CE:F1C2, and
bits 3–5 to select a tile row. Sixty-four calls visit all 64 positions, two per
level. The resulting `ct_battle_dissolve_order[64]` matches every entry of
the upstream oracle's independently measured 8x8 matrix. A source pixel is
kept while its threshold is greater than or equal to the displayed step.

The red palette transition is also cartridge-derived. CD:00A5 stages the
CE:EFE1 record `40 C0 0F 10 00 01 01 00 FF`; FD:E82C services its accumulator
through 16, 32, …, 240, 255. FD:E962 preserves green/blue and replaces red `r`
with `r + ((accumulator * (31-r)) >> 8)`. The generated
`ct_battle_dissolve_red[16][32]` retains that integer quantization: red 0 ends
at 30, while red 31 remains 31. For the supported ordinary death sequence the
native renderer retains the base palette at ages 0/1, starts the first red
row at age 2, and retains row 15 after age 17. This timing assumes the source
effect-program wait is clear; arbitrary effect-program cleanup is not
implemented by this slice.

Enemy deaths run serially, highest battle slot first. Each corpse retains
its frozen assembly through ages 0–42 and is removed at age 43. The mask is
intact through age 10, advances through 32 levels at ages 11–42, and is fully
transparent before removal. Other queued corpses remain intact until their
own routine begins. Battle logic and ATB wait for this sequence while
visual feedback continues.

The renderer keeps the active corpse's packed 4bpp tiles in a 110-tile
scratch buffer, applies sparse changes and queues a VBlank upload. Large
frames use the actor tile cache; additional priority pieces use existing
transparent padding where possible. The CPU-side pixels and decoder state
survive a graphics-cache flush so the current image can be re-uploaded without
replaying earlier steps. Battle feedback uses the shared port 5x7 font with
one extra body pixel to the right and a dark one-pixel edge (semibold).
Damage uses warm white, healing uses green, and MISS uses the same glyph
treatment. The existing `extract_battle_animation_assets.py` build step
reads `third_party/adafruit-gfx/caption_font.c` through the shared font loader and emits only the
digits and M/I/S, with no duplicate S. The live battle no longer extracts
the SNES D1:4C80 digit/MISS sheet or its D1:4D80 palette.

The full edge is nine pixels high, so each glyph uses an 8x16 OBJ cell
(two stacked tiles), spaced nine pixels apart and centred on its anchor.
The thirteen glyphs occupy 26 tiles (832 cartridge bytes), replacing the
twelve SNES tiles (384 bytes): +448 bytes. The two body/edge palettes
take 8 bytes instead of 12, removing the unused shade entries; total feedback
data grows by 444 bytes (396 to 840). Body and edge use indices 13
and 15 in face palettes 11 (damage/MISS) and 12 (healing); the face art
uses only 0..12. The resident tiles are copied once on battle entry:
208 words instead of 96, an additional 112 DMA words. No EWRAM/IWRAM
buffer or per-frame decompression is added. Per-frame work remains one
OAM entry per digit; MISS uses four entries instead of two.

Feedback tiles occupy OBJ slots 992..1017; the fifth shared status-icon
cell uses 1018..1021. The dedicated corpse range is 944..991 (48 tiles);
larger dissolves use the existing actor-cache fallback in `dissolve_frame`.
The total OBJ VRAM allocation does not grow.

The measured Gato replay has identical scene-load profile counters before
and after: `[91705, 6623, 8898, 418, 68172, 7092]` cycles. The first
popup remains update 92 and feedback appears on 211 of 700 updates in
both cartridges. Median render time rises from 36,524 to 36,656 cycles
(+132, under 0.05% of a video frame); peak work plus IRQ rises from
160,404 to 160,533 cycles, below the 280,896-cycle frame budget.
The full cartridge grows from 19,604,088 to 19,604,632 bytes (+544,
including code and alignment). EWRAM remains 261,740 bytes and IWRAM
remains 30,712 bytes. The linked glyph bodies match candidate B pixel for
pixel, and their uploaded VRAM bytes match the linked atlas. The checkpoint
replay passes 663 checks; all 106 captured frames match the preceding build
pixel for pixel. Non-font battle animation arrays are also unchanged. The
rebuilt ARM unit cartridge is byte-identical to the cartridge that passes
1,118,380 assertions (SHA-256
`523d11174a99e89e638f96aeb8b4d9d37e2b88b2f9947d4eb0bd3f32d4241cec`).

Motion still comes from CF:E781's D1:5E10/D1:5E49 step tables, exported
as `ct_battle_popup_dy[2][57]`; the birth frame includes the first step,
and the final offset holds until removal at age 57. C1:01F9's movement
magnitudes remain `ct_battle_move_sine[256]` from C0:F900[angle*4].
Healing has no sign. Recorded attract playback still uses its original
digit tiles; those assets remain in use and are independent of live battle
feedback. No RGB battle framebuffer or per-frame image resizing is used.

Gato's three shared note cells reserve904–915; Marle's
crossbow uses916–919. A separate64-tile staging bank supports the renderer's
exact sprite-overlap masks. Battle effects release their tile reservations
when field control returns.

Gato's song tech10hex uses a dedicated bounded action derived from its
eight-track program. Gato stays planted and faces the primary victim at the
cast beat. Five delayed note objects share three original cells, preserve
their independent source sine motion and edge stops, and disappear before
the single damage marker. The target uses the distinct window24 flinch and
then an explicit first idle cell, including below the low-HP threshold.
The source AA sound uses the battle effect bank; field handoff restores the
field bank. Palette15 ownership switches explicitly between notes and bow
effects. See [Gato's song provenance and timing](gato-song-animation.md).

Victory reward rows all begin at the same text position. Their formatter
builds ordinary number-and-label sentences without fixed-width numerical
padding, so experience, tech points and gold no longer acquire different
indentations.

REA's bounded Rizin observations bind the unchanged original cartridge
SHA256 `06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`:

| Evidence file | Verified mechanism |
| --- | --- |
| `build/re/rea-battle-dissolve.json` | CD:010A counter, row and plane-mask application |
| `build/re/rea-battle-dissolve-mask.json` | CD:00A0 wait/loop, CE:EFEA increment and CE:F1C2 masks |
| `build/re/rea-battle-dissolve-red.json` | FD:E82C accumulator and FD:E962 red-only multiplier law |
| `build/re/rea-battle-popup-rise.json` | CF:E781 digit-row animator and both original D1 step tables |

The current native regression cartridge passed 38,676 assertions with zero failed suites,
including a regression for a killed enemy whose pending counter otherwise
could block the dissolve queue forever. Death clears that pending counter.
The actual mGBA full-title video route passed 461 checks. Its
`build/battle-profile-video.json` records 1,650 battle updates with a largest
update-plus-audio cost of 234,930 cycles against the 280,896-cycle GBA frame
budget; every sampled battle update advanced one PPU frame. This measures
the first Blue Imp encounter on that build, including controls, victory and
field handoff. It does not establish performance for unimplemented enemies,
arbitrary CD/CE effect tracks, or the source arena-grid BFS. Original tables
and checked routines support this implementation; global SNES upload
arbitration and every source animation are not claimed to be frame exact.

## ATB gauge border

REA MCP observations in `build/re/rea-battle-atb-gauge.json` and
`rea-battle-atb-art.json` bind the original glyphs and colour selection.
C1:04AE writes caps5D/5E with attribute29; C1:06F0 selects fill glyphs67–6F,
using29 when ready and2D while charging. The original2bpp glyphs live at
FF:9230/9240 and FF:92D0; the palettes are at FF:9C68.

The GBA HUD retains the original8pixel-high rounded caps and bevel. Three
8pixel interior tiles provide24pixels of charge, giving a32pixel visible
bar that fits each9pixel text row. The native window blitter maps the original
codes to the nearest existing window colours. Caps keep the ready palette;
the interior changes between charging and ready as on SNES. Glyphs and raw
palette data add192ROMbytes and zero work RAM; no extra OBJ tile or palette
bank is allocated. The compact text size stays unchanged.

## Who dissolves

Enemies of layout 2 keep their standing body until the battle ends. The last fight's core
(206) has that layout and dissolves (`stands_fallen` in `src/battle/battle.c`).

## Enemy dissolve verification

`tools/extract_dissolve_deltas.py` uses the original ROM assemblies and the
same OBJ packer as the renderer. The layout audit covers all 237 enemy
sprites in the opening inventory; the largest priority-aware frame is 110
tiles. Dynamic opacity masks track the remaining pixels for OBJ overlap and
color-math handling.

Tiles that fade as one source chip store only their phase; see
[ROM storage](rom-size.md#enemy-dissolves-by-phase).
`tools/checks/test_dissolve_phase_tiles.py` proves phases plus the remaining events
equal every event for all 4,361 frames.
`tools/checks/test_dissolve_delta_stream.py` compares all 32 steps for five poses on
emulated ARM, including a 110-tile pose and a pose needing additional
priority pieces. `tools/checks/test_dissolve_priority_rom.py` independently checks
two SNES cell-stack fixtures, including a same-colour priority change.
`tools/checks/dissolve_timing_test.py` uses an in-memory fixture: a cache flush
at age 30 retained identical staged tile hashes at every age, and the largest
observed net work plus IRQ was 257,244 cycles, below the 280,896-cycle frame
budget. The normal Blue Imp controller route passed its display-frame check.
These tests do not establish timing for every possible encounter. Directly
injecting a previously unseen corpse at an intermediate age still requires
replaying earlier steps; ordinary deaths start at age 0 with a frozen pose.
