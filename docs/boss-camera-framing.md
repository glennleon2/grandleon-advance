# Battle camera clipping

The battle camera can leave a combatant clipped while travelling to a target
that accommodates the selected formation. While it does, the pan changes speed
every `CT_PAN_HASTE` (2) frames instead of every `CT_PAN_HOLD` (4), so it
catches up sooner without a jump ([camera panning](camera-panning.md)). The
target, room limits, source pannable area, action selection and
oversized-formation crop are the same either way.

An earlier version moved the view at once to the nearest place that showed the
whole formation. That kept clipping at zero but moved the view by up to the
whole overlap in one frame, which read as a jolt at the start of attacks.
Section "Measurements" below describes that version.

The change does not alter source coordinates, AI, script execution, RNG,
animation timing, palettes or tint. Scene 172 retains its separate stage camera.
The Eclipse battle retains its existing view lift.

Clipping diagnostics intersect actor bounds with the original 256 by 211
pannable area before testing whether the handheld could display the selected
span. This preserves the source's deliberate offscreen art, including Dragon
Tank's charge, while detecting avoidable handheld clipping. Raw clipping counts
remain available. `boss_runtime_test.py --require-framed` fails when avoidable
source-visible clipping outlasts the pan that follows it: more than
`CATCH_UP_FRAMES` (16) frames in a row.

## Sustained poses

The party's starting poses keep a short spin from rocking the camera. A held
pose can extend beyond that stance for much longer. When the formation fits
and its target height is stable, `battle_pose_fit` also checks the current
party poses. Four consecutive updates clipped at the same edge allow a small
pan on the next update. The pan moves the minimum distance that holds both
the original formation and the extended pose inside the field. Returning to
the original animation does not by itself move the view back.

The runtime test used 1,600 refreshes per checkpoint or the end of battle,
whichever came first. Five fights previously exceeded the 16-frame limit.
The longest continuous clipping runs in frames were as follows.

| Checkpoint | Before | With sustained pose tracking |
| --- | ---: | ---: |
| Yakra | 22 | 4 |
| Ozzie | 156 | 9 |
| Golem Sisters | 35 | 4 |
| Rust Tyranno | 21 | 5 |
| Lavos at the Ocean Palace | 210 | 4 |

All 43 SNES boss checkpoints selected by `boss_runtime_test.py` passed
`--require-smooth --require-framed` over 65,510 refreshes. This test
excludes the two Magus checkpoints and the DS locations. The longest
clipping run was 15 frames. Peak cost was 241,230 cycles, with no faults,
late commits or budget overruns. Nizbel II also passed the separate check
for a stationary attack start.

## Measurements

The final immutable cartridge is SHA-256
`d4e4ecd66e6f46ed14a8f8dbaf458a713c6fcda969eb58a693b0ada640d4db59`.
Its controlled pre-change cartridge is
`21a8905eb57b4f98271046d0aa9dd2138599b8b66edecfce5936201d5c5f58bb`.
Cartridge size increases from 17,446,152 to 17,446,408 bytes: 256 bytes of code
and alignment, with no added persistent RAM, decompression or storage format.
No hot-path attribute changes.

The standard `python tools/build.py` build passes and produces that
exact final cartridge hash. Its measured EWRAM use is 259,820 bytes and IWRAM
use is 30,656 bytes, identical to the controlled pre-change snapshot.

Four 2,000-frame opening recordings preserve all combat fields, with camera
coordinates and drawn rectangles excluded from that comparison. In the
1,900-frame comparison windows, avoidable clipping falls from 10 to zero for
Dragon Tank, 35 to zero for Slash, nine to zero for Giga Gaia and one to zero
for Lavos Inner. These recordings establish the framing correction, not SNES
timing parity.

Both final 373-cast tech sweeps complete without late commits, over-budget
frames or script faults. Peak measured costs are 267,857 cycles with native
allocation and 274,409 under allocation pressure, below the 280,896-cycle
frame budget. All 372 distinct paired traces match in combat state, sound,
palettes, tint, priorities, tiles and pixels. The final camera also matches
the initial clipping correction across all 372 traces. That comparison catches
the zero-velocity turnaround case that a velocity-only fast path misses.

All 40 non-Magus checkpoint fights pass the bounded runtime sweep: 129,824
observed frames, no avoidable source-visible clipping, faults, late commits or
over-budget commits. Peak cost is 267,894 cycles. Observed fight lengths,
action counts and entry waits match the controlled unoptimized camera fix.

The final checkpoint replay passes 663 assertions; all 106 captured PNGs are
byte-identical to the controlled pre-change build. Nizbel II's first attack
retains camera (8, 88) over all 12 stationary startup checks. Reports and
immutable artifacts are under `build/boss-camera-fit/`.

The final ARM unit cartridge, SHA-256
`2d7cbdad2765ba83bf788f9b10f36d88d192f863fafd14892b41ddd8a36c3162`,
passes 1,245,101 assertions with zero failed suites. Its cached strict compile
recipe was checked byte-for-byte against the standard `-Tests -ReuseAssets`
output before the final camera guard correction. The touched C unit also
passes `-Wshadow -Wmissing-prototypes`; the nine boss reference tests, eight
boss AI tests, two trace divergence tests and repository Ruff pass.

These checks do not certify full phase-by-phase SNES parity. The outstanding
opening timing and staging differences in [boss phase parity](boss-phase-parity.md)
remain open. Bounded checkpoint runtime checks are not complete victory routes
for every original boss.
