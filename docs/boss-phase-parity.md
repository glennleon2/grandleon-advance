# Original boss encounter audit

Full phase parity is still open. The runtime and rendering acceptance gates in
[boss verification](boss-parity-testing.md) cover different obligations.

The 42-checkpoint runtime catalog is not an exhaustive original boss roster.
Gato and Spekkio's six forms have program coverage in the expanded ROM decision
fixtures. Gato already has a native checkpoint and outcome route, but still
needs matched source phase/victory observations in this audit. Spekkio's six
forms need encounter fixtures and matched observations. [R-Series](boss-r-series.md) now has
an ordinary Factory entry, native victory and prepared original opening
comparison; its matched complete source victory remains unverified.
[Golem Boss](boss-golem-boss.md) has matched prepared passive, attack-reaction
and early-defeat routes. The [reward phase corrections](boss-reward-phases.md)
distinguish scripted removal from a player kill and restore reserve XP. Complete
effect-frame parity and every reaction interleaving remain unverified.

`tools/checks/boss_snes_reference.py` replays the pinned controller library on the
verified USA ROM without ROM patches or combat-memory writes. It retains
entry states, every battle refresh, action edges, HP changes and formation
changes. The source core is SNES9x 1.63 fae2fea, SHA-256
`94ea280e5740ef2def437e8b8a01dc0c840a51db20caae7823bdf92df5471e20`.
The capture format also retains each normal AI cursor at `$B1D4+2*slot`.
Older format captures omit these cursors and are invalidated when replayed.

The retained run in `build/boss-snes-reference/` covers 26 controller movies,
1,083,434 refreshes, 27 encounter segments and 512 action starts. It contains
source encounters for 21 of the 40 non-Magus boss catalog names. Eight movies
never reached a recognized boss, and several recordings end during combat.
A movie file's existence, a battle exit, and a completed recording do not
prove a victory or complete phase coverage.

`tools/checks/boss_phase_audit.py` enumerates 223 normal/reaction sections in the
catalog's principal enemy programs, including both Slash identities and the
Masa/Mune identities. Companion programs, field events, transition choreography,
targets and rendering require encounter evidence as well. The audit retains
the literal original conditions/actions and links available source recordings.
The inventory does not perform section comparisons: its default unverified
labels are not measured failure results. `--require-parity` exits nonzero.

## Opening comparisons

`tools/checks/boss_opening_compare.py` restores an original entry and prepares the
native checkpoint with its source `$2000..$2FFF` system bytes before combat.
This supplies source sheets, party/settings and saved RNG seed. It verifies
the ELF against the cartridge, records its hash, and rejects cartridge changes
during capture. It writes no native HP or AI state after combat begins.

These are diagnostic opening comparisons, not matched complete encounters.
Checkpoint entry actor positions and earlier event execution can still differ.
Giga Gaia's checkpoint now uses source scene 397 and its southern entrance,
replacing unused scene 396. The original scene header at F6:15B6 selects map
188; scene 396 selects map 0. Scene 395's summit exit supplies destination
(128, 239). The route enters from that position and executes the approach
instead of forcing the pre-battle global flag. This restores the summit and
torso artwork. The canonical 1,900-frame comparison has matching enemy seats
and initial turn order, but still reports 169 frames with foot differences
greater than one pixel and an aggregate action-marker difference of 209 frames.
It is an additional failing diagnostic, not a cleared parity gate.
Source-clipped sprite bounds
and the camera's eased pan must be examined before raw rectangle clipping
counts are classified as rendering defects.

The frozen native control in `build/boss-snes-reference/native-control/` is
17,430,552 bytes, SHA-256
`89b7ac4cecb1592729cb5710d0c4af6c1d87931108dda6ab8e83b39da5372117`.
Seven opening comparisons complete and fail strict parity: Guardian, Dragon
Tank, Heckran, Rust Tyranno, Son of the Sun, Slash and Lavos Inner. They retain
raw recordings and individual reports. They are not passing regressions.

Guardian's source turn order and arena grid match. Its 1,900-frame comparison
has 1,453 frames with a foot difference greater than one pixel, and the four
sampled enemy actions drift by up to nine frames. Son of the Sun has zero foot
differences greater than one pixel over 1,900 frames, with matching initial
turn order/grid, but its action timing still differs. Other openings include
entry-position and action-sequence differences requiring setup checks before
attributing them to native combat rules.

The turn-order alignment now accepts a complete eleven-seat permutation.
Requiring trailing FF padding had excluded three-PC encounters entirely.
Zero-filled scratch orders and duplicate seats are rejected. This changes
measurement code, not battle timing.

Source arena capture now waits until the same initialized battle point used by
the comparison, rather than accepting field actor coordinates as evidence that
the arena grid is ready. Guardian, Dragon Tank, Heckran, Rust Tyranno, Son of
the Sun, Slash, Lavos Inner and the corrected Giga Gaia route all have matching
collision grids in the standard-cartridge replays. The earlier zero-filled
source-grid diagnostics are superseded. Fight-end detection checks all enemy
seats, allowing Giga Gaia's empty seat 3 without truncating its first-step probe.

Slash's source script loads unarmed 9D in object 11 and armed 9E in object 12,
both in the same formation slot. Its two D8 instructions are at decompressed
offsets 022E and 026D. The checkpoint lacked A3 bit 6: its startup value was
32 instead of the source entry's 72. Object 11's startup condition then hid
unarmed Slash. The explicit source flag now retains the unarmed opening.
The earlier armed-only opening comparison is superseded by encounter 00.

The restored 1,900-frame unarmed comparison has matching formation, turn order
and collision grid. Party positions and timing still differ: all 1,900 frames
have a foot difference over one pixel, and the aggregate action-marker
difference is 150 frames. The source followers' 1C81 coordinate-centering flags
are zero; freshly initialized checkpoint followers retain one. The preceding
field/script route must be established before changing that movement rule.
The source D9 completion handler at C0:326C checks all party continuations;
changing it to wait only for the leader is unsupported.

The immutable corrected checkpoint image is SHA-256
`913e86a2d188d6b1b7c9a6eb0a6755b8d1c0ff0867648c4d72f5affb879923ac`.
A controller-only route wins against 9D at frame 7,350, enters 9E at frame
7,802, and loses that armed fight at frame 13,906. It observes 13,907 refreshes
with zero faults, late commits or over-budget commits, peaking at 235,044
cycles. This verifies the native scripted transition, not a matched complete
victory or SNES timing. Plain approach and walk-before-talk prototypes remain
isolated and are not substituted for the shared route.

The saved opening traces also distinguish entry offsets from subsequent
trajectory differences without changing the absolute parity gate. Heckran's
followers start 3 and 4 pixels lower in the checkpoint; after subtracting
those constant offsets, all feet match over the 1,900-frame observation.
Rust Tyranno starts 7 pixels higher, but its enemy feet retain that constant
offset throughout the window. Son of the Sun and Lavos Inner have no foot
differences greater than one pixel. Guardian, Dragon Tank, unarmed Slash and
Giga Gaia retain changing enemy-foot differences. These measurements are
diagnostic classifications, not accepted position tolerances or timing fixes.

## Source grammar closure

All 256 original enemy programs parse. Red Beast's `$CC:A3FC` FF byte closes
both its normal action list and normal section group. Original `$C1:8CAC`
tests the sign bit and resets the cursor to `$CC:A3EE`; the executable ROM-leaf
test verifies that result. The inventory leaves FF for the enclosing section
scanner instead of treating it as an unknown action. The existing native
interpreter already handles this reset, so no gameplay change is implied.

## Reproduction

```powershell
python tools/checks/boss_snes_reference.py
python tools/checks/boss_phase_audit.py --require-parity
python tools/checks/boss_opening_compare.py --checkpoint boss-guardian --reference build/boss-snes-reference/battle-guardian/encounter-00.state --rom build/boss-snes-reference/native-control/cartridge.gba --out build/guardian-opening
python -m unittest discover -s tools -p test_combat_inventory.py -v
python -m unittest discover -s tools -p test_boss_reference.py -v
python -m ruff check
```

The source-ROM leaf/inventory tests, turn-order alignment tests, existing trace
triage tests and repository Ruff pass. The strict encounter comparisons fail
as described above. No game C, generated assets or cartridge behavior changed
in this audit; no new performance or ARM-unit acceptance is claimed for the
native control.

The confirmed paired-presence reaction fixes, ARM decision comparisons and
regression measurements are recorded in [compound boss reactions](boss-compound-reactions.md).
They do not clear the seven opening comparisons or certify complete encounters.

The subsequent [battle camera clipping correction](boss-camera-framing.md)
removes avoidable clipping during eased reframes without changing source
coordinates or combat timing. It does not clear the remaining timing and
staging comparisons.

The [arena display-mask correction](boss-effect-staging.md) removes a false
15-frame effect-staging wait in locations without BG3 graphics. Its matched
script timings improve, while cumulative encounter errors remain open; the
document records the larger aggregate errors rather than treating them as
passing comparisons. A controller-driven Slash prelude also reproduces the
source's follower-centering flags without a movement-rule change.

The [retained scheduler phase correction](boss-scheduler-history.md) preserves
the original cross-encounter pass byte. Its matched entry-state comparison
removes Son of the Sun's initial ATB mismatch; the larger cumulative action
clock errors remain failing obligations.

The [post-effect restoration correction](boss-effect-recovery.md) restores the
shared CD:0453 scheduling stage. It reduces cumulative action-marker errors
for Son of the Sun, Slash, Giga Gaia and Lavos Inner without worsening the
other four matched opening scores. All eight strict comparisons and full
phase/victory parity remain open.

The [original CPU clock analysis](boss-source-clock.md) separates asset-dependent
loader costs from missed main-loop interpreter visits without perturbing the
source machine. It identifies the remaining shared scheduling work but does not
clear any opening comparison or change the playable cartridge.

The [missed-action loader correction](boss-missed-effect-loader.md) follows
C1:4844-4857 when an alternate miss/immune animation skips effect preparation.
It preserves tech $37 and the Magus redesign. The eight matched opening
results remain unchanged; their shared clock and entry-history obligations
are still open.

The [original entry approaches](boss-entry-approaches.md) correct Heckran and
Rust Tyranno's checkpoint histories through ordinary movement. Heckran's
foot mismatches fall to zero and its action error decreases; Rust Tyranno's
foot mismatches fall to 208 without changing its timing score. A Slash
prelude that worsens timing is retained only as an isolated prototype.
All eight strict opening comparisons remain failing obligations.

[Bounded native scheduling and practical staging](boss-practical-parity.md)
separate incidental source CPU stalls from gameplay obligations. The Slash
checkpoint now earns the follower state through Lost Souls; an interpreter
optimization addresses measured native missed frames. Historical strict-clock
failures above remain diagnostic measurements, not a requirement to reproduce
source hardware slowdowns. Movement rules, AI, programmed waits, staging and
full phase/victory coverage still require their own evidence.

The [shared battle-foot and orbit-direction corrections](boss-movement-foot.md)
fix demonstrated Slash and Guardian movement rules. They preserve strict
clock diagnostics and add separate underlying-position and action-relative
path evidence. The current decision witnesses and full-phase gaps are tracked
separately; a passing AI section is not a full encounter certificate.
