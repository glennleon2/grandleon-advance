# Post-effect arena restoration

The native battle scheduler now retains the source post-effect restoration
stage before resuming ATB, AI, reactions, commands or the battle outcome.
Scene 172 keeps its separate staging.

## Original routine

CD:04AA checks `$CCEA` after `$A013` clears and calls CD:0453. This is outside
the action span, not a bytecode pause or an extension of its damage popup.
CD:0453 restores `$0F80` bytes through CD:3ED2. With normal battle transfers,
CD:3F47 splits them into four `$0400`-byte-or-smaller uploads, each with its
own frame wait. CD:048C adds one display commit, CD:0492 calls the literal
15-visit wait at CD:3E3B, and CD:04A2 commits the restored palette. The
result is 21 refreshes. A negative low byte of `$99D2` bypasses the display
commit and the 15-visit wait, leaving five refreshes.

`test_boss_scheduler_rom.py` executes the original CD:0453 branch and reads
its transfer sizes and explicit wait operands. Hardware transfer, display
copy and wait callees are intercepted in the isolated leaf harness. It
checks effects 3F, 72 and the graphics-free 7B with ordinary and negative
arena kinds. It does not simulate the original CPU's variable frame overruns.

The unchanged original Giga Gaia recording closes tech 86 at opening-relative
frame 570, then enters the restoration transfer on frame 571. `$CCEA` stays
set until frame 591; ordinary logic resumes afterward. Lavos Inner closes
Destruction Rain at 566 and clears the restoration state at 588. The extra
entry-frame difference is the main-loop boundary. Unpatched CPU registers,
return stacks, wait latches and restoration state are retained in
`build/boss-clock/giga-cpu.json` and `lavos-cpu.json`. The oracle verifies the
original USA ROM before running; no ROM or live combat bytes are modified.

## Native scheduling

`effect_recovery` occupies existing padding in `CtBattle`; linked RAM sizes
are unchanged. It arms only for a completed effect program, after the action
closes. During restoration, the ordinary frame loop still presents graphics,
mixes sound, services feedback and advances an already-armed enemy movement
segment (CF:F978). It does not start a new movement leg, consume an ATB tick,
dispatch a reaction or accept a command. Pause freezes the restoration clock.
The pending victory or defeat is evaluated when restoration finishes, after
any pending enemy dissolve has completed.

ARM assertions cover both restoration lengths, graphics-free programs,
actions without completed programs, paused clocks, movement completion without
mode-handler visits, queued counters with unchanged ATB, deferred defeat and
victory, and the scene-172 exclusion. Animation bytecode, renderer, palettes,
nearest-colour selection, source coordinates and AI decisions are unchanged.

## Matched openings

The same-source control is SHA-256
`a82966c96344797c0dc9594e3db8fe167e9c9e5688528d677157703c212d4e1b`.
The corrected playable image is
`5a0bae26088d72e6579efeb3ddaee8cba5a74d1ca5f2388d30da041450876eeb`.
Both prepare the retained pass byte from the unchanged source entry state.
The comparison window, alignment and tolerances are unchanged.

| Boss | Control aggregate action-marker error | Corrected error |
| --- | ---: | ---: |
| Guardian | 57 | 57 |
| Heckran | 126 | 126 |
| Rust Tyranno | 29 | 29 |
| Son of the Sun | 216 | 45 |
| Dragon Tank | 94 | 94 |
| Slash | 150 | 45 |
| Giga Gaia | 464 | 191 |
| Lavos Inner | 462 | 231 |

All eight strict comparisons still fail. Giga Gaia's action count now agrees
within the window, and its frames with a foot difference over one pixel fall
from 230 to 146. Lavos Inner and Son of the Sun keep zero such foot differences.
The scores describe these opening fixtures, not complete phase or victory
coverage. Magus encounters are excluded.

The remaining first-action differences are unchanged: Giga Gaia's tech 86
shows damage 15 refreshes early, while Lavos Inner's Destruction Rain shows
it 12 early. Their original load work and variable script-visit overruns still
need a source scheduling model. No fitted boss delay or periodic script skip
is added to conceal those errors.

## Regression gates and cost

The corrected playable image is 17,448,680 bytes, 256 bytes larger than its
same-source control. Linked RAM occupancy is unchanged. No assets, buffers,
decompression steps or hot-path attributes change.

The release passes 40 non-Magus checkpoint fights over 129,895 observed
refreshes, with zero faults, avoidable clipping, missed commits or over-budget
commits. Peak measured frame work is 268,637 cycles against 280,896 available.
The debug-menu route passes 663 assertions; its 106 captured PNGs remain
byte-identical to the same-source control.

The complete immutable ARM unit cartridge is SHA-256
`de343efdc1d3d7ba7dbf61e922e5ed15b7451fc86028e6935b0b6451fc85f8ce`.
The mGBA libretro run passes 1,245,183 assertions with zero failed suites.
The three original-ROM scheduler tests, nine boss-reference tests, repository
Ruff and the touched C translation unit's `-Wshadow -Wmissing-prototypes`
checks also pass. Identity-bound reports and replay artifacts are retained in
`build/boss-clock/`.

Both 373-cast release sweeps complete with zero faults, missed commits or
over-budget commits. Native allocation peaks at 267,898 cycles (41 above the
control's peak); pressure allocation remains 274,409. All 372 distinct action
traces match the control and each other in script state, sound, tint, palettes,
priorities, tile data and pixels. The comparisons cover the action spans;
post-action scheduler waits are intentionally different.

The remaining entry-staging obligations are separately visible in the retained
opening traces. Heckran's follower feet start at `(104,156)` / `(200,139)` on
SNES and `(104,159)` / `(200,143)` native. Rust Tyranno's third party member
starts at `(159,145)` versus `(144,144)`, and the boss at `(128,79)` versus
`(128,72)`. Slash retains the previously documented follower-history difference.
These are not cleared by fixing the effect clock, and no coordinate correction
is applied without tracing the original entry events and follower state.

A separate read-only native entry trace is retained at
`build/boss-clock/rust-entry-native.json`. D9's three scatter scripts all
acknowledge before battle. Its third destination is the original literal tile
`(9,44)`; native `(144,704)` and source `(159,705)` both lie in that tile.
Thus the observed sub-tile difference alone does not establish an incorrect
D9 destination or justify a boss-specific coordinate snap. Matched entry
history remains necessary before changing that movement rule.

The standard `python tools/build.py --tests` unit cartridge is
byte-identical to that immutable unit image. The required
`tools/checks/emulator_test.py --unit` Qt replay independently passes the same
1,245,183 assertions with zero failed suites. A fresh strict playable build
from the current workspace also matches the tested release byte for byte.
That build is published at `build/Grandleon Advance (USA).gba`, with matching
ELF, symbols and map, under the shared build lock. The prior artifact set is
preserved under `build/boss-clock/previous-playable/`. The final binding of
source hashes, cartridges, comparison results and reports is
`build/boss-clock/verification.json`.
