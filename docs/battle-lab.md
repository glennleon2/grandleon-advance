# Battle effect lab

Open **Start + Select**, release the buttons, then press **Select** to switch
from checkpoints to the battle effect lab. On the supplied mGBA mapping the
opening chord is **Enter + Backspace**. A loads the synthetic battle; B returns
to checkpoints. Loading replaces the unsaved session without writing FRAM.

| Control | Function |
| --- | --- |
| Up / Down | Choose a field |
| Left / Right | Change its value, wrapping at either end |
| L / R | Change by 16, useful for action and enemy IDs |
| A | Load the selected presentation |
| Select during an idle battle | Restore sample resources and repeat |
| Start + Select during battle | Reopen the setup to choose another presentation |

Player mode selects all 116 original single, dual and triple tech IDs, including
the rock triples. The party is derived from the ROM's CC:249F participant table
and CC:1BEB action records. Remaining seats are filled with distinct characters.
All techs are learned, the character sheets are level 99, and Frog carries the
Grandleon so Grand Dream can be selected. Revival actions prepare a downed
party target; healing and HP-dependent actions start from half HP. The action
uses the ordinary effect resolver and ROM animation scripts. Combo records whose
first participant effect is skipped (bit 7 of the first effect byte in CC:1BEB, IDs
3F, 40, 47, 5A, 60, 64, 6A and 73) are cast with the first active participant
effect, in the lab and in ordinary fights, as on the SNES.

Enemy-tech mode selects the complete original 00-FF enemy-tech table and all
00-FF enemy/boss sprite identities. Enemy-attack mode selects the original
primary/secondary attack variants (0/1). IDs appear in decimal in the panel;
unnamed records are shown as `Unnamed/part`. Reserved records and body parts
are addressable for inspection, but are not additional standalone bosses.
The chosen enemy is battle seat 3. With three enemies, seats 4 and 5 are a
Reptite and Kilwala, with separate palettes to expose colour leakage. They also
provide synthetic animation co-actors for enemy programs that use partners.
The target can be any present seat: party 0-2 or enemies 3-5.

These are original SNES enemy IDs. DS-only enemy adapters and their missing
animation services are outside this setup. Selecting an original identity does
not construct its multi-part boss formation, phases, counters or scripted AI
sequence. Enemy AI is held while presentations run. Native battle scripts still
report unsupported boundaries rather than substituting an invented animation.

## Exhausted background allocation

The `BG tiles` field steps through `Native allocation`, `All 1024 reserved`,
`960 reserved`, `896 reserved`, `832 reserved` and `912 reserved`. Effect loans take 2 KiB screen
blocks from screen 15 down, each over 64 field tiles, so each level returns one
block: 960 keeps the tint map's screen 15, 896 a BG3 loan's screen 14 and 832 a
tint loan's screen 13. The heaviest original rooms hold 893 tiles (scene 347) and
834 (scenes 349 and 458), so 896 and 832 bracket the real worst cases and 1024 is
beyond any room. The DS Mount Emerald rooms use 910 and 912 tiles (scenes
532 and 536); `912 reserved` covers their peak. Dense allocations borrow physical
field-map rings to preserve their merged layers and spare composite slots. See
[dense-field effects](battle-pressure.md) for the repair and measurements.

The default `BG tiles: All 1024 reserved` makes the field effect allocator report
all 1024 tile slots occupied, including animation destinations. The original
Truce Canyon room art and maps remain in place. Unused slots are reserved, not
filled with duplicate art: there are no spare composite tiles or map blocks for
BG3 or tint loans. This deliberately exercises the no-space paths for effects,
layering, colour windows and bystander sprites. `Native allocation` is the
control case on the same room and formation.

The reservation affects allocator capacity only. It adds no expanded asset
buffer, tile dictionary or per-scene prepared art. Sample combatants retain
their actors after lethal hits and do not award rewards or end the battle.
Regular checkpoints clear the lab flag; ordinary battles keep their rules.
The Magus stage is not used by this synthetic arena.

## Presentation checks

`tools/checks/battle_lab_test.py` drives the panel with ordinary buttons and reads the
cartridge's actual battle state, script faults, tint flags and OAM usage. It
saves screenshots during each action and a JSON report. It never patches game
memory. Use matching ROM/symbol files when selecting a separate build.

```powershell
python tools/checks/battle_lab_test.py
python tools/checks/battle_lab_test.py --sweep
python tools/checks/battle_lab_test.py --enemies --enemy-techs
python tools/checks/battle_lab_test.py --native --out build/previews/battle-lab-native
python tools/checks/battle_lab_test.py --tiles 896 --trace --cases 0:60:0,1:0x2e:146
python tools/checks/battle_lab_compare.py build/previews/battle-lab build/previews/battle-lab-native
```

`--tiles` picks a reserved level (default 1024) and `--native` the room's own
allocation. `--cases` takes `mode:action:enemy` triples in place of the defaults.
`--trace` keeps, for every frame of each action, the 16 script track cursors, the
unit feet, the effect programs, the SNES colour registers the program asks for,
DISPCNT, BG0-3CNT, the window and blend registers, the tint and loan state, every
visible OBJ's tile, priority and palette, and a hash of the picture, in
`traces/<case>.json.gz`.

`tools/checks/battle_lab_compare.py` pairs the traces of two runs. Script state must not
depend on the allocation, so any difference there is reported as a fault. Display
differences are counted per action: tint layer lost, blend registers, BG priorities
or enabled layers, OBJ priorities, and pictures.

`--sweep` selects all 116 player actions. `--enemies` selects every original
enemy identity with its primary attack. `--enemy-techs` selects all 256 enemy
tech records with a fixed source sprite. The two enemy sweeps are separate
axes, not a claim that every enemy owns every tech. The normal boss checkpoint
catalog remains the test for full formations and AI-driven encounters.

The report distinguishes completion from animation faults and records frame
counts for later comparisons. A completed script does not establish correct
tinting or layering: inspect effect frames, bystander palettes, sprite occlusion
and restoration after the action. Timing and animation parity against the SNES
ROM require a later matched source recording; synthetic lab frame counts alone
are not parity evidence.

## Initial findings

All 116 player presentations complete without an unsupported boundary or script
fault with the exhausted allocation. The checkpoint replay passes 663 checks,
and all 106 actual-video captures are pixel-identical to the saved control.
The full sweep completes 629 presentations with zero script faults: all 116
player actions, all 256 original enemy identities with a primary attack, and
all 256 enemy-tech IDs (plus the initial enemy-tech smoke case). Select-to-repeat
also completes successfully. These counts establish addressable presentations,
not natural ownership of every tech by every enemy or visual parity for every
captured frame.
Peak reported OAM use across the sweep is 66 of the GBA's 128 entries.
The ARM unit cartridge passes 1,118,307 assertions with zero failed suites. Its
unchanged `tools/checks/emulator_test.py --unit` harness runs against isolated copies
of the freshly built cartridge and symbols, using its own build lock. The
copied harness, cartridge and symbol files match the original files by SHA-256.

## Allocation comparison

Traced sweeps of all 116 player actions at every level, and all 256 enemy techs at
native, 1024 and 832, compared with the native run:

- Script cursors, unit feet, effect programs and requested colour registers are
  identical on every frame at every level, so tile pressure changes no timing or
  animation. OBJ priorities are identical on every frame.
- At 960, 896 and 832 reserved tiles no register, layer or OBJ priority differs from
  the native allocation for any player action, and no enemy tech differs at 832.
- At 1024, 15 player actions and 8 enemy techs previously lost their windowed tint
  layer and fell back to brightening, which shows grey or white. All 23 affected
  actions now match native allocation pixel for pixel. Tint-only programs use
  effect screen 24. Programs that also use BG3 graphics borrow physical field map
  rings, keeping their source maps in the existing field-wave scratch and changing
  their ownership only at VBlank (`docs/color-tint.md`). No field tile or new RAM
  buffer is required.

The strict comparison now covers all 372 distinct player/enemy-tech actions across
126,576 updates at native and exhausted allocation, including eight idle updates
after every action. Every picture matches. Script paths, feet, program registers,
battle effect cues, tint/blend state, planned palettes, complete recorded OAM
entries and source field-tile hashes also match. The separate enemy-identity sweep
covers all 256 enemy/boss attack cases across 49,907 updates with the same exact
comparison, including their bystanders.

The eleven picture-only failures were delayed scanline scroll/palette writes,
not differences in the requested animation or palette. Long immediate DMA copies
stall the CPU even when interrupts are enabled. Exhausted allocation changes
foreground work enough to expose those delays. Ordinary battles now use the
existing DMA3 scroll stream whenever no palette IRQ needs it, and foreground
copies remain interruptible while a battle's scroll or palette IRQ is active.
DMA0 retains the window stream; the scroll table and palette pages use existing
storage. Field rendering and the Magus stage do not opt into this battle guard.

`--verify-layers` additionally checks stable field-map loans cell by cell. At full
allocation the complete action sweep checks eight loans and preserves all 148
source-layer cells, with no dropped cells or approximated composites. Native
allocation checks nine loans and 168 preserved cells. Exact LCD and OAM comparison
covers the sprites, their palettes, placement, priority and animation on every
update, rather than only checking script completion.

The strict cartridge build and ARM unit cartridge pass: 1,118,309 assertions,
zero failed suites. Both control and final checkpoint replays pass
663 checks. Of 106 captures, 105 are pixel-identical; the sole difference is 20
pixels at the Magus opening curtain. Both captures are closing step 5, with
VBlank-seeded curtain seeds 60 and 229. Curtain-transition differences are excluded
from this checkpoint gate. The repeated final replay reproduces all 106 captures
exactly. This exclusion does not apply to any action comparison.

`battle_lab_compare.py --require-identical --expect-actions 372` fails on a missing
trace, failed cast, source-state/cue change, tint, palette, OAM, source-tile or
picture difference. The enemy-identity run uses `--expect-actions 263` because it
also includes seven default smoke cases. Both complete runs pass the strict gate.
`--require-render-state` remains available for diagnosis, but does not establish
visual parity. The earlier partial-fix control fails for Electrocute and enemy
tech 9D, demonstrating that script completion cannot hide the tint regression.

### Why the earlier tint work missed this boundary

The hue-preserving palette and window-layer paths were already present. The
four-layer map allocator required spare screen block 15 and rejected the tint
above 960 field tiles. The remaining window fallback used BLDY, which cannot
preserve a coloured COLDATA addition. Earlier real-room coverage stayed below the
cutoff: the original room tile ceiling is 893. The first lab sweep checked script
completion and recorded tint flags, but did not require equality against native
allocation. This left an old resource fallback outside the acceptance gate.

Saved source snapshots in `build/audio-opt/verify-tree/src/render/render.c` and
`build/battle-opt-before/render.c` contain the same cutoff. This checkout has no
commits to bisect, so those snapshots establish that the cutoff predates the lab
without assigning an unsupported introducing commit. The broader comparisons now
gate actual tint behavior at the allocation boundary.

The earlier allocation work reran the SNES tech sweeps (`docs/movie-diff.md`). The
17 Spekkio actions and the 21 Crono, Magus and Marle actions reproduce their earlier
results line for line: the same script paths, motion and sounds, with the same three
differences in the second sweep (item 197's extra `18:04` sound, track 11 of tech 52,
and the attack in action 42 that hit on one machine and missed on the other).
## SNES coverage of every tech

`tools/checks/snes_tech_lab.py` records every player tech and combo on the SNES. It
builds the party each record needs (CC:1BEB and CC:249F), replaces the party in the
Spekkio sweep movie before the room loads, and drives the fight's menu. For each
action it writes the tech id into the member's command record (`$93EE` +
CC:FAF0[member], bytes +3 and +6), holds the command cursor on Tech and keeps the
partners' gauges full. A cast counts only when the action record names that tech
with command 2. Its party files (`build/re/snes-tech-lab/party-*.json`) carry the
replacement inputs and memory writes, which `tools/checks/tech_sweep_diff.py` replays on
the SNES side through `snes_movie.Overlay`. The sweep decides which unit an action
belongs to from the running actor in `g_battle_trace`, since `g_battle_debug[30]`
changes only at a hit.

`tools/checks/snes_enemy_tech_lab.py` records all 256 enemy techs. It copies each tech's
CD:5526 animation record, CC:6FCA action record and CC:86C9 target record into tech
7's slots and lets a Blue Imp in the Truce Canyon ambush cast it.
`tools/checks/enemy_tech_diff.py` compares that recording with lab traces of the same
techs cast by enemy 0C (`battle_lab_test.py --trace --cases 1:T:12`).

Results on the current cartridge:

- Player techs: 87 distinct actions from 37 parties replay on both machines. 78 have the
  same script path, motion and sounds. Techs 6 and 16 (revival) are excluded. About
  20 combos could not be forced on the SNES by the command-record write and are
  listed as `refused` in the party files.
- Spekkio's first spell (enemy tech 58) inflicts Chaos. The SNES party is immune
  through Prism Helm. The port ignored armor and helmet effect bytes, so the queued
  single techs were cancelled. With the fix (`docs/battle-math.md`), single techs
  run and match.
- Enemy techs: the saved comparison finds 169 with identical paths and sounds,
  35 repeat candidates, 31 with other path or cue differences, and 21 incomplete
  SNES casts. The canyon party is Crono alone and the lab has three PCs. A repeat
  candidate shares the same distinct paths, but its repeat counts require a
  matched target setup to confirm. Incomplete and missing traces are counted
  explicitly. An observed final miss track or extra target track is useful when
  triaging a difference.
- Not covered: multi-part boss formations, whose techs need their own formation.

## Visual comparison with the SNES

`tools/checks/snes_tech_lab.py --shots DIR` saves the SNES screen at fixed frames after
each action opens (`CAPTURE_FRAMES`), and `tools/checks/tech_sweep_diff.py --shots DIR`
saves the port's screen at the same frames of the same action. `snes_enemy_tech_lab.py
--shots` does the same for the canyon recording at the lab's capture frames.
`tools/checks/tech_visual_sheet.py SNES PORT --out DIR` puts each tech's captures side by
side, one row per frame. Player sheets are frame-aligned to the action's start; the
enemy sheets differ in casting seat, party size and start event, so they show only
gross differences.

Findings on 87 player techs (with Spekkio, the sweep party's equipment):

- Status colours: C1/2F97 picks each PC's status effect from CC:F77F, and for
  effects 6, 7, B, C and D (Magic Wall, Protect, Haste, Slow) CF/E7D7 writes one
  colour a frame from CE:0100 + CC:F754[effect] into sprite colours 1 and 12, 62
  colours a cycle. The port had no cycle; armor 6C's Magic Wall bit made Marle and
  Lucca blink green on the SNES only. `status_colours_tick` in `src/battle/battle.c` now
  runs it, and restores the two colours when the effect changes and at the fight's
  end (18 bytes of battle state).
- Status icons: effects 1-5, 8, 9, A and E draw a 16x16 icon over the unit
  (Stop's clock, Chaos's star, Sleep's Zzz, Lock's "?", Blind's eye, Poison's
  bubbles). The port draws them as the SNES does; see "Status icons" in
  `docs/battle-scripts.md`.
- Luminaire (8): the target turns white about 30 frames earlier on the port. The
  script path and op timing agree with the ROM (C1/5714, C1/6F9A); the SNES's
  `20 06 / C4` steps lengthen from 9 to 11 frames as the dome grows, which is CPU
  load, not a programmed rule, so the port keeps the programmed timing.
- Tech 107 (6B): the effect BG3 layer stays shown after the SNES has removed it
  (`docs/color-tint.md`).

The lab's start frame is the port's action flag and the SNES sweep's is a different
event, so lab and SNES captures are not frame-matched and are not parity evidence.
The enemy comparison reports timing from the first observed cursor transition on each path that
occurs exactly once in both completed casts. It identifies the first different
step and the largest accumulated difference. The SNES samples refreshes while the
GBA lab samples game updates. New lab traces also record the emulator refresh
counter so the report can show both spans. The spans and cursor differences help
find a reproducible interval to inspect before changing an animation.

The matched replay for enemy techs 9, 10, 119 and 174 places the caster at
(64, 104) and Crono, the sole target, at (176, 112) before the SNES script
runs. These are the lab's involved combatants' coordinates. Run it with
`snes_enemy_tech_lab.py --techs 9,10,119,174 --lab-positions`, then use
`enemy_tech_diff.py` against the Blue Imp lab traces. The CD:9A72 instruction
is `12 03`, moving the effect object to the primary target. Its interval to
CD:9A74 takes 29 updates on both machines in all four cases. The original
17-versus-29 interval came from different travel distances. All uniquely
matched paths and sound sequences agree in these four casts after the position
setup. Reports are in `build/matched-enemy-timing/`.

The extended position-matched sweep completes all 228 non-stalled SNES fixtures
whose recorded target list contains Crono alone. It clears timing diagnostics
for 34 tech IDs, including the four above. The resulting comparison has 162
matching path/cue cases, 35 repeat candidates and 31 other path/cue cases.
Fifty-six retain timing differences on uniquely matched paths. Position matching
aligns the involved caster and primary target; party size, co-actors, outcome
and target-dependent script work still require fixture-specific checks.
The nine saved player/combo candidates are retained in
`build/matched-enemy-timing/player-candidates.json` with their path, motion
and hit/miss evidence.

The verified playable cartridge is 19,588,424 bytes, with 261,564 bytes of EWRAM
and 30,632 bytes of IWRAM. The lab configuration occupies 16 RAM bytes and the
developer panel's additional cache keys occupy 8; it stores no additional scene
art or expanded tile buffer. Timing comparison against the SNES remains open.


## Matched interpreter fixtures

The extended replay uses the original script feet, rather than event actor
coordinates: PC0 (176, 111), caster (64, 103), and the other imps (88, 135) and
(112, 167). It matches the caster home, facings, collision grid, party presence,
co-actor roles, original derived combat stats, and main/critical RNG cursors.
The enemy diagnostic cartridge pauses immediately before start_action so the
fixture can install stats before action preparation. Its appended hook exists
only in the diagnostic cartridge; the verified playable cartridge is unmodified.
Live-cursor recording excludes tracks after they terminate.

Five ROM-confirmed interpreter corrections are covered by ARM regression checks:

- C1:68BF / C1:6B46: A2/A9 test a blocking collision cell 16 pixels ahead.
  Enemy techs 14 and 240 previously travelled 13 extra updates; 38 travelled 7.
- CD:1918 / C1:423A: DE gates pose publication while pose dwell counters keep
  running. The program's current gate applies on the frame that sets it. This
  removes the 157-update discrepancy in enemy tech 129.
- CC:EBCC / C1:4F1A: opcode 07 restores the combatant's original movement
  speed and rate, including every addressed target. Player techs 28 and 76
  previously kept the faster movement selected by an earlier opcode.
- C1:762E / CE:30A3: coordinate mode 80 wraps the original byte dispatch and
  reads the cleared A094 role byte, selecting PC0. Player techs 52 and 54
  previously skipped the hop and ended the effect track.
- C1:53B0: homing movers choose the shorter turn across quadrant boundaries.
  The previous quadrant shortcut disagreed with the original routine for 8,192
  heading/target pairs. The replacement agrees for all 65,536 pairs. This removes
  the 55-update discrepancy in enemy tech 115; all four matched paths now have
  the same instruction intervals. Both combatant and effect movers share it.

All 56 enemy candidates complete. With empty co-actor roles, fifty-three match
instruction paths and sound cues. Supplementary fixtures for 23, 25, 49 and 79
assign source seats 3 and 5 to both co-actor roles and map them to port seats 4
and 5 before action preparation. All four then match paths and cues; 23 also
matches all eight checked timing paths and closes at 326 on both machines.
The combined comparison has 54 matching path/cue cases, with paths still open
for 75 and 111. Timing diagnostics remain for
25, 28, 49, 62, 79, 104, 111, 122, 141, 142, 159, 169 and 187.
These are open investigations, not evidence of complete animation parity.
RNG cursors alone do not establish identical action outcomes: the original can
consume combat randomness at a different point in action execution.

All nine player/combo candidates have matched interpreter comparisons. The
recorded path tails for 29 and 38 were inactive SNES cursors. The comparison for
81 selects its hit branch with main RNG cursor 9. Techs 55 and 95 require the
original alternate header to be forced in the diagnostic fixture; this checks
the interpreter but does not validate their natural outcome/variant selection.
Matching paths, motion and sounds does not establish exact refresh timing;
52 and 54 retain close-span differences of 5 and 7 updates in these replays.

Evidence is in build/matched-enemy-timing/verification.json. The final cartridge
SHA-256 is d95a6b21b7ca6791645b196bc3884654055a37fde9ca1b37abbf232fa78143fa.
The ARM unit cartridge passes 1,118,348 assertions and matches the cartridge
produced by python tools/build.py --tests byte for byte. The checkpoint replay passes
663 checks and all 106 captured images match the control build. All 372 distinct
player/combo/enemy action IDs complete in the native and exhausted-BG-tile labs;
their recorded pictures, palette, OAM, field tiles, objects and render state are
identical. This verifies tile-pressure behaviour in those fixtures, not visual
parity with the original console for every action and enemy formation.


## Matched miss variants and coordinate roles

The next comparison recompiles the affected engine and test files against the
recorded control object set. Relinking the unmodified engine reproduces the
control cartridge byte for byte, excluding concurrent asset and renderer edits
from this comparison. The verified cartridge SHA-256 is
87a3c71b4a812eb12fbf206462d346a604d88daa44aa43752d01cbb7210b094f.
Evidence is in build/matched-enemy-timing/followup-verification.json.

Five original behaviors are corrected:

- C1:E8E2 latches the miss-variant flag for each participant's effect header.
  Combo accumulation now retains it; the final participant's header cannot
  erase an earlier class-immunity miss. This corrects tech 95's alternate tracks.
- C1:F132 removes failed instant-death targets from the action mask and selects
  the fallback tracks only when the mask is empty. This corrects tech 55's
  fallback animation and preserves the landed branch when another target remains.
- A parked pose command for an absent combatant retains its cursor. Advancing
  that command created the extra path in enemy tech 75 and a late path difference
  in 111. Their recorded paths and sound cues now match.
- C1:50BA stores an object slide's travel bearing in both A355 and A5B5. Retaining
  that heading fixes the next sweep's direction in enemy tech 159. Its action
  closes at 469 on both machines, with matching instruction intervals.
- CD:0EBD selects effect 88, 89 or 8A: secondary target 7 selects 88, otherwise
  primary target 7 selects 89, otherwise 8A. Loading 88 unconditionally used the
  wrong program for enemy tech 122. Its checked instruction intervals now match.

All 56 enemy fixtures match paths and sound cues. Fixtures 23 and 25 explicitly
supply the two co-actors. The remaining set also selects original caster seat 3
through the enemy gauges, matching the port's physical slot order and co-actors
4/5. This clears interval diagnostics for 111 and 142; physical seat order matters
to the shared pose publisher. Timing candidates remain for 25, 28, 62, 104, 141,
169 and 187. Their frame spans are not certified as identical to the SNES.

The permanent replay command reproduces all nine saved seat-matched fixtures:
`python tools/checks/snes_enemy_tech_lab.py --techs 25,28,62,104,111,141,142,169,187 --lab-positions --caster-seat 3 --co-actors 4 5 --state-trace`.

The coordinate-role diagnostics for 49 and 79 install valid roles 4/5 on both
machines while retaining the captured single-target track schedule. Both then
match paths, cues and checked intervals. They isolate interpreter behavior;
they do not validate those techs' natural target-selection rules in every battle.

The three player fixtures copy original derived combat stats and main/critical
RNG cursors before native action preparation. None forces a hit or track header.
Techs 55, 81 and 95 now select matching paths, motion and cues. Tech 95 closes at
268 on both machines. Tech 81 closes at 389/388 and 55 at 607/596 (SNES/port), so
their remaining timing differences stay open.

An optional diagnostic hook counts original C1:423A pose-service visits separately
from video refreshes. Thirteen of fourteen captured casts retain exactly the
unpatched trace; tech 25 gains one refresh and is excluded from clock conclusions.
The counter confirms load-related stalls, including repeated object dwell values
in 28, but is not a universal script clock: waits and effect programs can advance
independently. It is not used to erase raw-refresh differences or add per-tech waits.

The final ARM cartridge passes 1,118,379 assertions and
16 original-ROM leaf tests pass, including every object slot/heading pair and
all target-dependent effect branches. The 372-action native/exhausted-BG replay
has no state, render-state or picture differences. The checkpoint replay passes
663 checks and all 106 captured images match the control. This verifies tinting,
layering, sprites and background preservation under tile pressure in those fixtures;
it does not establish complete SNES frame parity.

The normal repository game and test builds also pass through tools/build.py
with -ReuseAssets and -Tests -ReuseAssets. Including the current renderer changes,
the normal cartridge SHA-256 is
a1d704e1b30ed5de631a919dc7e4803604d1a284962b2912ac0abff80d5b091c.
Its ARM cartridge passes 1,118,379 assertions, the full 372-action BG-pressure
comparison has no state or picture differences, and checkpoint routing passes
663 checks. All 106 images match a control containing the same renderer changes.
The normal cartridge and its control are recorded separately under normal_build
in build/matched-enemy-timing/followup-verification.json.

### Matched timing clocks and shared pose phase

The seven residual enemy fixtures use caster seat 3 and co-actors 4/5. A new
C1:423A counter capture retains the complete unmodified cursor/sound trace for
25, 62, 104, 141, 169 and 187. The instrumented 28 differs on refreshes 208–210;
its counter measurements are excluded from timing conclusions. Both player
captures retain their complete unmodified traces, including the original stats,
RNG, paths and sound cues.

| Tech | Matched observation |
| --- | --- |
| Enemy 25 | The 138-refresh main-track interval contains 135 pose-service calls, matching 135 native updates. A separate track rendezvous remains phase-dependent. |
| Enemy 28 | Instrumentation changes three refresh samples. The unmodified replay remains the timing reference. |
| Enemy 62 | Six delayed intervals contain exactly the native update counts. The later program-completion rendezvous differs by one update. |
| Enemy 104 | The first 63-refresh wait contains 61 calls, matching the port. Later effect-program and held-pose rendezvous retain different phases. |
| Enemy 141 | All three differing intervals have matching pose-service/update counts: 1, 6 and 1. Raw refresh timing still differs. |
| Enemy 169 | The effect program advances independently of C1:423A. Its 148-refresh wait cannot be compared by substituting the pose counter for its clock. |
| Enemy 187 | All six early delayed intervals have matching call/update counts. The later effect-program rendezvous absorbs the accumulated refresh offset. |
| Player 55 | The sampled 11-refresh pose interval contains nine calls, matching nine native updates. Total replay spans remain 607/596. |
| Player 81 | The final pose starts with publication hold 0 on the source and 2 on the port. Identical starting states take 21 or 22 calls on both engines. Total spans remain 389/388. |

C1:423A and the actual compiled ARM pose publisher agree on all 44 captured
states from player 55/81 and all 43 steps of the two publication-phase sequences.
The comparisons include every combatant's mode, dwell, cursor, hold and latch,
plus the shared publication cursor and hold. The original animation pointer
at A1FE is mapped through E4:2800; A10E is not substituted for a native animation
ID. The permanent ROM-leaf test in tools/checks/test_combat_expansion_rom.py executes
the original 21/22-call cases. All 17 leaf tests and Ruff pass.

These measurements confirm no additional interpreter defect. They do not certify
complete refresh-for-refresh parity or justify per-tech wait adjustments.
The detailed interval report is build/remaining-seven-timing/verification.json;
pose-arm-comparison.json contains the 87 matched ARM results. No production C,
asset, storage or renderer change is part of this timing investigation.
