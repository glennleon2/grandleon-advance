# Opening route: original-ROM evidence and acceptance checks

This file separates observations of the original USA SNES ROM from tests of the
GBA implementation. Passing the original route proves the comparison baseline;
it does not prove the GBA port has equivalent behavior.

## Reproduce the original baseline

The local, headless `tools/snes_oracle.py` frontend calls the portable SNES9x
libretro core. It verifies the same USA ROM SHA256 as the asset extractor. It
drives ordinary controller input and reads WRAM/VRAM/video; it does not patch the
ROM, change story flags, teleport actors, or write emulated RAM.

Official core download:
`https://buildbot.libretro.com/nightly/windows/x86_64/latest/snes9x_libretro.dll.zip`

The downloaded core reports `Snes9x 1.63 fae2fea`; GitHub resolves the short
revision to [fae2fea08f74180759ef540ee94259213f503480](https://github.com/libretro/snes9x/commit/fae2fea08f74180759ef540ee94259213f503480).
The ABI is defined by [libretro.h](https://github.com/libretro/libretro-common/blob/master/include/libretro.h).

| Local file | SHA256 |
|---|---|
| `tools/oracle/snes9x_libretro.dll.zip` | `e4bffbfd1c2f68c0d5795f68027933c63884e2f433a32e3d851e3048d88fb549` |
| `tools/oracle/snes9x_libretro.dll` | `94ea280e5740ef2def437e8b8a01dc0c840a51db20caae7823bdf92df5471e20` |

The buildbot URL is mutable; compare the recorded hash before treating a later
download as the same oracle. The core stays under ignored `tools/oracle/` and
does not create another playable GBA ROM.

```powershell
python tools/snes_oracle.py --route data/opening-oracle-route.json --capture build/oracle/route-complete
python tools/snes_oracle.py --load build/oracle/route-mom-firstline.state --route data/opening-oracle-allowance.json --capture build/oracle/allowance-complete
python tools/checks/test_collision_rom.py
```

The main replay passed from power-on through the Telepod introduction in 14,965
SNES frames. It captures PNGs, raw 128 KiB WRAM, native core states, and JSON
metadata in ignored `build/oracle/`. Final WRAM SHA256:
`7cb13d10b14a64f2ea8094339205096aa7fbb38caf03781d2617805e7609de90`.
The allowance branch separately reaches 600 G and checks the one-time flag.
The route syntax is bounded, parsed without `eval`, and expresses SNES button
masks, not GBA keys. GBA input mapping is a separate port adaptation.

The original navigation recipes used as initial leads are MIT-licensed
[Belthasar recipes](https://github.com/TemplarServant/BelthasarProject/tree/9dcdf6261fa1b85ad282bfa82222350008633032/tools/recipes).
The checked-in recipe here was actually replayed on the original ROM, and the
asserted checkpoints below come from that run.

## Scene and state checkpoints

Coordinates in this table are original global map coordinates, not screen
coordinates. Source field positions have four fractional bits. For example,
`$1880=2303` means `143.9375` pixels, rather than exactly 144.

| Step | Scene ID | Original observation |
|---|---:|---|
| Mother first calls Crono | 271 / `0x10F` | Black-screen opening; story 0, player locked, initial gold 400 |
| Crono wakes and becomes controllable | 2 | Story 3; actor 1 / WRAM index 2; foot `(394.25,143.9375)`; plane 1 |
| Downstairs arrival | 1 | Actor 2 / WRAM index 4; foot `(200,103.9375)` after load |
| Mother intercepts Crono | 1 | First conversation starts near foot `(200,121.9375)`; includes Lucca naming; gold remains 400 |
| Mother allowance | 1 | Second conversation gives 200 G once; gold 600, `$7F0140=03` |
| Leave house | 496 / `0x1F0` | World 0 / 1000 A.D.; source world spawn `(440,280)` |
| Enter fair | 5 | Actor 1; foot `(392,735.9375)`; story 3 |
| Bell plaza before bump | 439 / `0x1B7` | Still story 3; Marle follows her original scripted route |
| Collision and pendant retrieval | 439 | Story 6; item `D6` in inventory `$7E2400`; globals `$54=60,$55=12` |
| Return pendant, accept companion | 439 | Story 8; party `$7E2980..82=00 01 80`; `$55=1A` |
| Fountain girl says show is ready | 5 | Object 17 activate function; `$55=9A` (bit 7 set) |
| Candy stop and attempts to drag Marle | 439 | `$55=BA` during the tested drag sequence, then `$55=B2` after purchase |
| Telepod introduction | 8 | Actor 3 / index 6; foot `(136,155.9375)`; Taban opening dialogue; story 8 |

Before opening scene 271 starts, the only nonzero bytes in the 512-byte global
story bank are `$54=80,$61=01,$1CE=01,$1DF=80`. In particular, `$54` bit 7 is a
real new-game seed needed for Marle's initial behavior. Initializing all flags
to zero silently removes that behavior. After waking, `$00=03,$142=40` are also
set. Mother's initial conversation sets `$140` bit 0; allowance sets bit 1.

The world mover is a separate source engine. Its position lives in the lead
object's pixel words (world 0 `$0D84/$0D88`), rather than the field actor position
table. The generic JSON field-position display should not be used as a world
coordinate assertion.

## Original map transitions

Decoded directly from the verified local ROM's exit records at file `$250000`.
The shown destination Y includes the record's half-tile adjustment and the
conventional source foot offset; the native fractional foot can end in `.9375`.

| From | Exit `(x,y,w,h)` | Destination | Arrival `(x,y)` | Facing |
|---|---|---|---|---|
| Bedroom 2 | `(368,208,16,32)` | Downstairs 1 | `(200,103)` | Right |
| Downstairs 1 | `(144,48,16,32)` | Bedroom 2 | `(328,199)` | Left |
| Downstairs 1 | `(160,208,32,16)` | World 0 | `(440,280)` | Down |
| Fair 5 south | `(368,752,48,16)` | World 0 | `(424,232)` | Down |
| Fair 5 north | `(368,320,64,16)` | Bell plaza 439 | `(392,335)` | Up |
| Bell plaza 439 south | `(352,352,80,16)` | Fair 5 | `(392,367)` | Down |
| Bell plaza 439 north | `(368,16,48,16)` | Telepod 8 | `(136,191)` | Up |
| Telepod 8 south | `(96,224,64,16)` | Bell plaza 439 | `(392,47)` | Down |

Other fair exits are present in the ROM: scene 5 east to Tent of Horrors 434;
scene 439 west to Gato 6 and east to dancing grounds 7. These need distinct
interaction and minigame/battle coverage; extracting their maps is insufficient.

## Collision evidence and limits

`src/field/collision.c` implements point-level shape and plane evaluation from source
`C0:9AD3..9C5B`. Its 66 slope selector bytes were checked byte-for-byte against
the local ROM. The algorithm was also checked against the independently
assembled [bank C0](https://github.com/dscotton/ct_disassembly/blob/main/bank_C0.asm).
The pinned Belthasar [collision dossier](https://github.com/TemplarServant/BelthasarProject/blob/9dcdf6261fa1b85ad282bfa82222350008633032/disasm/notes/collision.md)
was a cross-reference; claims of its oracle test counts are not local test results.

`tools/checks/test_collision_rom.py` independently executes the original routine's
machine instructions in a bounded leaf interpreter, then regenerates 32 hashes
over all 8,192 integer pixel points of shapes 0..31. The native C test computes
the same hashes from the GBA evaluator. Plane tests separately cover transition
planes and IGNORE_Z. Real shared-house map stair fixtures test:

- Tile `(23,13)`, shape 23: nominal open half has plane 0 and blocks; nominal
  solid half has plane 1 and passes. A Boolean "shape is solid" mask is wrong.
- Tile `(14,29)`, shape 22: solid-half plane 2 needs raw prop2 bit 4, retained
  as `mover` bit 1. Dropping that bit breaks the stairs.

Source body feelers extend 7 pixels left/right and 7 pixels upward from the
foot. The native point evaluator alone does not implement source movement:
directional feelers, cross-axis sliding, actor collision, fixed-point speed,
trigger staging and edge bounds belong to the world/field mover.

The mover probes the original 12.4 foot word, one subpixel above the feet
(`y*16-1`), so a wall tile that starts on row `y` stops feet at `y`, not `y-1`.
Script moves to a tile or object (`94..98`, `A0`, `A1`, `B5`, `B6`; handlers
`C0:4F61`, `5129`, `5215`, `534A`) run in bursts: between bursts they test
arrival on tiles (exact for coordinates, within one tile for objects), otherwise
they head from the object's tile to the target tile for one cadence (`$1000`) of
frames. A move therefore ends where its last burst stops; Crono's jump out of
bed ends at x `394.25` after four 17-frame bursts, not at the tile centre.
With `$1C81` bit 0 (coordinates) or bit 1 (objects) set, an arrived mover then
steps 1 px a frame onto the tile's foot centre (`C0:305D`) or the target's pixel
(`C0:30B3`). The per-frame mover (`C0:A810`) moves party members freely
(`C0:AAFD`); every other object uses `C0:AA07`, which refuses a step into a new
16 px tile after a burst's first frame and ends the burst there (vector moves
set `$7F0B00` to `$80` and stay free). Without that rule the Telepod's
speed-240 sparks overshoot their tile every burst and never arrive.
`87` reloads the `$1001` countdown, so the next visit is one cadence later.
After both fixes, a 684-frame bedroom walk from `build/oracle/bedroom-free.state`
matches the original's player position on every frame (the original pauses its
whole loop for nine frames mid-route; the comparison skips those).

Actual original staircase observations demonstrate cross-axis sliding:
DOWN+B for 16 frames from `(336.25,159.9375)` ends at
`(328.25,177.9375)`; RIGHT+B for 48 frames from `(328.25,195.9375)` ends at
`(372.25,228.9375)`, followed by UP+B to transition downstairs. An implementation
that clamps each axis without sliding cannot reproduce this staircase route.

World terrain uses two top property nibbles at the prospective 8-pixel step's
`(cx-1,cy-1)` and `(cx,cy-1)`, with block mask `3`. Bit 2 is a trigger, not a
blocking bit. Ground `(440,280)` top pair is `[0,0]`, passable `(440,272)` is
`[4,4]`, coast `(456,280)` is `[0,1]`, and water `(480,280)` is `[2,2]`.
The static ROM BG2 terrain grid matches all 768 Truce crop cells checked against
the original runtime WRAM; the whole 512-byte property packet also matches.
The original world mover chooses cardinal priority Up > Down > Left > Right,
walks 1 pixel/frame and completes 8-pixel steps after release.

## Bedroom wake-up: music and Crono's pump

Measured on SNES9x with `tools/snes_oracle.py` (sound shadow `$1E00-$1E03`,
story `$7F0000`, Crono's action `$1682/$1683/$1782`) and on the cartridge in
mGBA, both from New Game through scene 2 (script 324).

**Music.** Scene 2's object 0 starts song `$0F` as the room loads. Mother's
object (o8 f0, body `03D5`) sets story 3, then runs `EE` (C0:3CE0), which
holds that object until the driver reports no music voices playing, and only
then issues `EB 00 00`, `ED`, `EB 80 FF` and `EA 1E`. So the house theme `$1E`
waits for `$0F` to end, not for a room change: the SNES starts it 2,304 frames
after `$0F` (song upload included) and, with dialogue advanced as soon as it
allows, 1,039 frames after Crono gets control, still in the bedroom if he
has not left. The downstairs scene's own `EA 1E` (scene 1, body `0068`) plays
it on arrival when he leaves earlier. The cartridge follows the same rule:
`$1E` 2,263 frames after `$0F` starts, in the bedroom when Crono stays.

**Pump.** Crono's object (o1 f5) runs `AA 20`, `AD 05`, `B3`, `A6 01`,
`AA 0B`, `AD 03`, `5A 03`, `87 00`, `E3 01`. Each object visit is 17 frames
here. Two original rules decide what is seen:

- `A6`/`A7` (C0:5545/5557) store the facing, clear the action timer `$1601`
  and return carry clear, which ends the visit (dispatch loop C0:5A93). The
  standing pose from `B3` therefore holds for one visit, 17 frames, before
  `AA 0B` starts the pump.
- `AA` (C0:2E67) zeroes both the step `$1681` and the timer `$1601`. The field
  ticker (C0:C98D) treats a zero timer as expired, so the first frame already
  advances to step 1 and step 0 appears only after the cycle wraps. Action
  `$0B` is frame 108 for 15 frames, then 109 for 20, so the pump shows
  109 (20 frames), 108 (15), 109 (16). Control returns after `AD 03`
  (51 frames) and the field engine sets the standing action on the next
  frame.

SNES: `AA 20` at frame 5013, `B3` +85, `AA 0B` +17, control +51. Cartridge:
the same 85 / 17 / 51 frame steps. The renderer starts every multi-step field
action on step 1 (`animation_phase`, `src/render/render.c`); battles keep their own
timing.

## GBA acceptance route

The completed pre-combat ARM world regression passes ordinary controls from new game through
the Truce Canyon landing and mandatory battle request: waking, both curtain toggles, downstairs/Mother,
Truce, Fair, Marle's collision, pendant pickup/return and joining, fountain
dialogue, waiting through the candy purchase, Lucca's invitation, Crono's
demonstration, Marle's disappearance, the dropped pendant, the original time
tunnel and canyon landing. The run uses no story writes,
direct event activation calls or actor teleports. That pre-combat core cartridge
passed 7,711 assertions in mGBA; these include per-frame curtain invariants,
33 party-trail assertions, original title checkpoints and portal bounds/hash
fixtures. This is distinct from rendering the route in the
playable cartridge; its GDB replay and PNG checkpoints are tested separately.

The completed pre-combat actual-video replay passes 64 checks from new game through the mandatory
Blue Imp battle request, using ordinary Start/confirm input through startup.
It verifies live repeating DMA0 for both the circular field portal and the
standalone affine tunnel, persistent story/party data, Crono's controllable
landing at (136,176), and an untouched encounter-completion flag at the boundary.
The launch ROM SHA256 is
`e876cddf6fc0c54e9d233ebe86fdd98833ca44f875c53b893a240f8fa88963bf`;
the harness confirmed that file still matched at completion. Later builds need
their own replay.

The first Blue Imp encounter now has a native battle consumer. It supports
physical ATB attacks, Active/Wait mode, queued commands/targets, source AI and
counters, restorative/cure/revive items, defeat/victory, source rewards and
XP/TP/stat progression, and the original D8 acknowledgment back to the field.
Cyclone uses the original spatial radius. Its command, target and status panels
use the same compact 5x7 font as the field UI. Original data and arithmetic
checks are documented in [battle data](battle-data.md).

The current full-title controller route passes461 checks in actual mGBA video:
pause/resume, empty consumables, target cancellation, forbidden
L+R escape, real attacks/enemy actions/deaths,6XP/3TP/36G exactly once,
original D8 acknowledgment and flag146, then a physical west exit to scene112.
The combat build SHA256 is
`fbc53e06597d29ed2259f76b6159356e2ac888bcf13ad853f4b2c7d6b9689e84`.
The expanded ARM test cartridge passes38,676 assertions, including Cyclone,
item consumption, original level growth, pose timing, movement cadence and
counter/death timing. The route also covers seven animation checkpoints;
victory rewards render on consistently aligned compact-font lines. Its isolated
fixtures are distinct from the no-state-write controller replay. Both
frontends retain launch hashes; earlier Qt route reports identify their own
builds. The current full-route report is the actual-video replay. Gato's AI is
parsed and a counter is regression-tested, but a complete Gato fight is unverified.
Full combat still needs elemental/resistance rules, status timers and extra
effects, additional AI instructions, double/triple-tech execution, other
character/weapon poses, arena pathfinding and complete effect tracks. Entering lower Truce Canyon
does not establish traversal of its entire map or subsequent encounters.

`tools/checks/gba_route_test.py` captures the real video callback from official mGBA
libretro build `0.11-212-7a12d6d` (DLL SHA256
`083acf829e6552348e6b8c80bd3414e817d86bc31d0f63de69a5af965e5a3556`).
Both checked tunnel stages match the original screenshots exactly in RGB5:
counter 24 and 408, source crop (8,32), size 240x160, zero differing pixels.
Snapshots at the libretro frame boundary can describe the next prepared
update; a neutral frame presents the checked counter before its PNG is taken.
The Qt0.10.5 debugger and actual-video replays are separate checks.

The original dispatcher allows five successful handlers per actor visit
(`C0/0BCA`, `C0/5A93..5ABA`). The prototype's 32-op cap exhausted a shared-local
ambush timer before the canyon landing released control. Restoring five fixes
that port defect; the regression requires a controllable landing while the
timer is below FF, then reaches the original D8 battle request by walking west.

The no-drag candy branch ends at `$55=92`, independently replayed on the original
SNES. The earlier exploration baseline's `$55=B2` also carries the optional
drag flag. Both are valid completed-purchase states; the test checks the branch
it actually plays.

The original object0/function1 map-entry runner (`C0/56C8 -> C0/595C`) must run
after the function0 initializers, before resuming object0's startup continuation.
Skipping it omitted the curtain save-buffer copies. The restored native maps
now match every original tile, including offscreen buffers, after waking,
closing and reopening:

| State | BG1 FNV1a | BG2 FNV1a | BG3 FNV1a |
|---|---:|---:|---:|
| Awake/open | 1151229647 | 1482347478 | 210140261 |
| Closed | 3132395433 | 3627686916 | 2749461413 |
| Reopened | 1151229647 | 1482347478 | 210140261 |

Each hash covers 4,096 original 16-bit entries in little-endian byte order.
Hashes are checked against unmodified SNES WRAM captures. The native hardware
renderer streams the mutable tilemaps directly; curtain edits update the
hardware screen blocks without recomposing a bitmap.

Run the current `build/Grandleon Advance (USA).gba` in mGBA and verify the following
with ordinary controls. Debug teleports or flag writes are useful for isolated
unit tests, but do not replace this route.

1. Power-on: mother's calls, bedroom reveal, mother/cat/Crono scripted motion,
   curtain/map edits, sleep/wake animations, and input lock/release.
2. Walk around the bedroom furniture and descend the diagonal stairs. Return
   upstairs and descend again; do not replay the opening or lose story flags.
3. Mother's intercept, Lucca name prompt, optional allowance exactly once,
   repeated ordinary dialogue and 400/600 G accounting.
4. Walk through the front door, across the original Truce overworld path and
   enter the fair. Coast and water must block; house/fair return entries work.
5. Reach the bell plaza, bump Marle, handle all dialogue pages, retrieve and
   return the pendant, choose to join, and check following/map-transition state.
6. Talk to the fountain girl after Marle joins. Northern blockers disappear;
   candy stop supports waiting as well as both drag complaints and completes.
7. Enter the Telepod area, see Taban/Lucca's original staging, perform Crono's
   demonstration, allow Marle's attempt and pendant reaction, collect the
   pendant, traverse the native time tunnel, and land in Truce Canyon. Walk
   west to the original ambush. Complete the native Blue Imp fight, check its
   source XP/gold/TP rewards and persistent HP/MP, dismiss results and resume
   the original event script. Verify that the completion flag is set by that
   script, then walk through the west exit into the lower canyon. This extended
   controller portion passes in the current actual-video mGBA replay.
8. Visit optional fair attractions: bell, racing, cat, lunch, Melchior shop,
   Silver Point exchange, soda, Gato battle, Tent of Horrors, and dancing. List
   unsupported interactions explicitly until their native systems are present.

Remaining comparisons include exact source frame timing, source movement and
camera boundaries, live layer/animation changes, remaining battle/minigame mechanics,
audio, naming UI, save/load, and intentional original-game bug fixes. None is
established merely by completing extraction, original replay, or VM unit tests.
