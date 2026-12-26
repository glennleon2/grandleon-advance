# Enemy movement battle-foot correction

The SNES idle mover reads the integer battle Y at `$1D23`, independently of
field actor rounding. Native script synchronization deliberately retains a
fixed-point fraction of 15: `fixed_y = battle_y * 16 + 15`, while field `y` reads
one pixel lower. Reusing field `y` as the base of the next idle segment shifts
its trajectory down by one pixel.

The idle mover now shares `script_foot_y` with the battle host. Initialization,
segment bases, target acquisition, parked arrival comparisons and radial/orbit
references all read the same integer battle foot. Physical and tech choreography
outside the idle mover retains its existing coordinate conventions. There is
no new wait, scheduling phase, buffer or hot-path attribute.

Moving the helper alone leaves both frozen control cartridges byte-identical:
`e59b7bad19a3bf7c7cc9640eb0a68ba1ea2db4299c8d88b60171118a009b6321`
and `013ac1d667d81a381940dba294b16be4956d58dd2e143bdfc6dc0465552a31b7`.
The latter control has the current DS checkpoint catalog. Its isolated corrected
image is `fcdae9a6b436f9d2f3600af63dea52e0c886f17346ff02f6ff55bd70f81d3b8a`.

## Slash trajectory

Within the 1900-frame observation, all ten sampled movement-leg starting feet
match the original after the correction. The control matches the first and
then retains a one-pixel Y error. The first diagonal segment follows:

| Leg | SNES | Control | Corrected |
| --- | --- | --- | --- |
| First | 136,127|136,127|136,127|
| Second | 130,132|130,133|130,132|
| Third | 124,137|124,138|124,137|
| Fourth | 118,142|118,143|118,142|

The original-instruction fixture executes `CF:F978` from phase 6 to completion
and obtains `(130,132)`. The ARM regression starts with field foot 128 and
fixed-point foot 2047, then checks that same segment endpoint. Existing idle
movement fixtures explicitly distinguish integer battle feet from field feet;
physical/tech fixtures retain their prior field-foot setup.

## Retained opening diagnostics

Current control and corrected images retain identical strict observation scores:

| Encounter | Frames with feet differing by more than 1px | Action marker error sum |
| --- | ---: | ---: |
| Guardian |1453|57|
| Dragon Tank |52|94|
| Slash |225|70|
| Giga Gaia |146|191|
| Rust Tyranno |208|29|

These compare simultaneous refreshes, so different action clocks still contribute.
They are preserved as measurements and do not cancel the demonstrated Slash
trajectory correction. No timing tolerance or baseline is widened.

The trace also records `arena_feet` during script observations, independently
of its original `feet` field. Native actor X includes temporary script sprite
offsets, while SNES `$1D0C` does not. Original `CF:F3BA` changes `$A4A4/$A4AF`
without moving `$1D0C/$1D23`; an executable ROM fixture pins that distinction.
The existing score remains available rather than silently changing its meaning.
This distinction is especially relevant to Rust Tyranno's countdown shake.

## Independent orbit directions

C1:3BC2 reads the target-orbit direction from `$A5F4 + enemy`, while C1:3E33
uses `$A61D + enemy` for an ellipse. The native mover shared one flag, so an
ellipse collision could reverse a subsequent target orbit. Guardian's Bit at
`(33,94)`, targeting `(46,137)`, then chose heading 64 instead of the original 18.
The source fixture executes C1:3BC2 with either ellipse direction and obtains 18
in both cases. Native ellipse and target-orbit directions now occupy separate
bytes; the new byte consumes existing struct padding. `CtBattleEnemyMove`
remains 30 bytes. The matching ARM fixture reverses an ellipse, switches to 0F
and checks heading 18 while retaining the ellipse's reverse state.

The first nine recorded approach-leg feet/headings now match after their
separate start times are aligned. The raw Guardian score changes from 1453 to
1446 positional frames, while the action-marker error increases from 57 to 59.
Both measurements remain visible. This is a source-rule correction, and the
larger raw action score is not a reason to recreate source hardware stalls.
Other four retained opening scores are unchanged. The two corrections add 96
cartridge bytes on the isolated current control and add no static RAM.

Guardian's later Bit trajectories remain under investigation. Dragon Tank and
Giga Gaia have matching observed movement ranges with action-relative timing
still requiring separate analysis. These observations do not certify their
later phases, complete effects or victories. Magus is excluded.

## Verification artifacts

Isolated builds and matched recordings are under `build/boss-position-phases/`.
`current-opening-comparison.json` retains both controls' strict results;
`current-base-feet-comparison.json` adds the underlying-position diagnostic.
Required cartridge, ARM-unit and checkpoint acceptance is recorded separately
when the integrated build finishes.

## Decision coverage and regression acceptance

The corrected source fixture uses enemy-local indices for C1:809B-C2's
`$B23A` list. Supplying battle seats offset by three incorrectly cancels
Guardian's allied reaction in C1:9850. Both original and native select BFF9
with the source-correct list. The harness also widens its roster buffer to
match the existing 16-bit native enemy-ID interface; original IDs retain their
original byte values. Neither change alters game AI.

All 77,718 principal fixtures now pass across 212 distinct sections; 4,573
additional fixtures pass across 17 Gato/Spekkio sections. The 212 sections
correspond to 223 occurrences across the original 42 catalog entries because
some fights share a program. This certifies the tested section/action/RNG
choices, including saved normal-action cursors, rather than full encounters.
The cases, expected-byte correction and immutable native source hashes are in
`ai-phases-corrected/` and `additional-ai-corrected/` under the artifact directory.
Only one expected result changes when repairing the source scheduling fixture.

The standard ARM unit build passes. Both standalone mGBA Qt and independent
mGBA libretro pass 1,263,212 assertions with zero failed suites, cartridge SHA
`dafb592ffc24f117c44417dfa70d2708124789bccaa04abf873f5515879248bf`.
The mover also compiles under `-Wshadow -Wmissing-prototypes -Werror`.

The frozen 45-checkpoint runtime sweep retains three missed/over-budget Lavos
Inner frames and two DS bonus entry failures. Targeted replays reproduce the
same three costs and both entry failures in the unchanged control, so neither
movement correction introduces them. The integrated current-source build and
its subsequent runtime/checkpoint acceptance are separate from that control.

## Integrated cartridge result

The current-source cartridge is 33,232,336 bytes, SHA-256
`c81dd743b55066ecc29e5f6f84e4e6e2b8105819d2cae6d6ccf10f3bfda8b162`.
Its 227 source/build/catalog inputs remain unchanged across the build and
verification. The required checkpoint replay passes 784 checks, excluding
Magus. Both ARM unit runners pass as recorded above.

All 42 original non-Magus runtime checkpoints and Dream Devourer complete their
observed windows: 140,744 frames, no script faults, no missed commits and no
over-budget commits. The peak is 255,913 of 280,896 cycles. The three Lavos
Inner misses retained by the older isolated control are absent in this current
shared build. No renderer change is part of the movement correction.
Camera catch-up clipping lasts at most 14 frames; this is not a claim of zero
clipped pixels on every transition. Archaeofangs and Tower Spirit still fail
to enter their DS bonus battles in both the control and integrated runtime
fixtures; those two failures remain visible and are not SNES parity passes.

The final matched recordings retain the documented clock/position scores.
All ten sampled Slash legs and the first nine Guardian approach legs match
both starting and ending feet and their headings, independently of their
start times. Giga Gaia's observed 86 and 94 scripted paths have exactly the
same ordered position samples on both machines. Dragon Tank's charge path
has an ordered maximum discrepancy of 1px, including its differing entry foot
and target rounding; no larger trajectory error is established. Rust Tyranno
has no >1px underlying-position discrepancies in its retained opening.

Across principal, companion and additional Gato/Spekkio programs, 122,630
ROM/ARM comparisons are retained. 122,629 pass; one compares the isolated
flame AI query against the source's complete target reducer when no other
enemy exists. The native turn host rejects that target, so the selected tech
does not execute. Full matched reaction equivalence for that case remains
open; no gameplay patch is inferred from the pointer mismatch. All 406 distinct
AI sections have at least one passing decision fixture, including the combined
presence/stat/weapon/HP boundaries needed to reach later sections. This does
not certify every effect frame, target-reduction interleaving or victory.

`build/boss-position-phases/verification.json` records the integrated gates,
remaining comparison and DS fixture failures. `decision-section-coverage.json`
records decision witnesses separately from full encounter-phase certification.
Full phase-by-phase parity remains open under the remaining-work ledger.
