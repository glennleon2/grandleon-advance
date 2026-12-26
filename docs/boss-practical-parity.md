# Practical boss staging and frame performance

Native scheduling preserves the ROM's programmed waits and battle rules while
using inexpensive approximations for incidental source CPU and upload delays.
[DIV-008](source-divergences.md#div-008-bounded-native-battle-scheduling) describes
the scope. Refresh-by-refresh source comparisons remain useful diagnostics;
they are not the acceptance gate for incidental hardware stalls. Magus remains
the separate redesigned encounter.

## Slash entry and phase staging

The Slash checkpoint now completes Lost Souls through ordinary input, then
walks the original approach before talking to unarmed Slash. Scene 169 object
9 sets A3 bit 6 and scatters the followers after the prelude. Starting with
A3=72 and invoking the later object skipped that history. The recipe now
starts with A3=32 and lets the original script establish the later flag.

A generic bounded checkpoint encounter step runs ordinary A presses, observes
victory, and waits for free field control before continuing the approach. It
fails on defeat or timeout and remains cancellable with B. It never replaces
combat state. Its lifecycle tests also verify that input generation does not
change the world. Route regeneration preserves the prelude recipe.

The source-matched opening retains the original formation, collision grid,
turn order and first three action identities. Foot mismatches greater than
one pixel fall from 1,900 to 225 over the 1,900-frame window. The first target
entry feet are (136,639), (111,657), (160,656), with both followers' centering
flags zero, matching the source approach within the existing tolerance.
The remaining moving-frame mismatches include elapsed animation differences.
The strict aggregate action-marker error is retained: 45 frames before and
70 after the approach correction. These values are not rewritten as an exact
source-timing pass.

An ordinary-input route observes Lost Souls at frame 834, its victory at
2,978, unarmed Slash at 4,405, its victory at 11,434, then armed Slash at
11,882. The prepared party loses the armed fight at 17,324. Across all 17,325
observed frames there are no faults, missed commits or over-budget commits;
peak cost is 249,607 cycles. This verifies the staged transition, not an armed
Slash victory or complete phase parity for every boss.

## Interpreter performance

The same-source control has two missed commits in Son of the Sun, at observed
frames 432 and 602. Both are present before the Slash change. Compiling only
`battle_script_tick` with O2 removes both in the isolated measurement. The
peak summed work/IRQ cost falls from 278,219 to 260,184 cycles. No script
operations, waits, movers or effect services are skipped or rescheduled.

The O2 function adds 416 cartridge bytes to the entry-only candidate. Together
with the smaller checkpoint recipe, the final paired build grows by 288 bytes.
Both builds retain identical RAM sections, including 21,024 bytes of resident
IWRAM and the same EWRAM BSS size. No expanded data, buffer or new hot-path
RAM placement is introduced.

## Verification artifacts

Frozen inputs, matched controls and reports are under
`build/boss-practical-parity/`. The entry-only checkpoint replay passes all
663 checks on both builds. Of 106 PNGs, 105 are byte-identical; only the
corrected Slash entry changes. The edited C units pass the standard warning
flags plus `-Wshadow -Wmissing-prototypes`. Checkpoint catalog and original
boss-reference host suites pass, as does Ruff.

The original eight opening captures are bounded diagnostics. Full phase and
victory coverage for the remaining original bosses is still recorded as open
in [the encounter audit](boss-phase-parity.md); runtime catalog checks and
tech sweeps do not by themselves establish that coverage.

## Integrated verification

The optimized build completes all 40 non-Magus runtime checkpoints over
129,944 observed frames with no faults, avoidable clipping, missed commits or
over-budget commits. Peak cost is 263,025 cycles in the integrated build,
against the 280,896-cycle budget. Son of the Sun's peak is 260,180 cycles and
its two original missed commits are gone.

The matched control, optimized native allocation and full-pressure allocation
each complete all 373 casts over 123,764 action updates. All 372 distinct
paired action traces are identical before/after and across allocation modes:
state, sound, tint, blend, palettes, priorities, objects, field tiles and pixels.
The optimized native/pressure peaks are 268,158/274,657 cycles, with no late
or over-budget commits.

All eight fresh opening comparisons retain matching formation, collision grids,
turn order and ordered actor/command/tech identities for the matched observed
actions. The comparison now checks command and tech identity as well as actor,
so a different spell from the same boss cannot disappear into a timing-only
classification. The strict timing/position diagnostics remain available.

The integrated checkpoint replay passes all 663 checks. Against the earlier
published build, 104 of 106 captured PNGs are identical. The two changes are
cold/reopened developer-menu secondary-text contrast from the current shared
UI changes. The entry-only comparison separately isolates the Slash position
correction. Current UI and Magus renderer changes are retained.

The integrated candidate is 17,696,176 bytes, SHA-256
`4337a8fc75265730ba89ffc29c3f435987ed13f37eeab446ea744368203f6542`.
Its frozen game/unit inputs are in
`build/boss-practical-parity/integrated-inputs.json`.

The final menu-colour integration changes exactly two halfwords from the
integrated tested image: 7B9B to 7F3C in the Mode4 menu palette. No instructions,
RAM layout, battle data or timing constants change. Its full checkpoint replay
also passes 663 checks. The published cartridge is SHA-256
`c9abaed8674007ea778f85a2bcf41fce0a3637773d384130699f5c018e965ae8`.

The required standard `python tools/build.py --tests` build passes.
Both independent mGBA libretro and standalone mGBA 0.10.5 Qt run the complete
ARM unit cartridge: 1,246,059 assertions, zero failed suites, unit SHA-256
`1f3357d203dd6f9d6c3a7a81f07a5218704b6c0582421087f735f22a11cf0112`.
The standalone launch was retried after an initial debugger-handshake reset;
its completed rerun passes. The checkpoint catalog, source reference and action
identity host tests pass, along with Ruff. The final verification report is
`build/boss-practical-parity/verification.json`; the previous unoptimized
playable image and its matching ELF/symbols are retained under
`build/boss-practical-parity/previous-playable/b1153632fbed94c2/`.
