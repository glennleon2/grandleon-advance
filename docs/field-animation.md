# Field and cutscene animation

The source is the headerless USA ROM, SHA256
`06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`.
REA evidence is retained locally under `build/re/`.

The [Fair cutscene audit](fair-cutscene-fixes.md) covers the subsequent
movement/priority scheduling fixes, pose yields, extended action tables,
paired candy path and presentation timing measurements.

## Animated background chips

The former extractor baked only the first animated-chip pose into each map.
The native data now retains the tileset animation descriptors at FD:F290,
their relative records at FD:F310, and the tileset's seventh graphics packet.
Each record replaces four original chips. FD:DE98 initializes its source
accumulator and expands the rate and source words into the writable
`7F:0400` table. FD:E022 alternates six-track groups on every other field
update, selects the phase from the old accumulator, then adds that phase's
current rate. Zeroing a rate holds that track when it next reaches the
corresponding phase. Restoring the rate advances from the held accumulator.

Animated chips own separate GBA tile slots even if the initial image is blank
or identical to a static chip. All poses contribute opacity and layer coverage.
Merged BG1/BG2 tiles also retain their animation, including an initially opaque
front chip becoming transparent and revealing the back. Each patch records
its source track. Where a composite uses two independent tracks, the
extractor emits their combinations so either track can pause on its own.
The shipped event packets write rates only. The service audit checks that
assumption because the native patches bind the source art at extraction.

The renderer uploads changed 4bpp tile runs at VBlank through DMA3. The current
catalog uploads only the changed tiles. The patch tests check that even an
update to every track fits the DMA queue.
Scene entry resets the clock; dialogue and combat keep it advancing, while
full-screen menus pause it and resume the retained phase. A
separate service implements the original palette animation: 106 tracks assigned
through the original headers to 280 maps, including Truce Canyon's water.

`tools/checks/test_field_tiles_rom.py` executes the original FD:DE98 and FD:E022
instructions for all 64 tables and checks the DMA addresses and accumulator
through a stop and restart. `tools/checks/test_field_animation_assets.py FieldAnimation`
checks slot ownership, independent composite phases, VRAM limits and upload capacity.
`tools/checks/field_animation_route_test.py` checks actual native VRAM across 100
updates, verifies visible banner pixels change, and checks menu pause/resume.
It mounts prepared FRAM entry fixtures before cold boot and uses ordinary
controller input thereafter. No live game or graphics memory is patched.

## Scripted actor animation

When AC interrupts a finite action, the retained animation is the source
`$1680` base, not the finite action in `$1781`. This matters in the Fair's
pendant-search loop: a collision pose previously became an explicit loop and
Marle slid through her later walks. The common VM now preserves that base for
all actors. `tools/checks/test_cutscene_animation_rom.py` checks the original leaf and
`tools/checks/marle_pendant_animation_test.py` exercises the collision and pacing on
the native cartridge.

C0:5614 selects animation when normal movement is issued. It releases an AC
held assembly to its retained action, respects explicit loop/once actions,
and selects idle/walk/run from the quantized velocity and source actor type.
C0:568B restores automatic idle on arrival. Non-animating vector moves and
jumps retain their explicit poses. Selection belongs to the VM; the renderer
no longer overrides every translating actor with a walking pose or leaves
an AC shape frozen during an ordinary scripted walk.

The follower controller also preserves animation ownership. Original
C0:A171/A18C/A1E9 change the action and its cursor/countdown without writing
the script-mode byte at $1780. The host previously marked every follower
idle or walk as an explicit script loop. A later cutscene's normal mover
then retained that idle loop, causing Marle to slide. The host now changes
only the controller-owned action. An AC assembly remains separate from its
retained action, and deliberate script loops and non-animating moves keep
their original behavior.

`tools/checks/test_cutscene_animation_rom.py` executes the original 65816 selectors
to check ownership, walk/run thresholds, retained phase, arrival idle and
explicit holds. The full opening replay now observes actual ordinary Marle
following followed by the candy and Telepod approach scripts. The helper
`tools/checks/cutscene_animation_probe.py` checks their native action and timer,
decodes Marle's hardware OAM/VRAM pixels, and requires multiple original
walk/run poses with matching source-duration phases. Its named source-PC
windows exclude deliberate held vectors, jumps and the initial bump.

The verified native route contains 547 ordinary follow samples before those
scripts. Candy approach/return show four/three distinct source OBJ poses;
Telepod approach/departure show four/three. All four windows retain source
duration-phase matches in actual hardware OAM/VRAM. These observations add 225
checks to the 462 route checks and 302 dialogue-pointer checks. The probe's
thread stride is the compiled ARM DWARF size 34, rather than an assumed
4-byte-rounded size 36; actor size 48 and the field offsets were checked
against the same ELF.

Finite AB/B7 actions also retain the underlying action independently of an
AC assembly. Original C0:2E9A/2F01 use $1781 for the finite action and keep
$1680 as the action to resume; its FF sentinel restores automatic idle.
The host formerly treated the held assembly number as that resume action.
The original CPU tests cover both handlers and retained FF/00/01/17 bases.
This source/runtime coverage is separate from the uninterrupted Fair replay;
reinvoking Marle's bump after it has set chapter6 is not a natural second
bump, because the original touch function skips its body in that chapter.

## World-map walking

The world miniature selects action1 for an active step and action0 when
stopped or blocked. Advancing the clock alone left it on the idle action
after the renderer began respecting explicit action selection. The native
controller now uses the original four-direction cycle, including the
alternating starting leg and completion of an eight-pixel step after release.
Original C2:3953/3987 and C3:E14C provide the walk/idle selectors and the
four eight-frame dwells. Field actors retain their separate controller.

`tools/checks/world_movement_animation_route_test.py` checks all four directions,
release/restart and a blocked step. It decodes actual native OAM/VRAM and
matches the twelve directional miniature assemblies directly to the ROM.
Its report is `build/world-movement-animation-test-report.json`.

## Marle's placement, scatter and return

C0:42BA initializes the leader's arrival coordinates before C0:4366/4370 copy
them into followers. The port placed the leader after the startup scripts,
allowing Marle to copy the map origin and later travel back from offscreen.
The loader now performs the original placement in order, while later script
placement commands still control their actors normally.

D9/DA formerly used a generic slow coordinate mover and an immediate control
unlock. They now execute the original bytecode templates from ROM C0:5D37
and C0:5D50, as copied by the source engine to 7F:3700/3720/3740/3760.
These set speed40, their collision/snap modes, animation ownership and the
shared completion counters. Completed scatter/regroup clears the follower
history cursors, so returning from the candy counter cannot replay stale
movement from a different starting position.

The actual New Game route checks Marle joining and the complete candy event.
At the return she is beside Crono and retains priority30/20, matching the
original candy-finished WRAM capture; her lower body stays behind the counter.
Separate two-member entry fixtures check three locations and Gato's battle
formation. They establish battle start, not a complete Gato fight.

Reproduction:

```powershell
python tools/checks/test_field_animation_assets.py FieldAnimation
python tools/checks/test_cutscene_animation_rom.py
python tools/checks/field_animation_route_test.py --base-save build/test-fixtures/three-files.fram
python tools/checks/world_movement_animation_route_test.py --base-save build/test-fixtures/three-files.fram
python tools/checks/animation_story_route_test.py
```

Relevant retained evidence: `rea-cutscene-animation-mcp.json`,
`actor-animation-party-bytes-20261023.json`,
`field-bg-anim-rea-complete-20261023.json`, and
`field-bg-anim-source-trace-20261023.json`. Native reports are
`build/field-animation-test-report.json` and
`build/animation-story-test-report.json`.
