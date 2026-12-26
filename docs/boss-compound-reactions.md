# Compound boss reactions

The native interpreter now preserves the original presence-condition planning
side effects in Zombor's upper half (B3) and Lavos's Zombor imitation (DE).
Magus mechanics and presentation are unchanged.

## Original behavior

Zombor's counter section at CC:B220 contains death condition 20 followed by
presence condition 04 for the lower half, B4. Its action starts at CC:B229:
enemy tech 4C with a random party target. The next section's movement action
starts at CC:B235.

C1:874E and C1:8769 invoke the condition handlers separately. Presence condition
04 commits directly through C1:8C3E; it does not use the comparison predicates'
combined-result publication gate. A discarded plan still resolves its target.
C1:87BA–87D9 then scans from the operand cursor left by that planner.

| Upper half | Lower half | Original outcome before the final target is resolved |
| --- | --- | --- |
| Alive | Alive | Discarded random target; no counter action |
| Dying | Absent | Discarded random target; ordinary movement fallback |
| Dying | Alive | One discarded target; tech 4C retains the second plan |

The previous interpreter combined both predicates before planning. It missed
the discarded target roll and blocked ordinary fallback sections during a
declared death reaction. With three living PCs and RNG index zero, FD:BA61
first yields 177, then 202. Modulo 99 these select seats 2, then 0. The original
death reaction therefore targets seat 0 after discarding seat 2; a single-draw
implementation selects the wrong victim and shifts subsequent AI rolls.

With only the first party seat present, the first roll is rejected and the
discarded plan consumes two bytes. The live battle-host ARM regression checks
that redraw as well as the direct interpreter tests for both B3 and DE.

The implementation retains this behavior for paired presence predicates.
Other compound predicates retain their comparison gate: the Sun flame's
CC:C8D5 reaction selects CC:C8EE at vigor 1 and CC:C8DE at vigor 99 for action
AD/class 50. These outcomes are checked by executing the original instructions.
No per-boss delays or fixed target overrides are added.

## Validation identity

The same-assets control is SHA-256
`373e165092e342b41fdefef2c55cbb1c7a57bb0bd30f2590ce74fdf532ffccac`.
The isolated changed cartridge and successful standard playable build are
SHA-256 `f5c5d46d994dbed3bbf1725cb2c2fd9a5cd52cb19349af62097ac3792ba1c086`.
The frozen images, ELF files and source snapshot are retained under
`build/boss-phase-fixes/` and `build/boss-parity-audit/compiled/`.

| Budget | Control | Changed |
| --- | ---: | ---: |
| Cartridge bytes | 17,431,160 | 17,431,480 |
| EWRAM bytes | 259,588 | 259,588 |
| Allocated IWRAM bytes | 30,648 | 30,648 |

The change adds 320 bytes of executable code, with no added persistent RAM,
asset copies, decompression or hot-path attribute changes. Source stat blocks
exist only in the standalone comparison cartridge, outside the playable ROM.
The final named constants reproduce the tested cartridge byte for byte.

All 40 non-Magus runtime checkpoints pass over 132,294 refreshes. There are
no VM/script faults, missed commits or over-budget commits. The peak summed
net work and previous IRQ is 262,512 cycles against the 280,896-cycle budget,
identical to the control. The recorded runtime rows are identical.

A separate controller route deliberately targets the upper half. It records
14 upper-half hits over 7,151 refreshes with no missed or over-budget commits.
Peak cost is 212,508 cycles in the control and 211,435 with the fix. Both
routes end in defeat; this is reaction/performance evidence, not a victory
claim. Their random indices diverge as expected after the corrected plans.

Checkpoint routing passes 663 checks on both images. All 106 captured PNGs are
byte-identical. The successful standard test-cartridge build and standard Qt
ARM runner pass 1,244,930 assertions with zero failed suites; that unit image
has SHA-256 `59bd47e97535107e421a072f29dc4842858c0351ac7e40f4c1190ccae2caff17`.
The report is retained as `build/boss-phase-fixes/arm-unit-verified.json`.

The independent unit replay initially caught a wrong assertion in the new
single-PC fixture: it expected one random byte instead of the source's two.
The assertion is corrected and the passing standard run supersedes that result.

## Phase coverage limits

`tools/checks/boss_ai_phase_test.py` executes the original normal and reaction
dispatchers with bounded scratch operands, then compares first-action identity
and random-stream position against compiled ARM code. The 14,542-case initial
matrix passes. A formation-boundary matrix passes 6,480 cases and selects all
92 distinct normal sections in the principal non-Magus enemy programs. Focused
compound, party-size and Sun-flame matrices also pass.

The completed counter boundary matrix passes 18,948 fixtures and selects all
109 distinct counter sections. The normal saved-cursor matrix passes 46,052
fixtures, including later actions and list restarts, and selects all 92 normal
sections. Its standalone test data is split between cartridges to keep each
image below 32 MiB. These are operand and cursor checks, not full fights.

The spatial fixture now supplies C1:2A43's live-seat mask and refreshed
position shadows, plus C1:9850's eight-seat enemy scheduling list. Its host
adapter supports nearest/farthest allies and fixed-seat selectors. The revised
principal normal matrix passes 7,180 fixtures and selects all 92 sections;
the principal counter matrix passes 19,277 fixtures and selects all 109.
The expanded companion/Lavos-copy normal-cursor matrix passes 34,993 fixtures.
An additional 1,181-case matrix covers Azala and its Lavos copy on both sides
of the nearest ally's defence threshold, including equality at 192.

Sun Flame's magic-defence-99 branch selects CC:C908 with the original eye and
five-flame roster; its 160-case formation matrix passes. With no ally, the
source planner rejects that multi-ally action and continues to CC:C914.
The synthetic single-actor comparison still differs there because the ARM
decision adapter stops before host target rejection. This boundary remains
explicit; it does not establish a defect in the actual six-enemy encounter.

The R-Series formation/cursor matrix passes 3,702 fixtures across one through
six remaining robots and position boundaries, selecting all four normal
sections. This tests the original phase decisions; the current boss menu
does not supply a complete R-Series encounter route.

These checks establish decisions for their recorded inputs. They do not
establish complete encounter sequences, target-list reductions, refresh timing,
victories or field-script transitions. The seven diagnostic opening comparisons
in [the encounter audit](boss-phase-parity.md) remain unresolved; full
phase-by-phase SNES parity is not certified.

```powershell
python tools/checks/boss_ai_phase_test.py
python tools/checks/boss_ai_phase_test.py --normal-only --formation-boundaries --out build/boss-normal-phases
python tools/checks/boss_ai_phase_test.py --counter-only --formation-boundaries --out build/boss-reaction-phases
python -m unittest discover -s tools -p test_boss_ai_phase.py -v
```
