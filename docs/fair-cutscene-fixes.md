# Fair cutscene and pacing audit

The original USA SNES ROM and retained controller-reached SNES snapshots are
the reference. No downloaded save was necessary. REA disassembly under
`build/re/rea-fair-*-20261025.json` and
`rea-field-update-order-20261025.json` records the relevant original routines.

The event runtime now executes scripts before integrating their movement, as
C0:00C4/00D3 does. An accepted actor-script request cancels the previous motion
ticket. This prevents old follow/wander movement running underneath a newly
started cutscene. Held-pose AC and the five visibility commands advance their
PC and yield the visit, preserving pose beats that were previously collapsed.
Intentional explicit loops retain their source ownership.

The candy approach uses the original free-movement choreography. The source
deliberately disables map collision for Marle here. Movement and the resulting
counter priority now commit in the same displayed frame. The paired replay
checks all 23 approach updates, the original counter priority boundary and
collision gates. The different starting follow trails leave a maximum19/16px
path difference; this is not a claim of identical whole-scene SNES timing.

The extractor retains 128 actions for playable characters, including Ayla's
action 51 hex used by the Fair drinking performer. Formerly actions above 63
were discarded and rendered as idle. Gato's E7 camera command now arms, waits
for arrival and then releases the script, rather than being ignored. The
handheld viewport uses the original one-pixel seek speed with its own bounds;
its travel duration can differ from the SNES viewport.

Rendering uses ordered tile-cache allocation and validated actor/palette hints,
32-bit overlap masks, cached animation phases, channel lookup tables for flashes
and bounded map-copy redraws. The naming screen's static windows/keyboard are prepared at extraction;
portrait overlays use aligned transparent word blits. These changes preserve
the source animation clocks and do not skip simulation updates.
The Telepod's handheld crop now eases between player and apparatus framing;
the former 80px cuts when control changed forced full-view redraws mid-cutscene.

Use **Start + Select → Marle's candy stop** to repeat the candy event, or
**Telepod with Marle** for the demonstration and gate sequence. The same named
entries are available through `tools/checkpoints.py` and Python fixtures.

Verification commands:

```powershell
python tools/checks/leene_animation_audit.py --all-cases
python tools/checks/animation_story_route_test.py
python tools/checks/test_cutscene_animation_rom.py
python tools/checks/emulator_test.py --unit
```

The six-scene audit covers 1,070 reachable source instruction sites and 144
observed/static animation-table pairs. All 21 Fair controller fixtures pass.
Their timeline records and matching source tables do not establish full paired
SNES timing or pixel equivalence for every branch. Candy has its separate
paired source path; the ordinary story replay covers joining, candy, Telepod,
the time tunnel and the first battle. Gato has separate fight/song fixtures.

`g_present_debug` and its 32-entry history latch display-commit intervals before
audio mixing. Frame callbacks can observe main-loop snapshots on either side
of a variable-cost audio IRQ, so those snapshots alone are insufficient to
prove a dropped display update. The pacing report records actual VBlank gaps,
and separates the first two display commits of a scene load from steady
field updates. The steady Fair, joining, candy and Telepod groups must commit
every VBlank, as must naming entry and return. Cold Fair/Telepod entry is now
bounded to two VBlanks. See [loading and naming changes](loading-naming-performance.md)
for the resident field graphics, shared ROM scene data and exact timing scope.
This is emulator validation; physical GBA hardware has not been tested.

Individual actor cycle profiling is opt-in with `tools/build.py
-ReuseAssets -ProfileActors`. Its timer reads previously ran for every visible
actor during normal play. Whole-frame render and audio counters remain enabled.
