# Retained battle scheduler phase

The source pass counter at $0027 survives a battle and the next location
load. C1:8121 increments it; C1:82A2 tests its low bit before scanning the
thirteen turn/status channels. The native battle initializer instead reset
its counter to zero for every fight. `begin` now takes the retained byte
from the existing system mirror, and `battle_finish` writes the updated byte
back. Scene 172 keeps its separate initialization and does not write this
byte back.

The native initial scan allowance is still relative to the first pass of
the current fight. It does not depend on the retained byte being zero. An
earlier prototype coupled that allowance to absolute counter value one;
it is superseded by the retained-seed comparison. No extra persistent RAM,
per-boss offsets or hot-path attribute changes are introduced.

## ROM and entry-state checks

The bounded ROM tests execute C1:8120–8124 for retained values including
3, 78, 150 and FF, verifying wraparound. They execute C1:82A2–8313 with a
ready unit to verify odd-pass selection and even-pass deferral.

Unmodified source recordings begin turn-order publication with these pass
bytes: Son of the Sun 3, Guardian 0, Heckran 0, Rust Tyranno 0, Giga Gaia 0,
Dragon Tank 78, unarmed Slash 150 and Lavos Inner 0. The previous fixture
imported sheets/settings/seed at $2000–$2FFF but omitted this earlier battle
history. `boss_opening_compare.py --match-scheduler-phase` now explicitly
prepares $0027 before battle and records that value in the report identity.
It changes no post-start combat memory, alignment or tolerance. It is an
opening fixture, not a substitute for replaying the preceding earned route.

A separate controller route verifies the actual handoff without writing the
counter: Lost Souls begins with counter 0, is defeated at frame 2,979, and
unarmed Slash begins at 4,418 with both the field mirror and battle counter
at 175. Its 4,419 observed refreshes have no faults, late commits or
over-budget frames, peaking at 234,609 cycles. This prepared route is not a
matched source-history or complete Slash victory claim.

## Matched opening results

The control cartridge is SHA-256
`eb300e8177fc7fa5c0f39e967b6270a152d9ec75e9bb545450c9def7bb7684e5`.
The retained-counter cartridge is
`1dcf1992c8c70b9921f2409630b8daab93781c56a3c5c9ab913582e4c267cb6d`.
Both sides of each comparison receive the same recorded entry phase.

Son of the Sun's first ATB mismatch moves from aligned frame 0 to frame 13:
all nine present counters now match through the initial action's expected
close. Its differing-ATB-frame count falls from 1,897 to 1,584 over the
1,900-frame window. The aggregate absolute action-marker error decreases
from 218 to 216. The other seven openings retain their control scores,
including Giga Gaia's 464 and Lavos Inner's 462. All eight still fail strict
parity. This fixes scheduler history, not complete action-clock parity.

## Remaining cumulative errors

The Giga Gaia trace distinguishes a script wait from its elapsed refreshes.
In tech 86, actor track 0 advances to CD:D544 at action-relative frame 41
with pause=30. It reaches pause=0 at frame 81, then advances at 82. The
free-running source clock advances every refresh; pause counts repeat at
frames 44, 48, 52 and onward. C1:5714 installs the wait byte; C1:4CB5–4CBD
decrements it once per script visit. Native execution takes 31 refreshes
for that span. Thus adding a fixed 15-frame load wait cannot repair the
action's internal clock. The retained source samples include $009E, the
frame-wait latch, rather than inferring this from cursor changes alone.

For Giga Gaia's first tech 86, the first cursor advances at relative frame
34 on SNES and 37 native, but damage appears at 441 versus 426. For Lavos
Inner's first Destruction Rain, the first cursor changes at 46 versus 37,
then damage appears at 457 versus 445. The source load and subsequent
script-visit costs must be accounted for separately. No fitted three-of-four
clock, added room delay or restored false BG3 wait is used to hide these
remaining differences.

Source samples, paired opening recordings and reports are retained under
`build/boss-scheduler/`. Full phase/victory coverage and the missing native
encounter routes remain open in [boss phase parity](boss-phase-parity.md).

## Runtime and rendering checks

The final retained-counter image is 17,446,472 bytes, 64 bytes larger than
the control. EWRAM and IWRAM sections are unchanged; no persistent buffer,
asset or decompression work is added. No hot-path attributes change.

All 40 non-Magus checkpoint fights pass over 129,709 observed refreshes,
with no faults, avoidable clipping, missed commits or over-budget commits.
Peak cost remains 270,982 cycles against the 280,896-cycle frame budget.
The checkpoint replay passes 663 assertions and all 106 captured PNGs are
byte-identical to the control.

Both 373-cast tech sweeps complete with zero faults or missed/over-budget
commits. Peak costs remain 267,857 cycles for native allocation and 274,409
under pressure. All 372 distinct traces match the control and each other
in script state, sound, tint, palettes, priorities, tiles and pixels.
The touched battle translation unit passes `-Wshadow -Wmissing-prototypes`.
The ROM scheduler tests, boss-reference tests and repository Ruff pass.

Final integration also preserves the existing conveyor/property-copy code in
`world.c` and `collision.h`. That frozen playable image is SHA-256
`ab97d7298d8efd7e6dc56cf80ce1b4fc1c8401480fa0ab89f6a3388cbb3f814e`,
17,446,728 bytes. Its same-source control, without this scheduler correction,
is `ad8a0516b01c95d9891ef4cdb3231cbe7f850622c20fa566b4db3607a3186a9c`,
17,446,632 bytes. The controlled cost is 96 bytes of code and alignment,
with unchanged EWRAM (259,820 bytes) and IWRAM (30,656 bytes).

The integrated image repeats all 40 runtime checks, both 373-cast sweeps,
the 372-action strict comparisons and the 663-assertion checkpoint replay
with the same passing results and peak costs above. Its 106 captured images
also match its integrated control byte for byte. All eight matched opening
scores remain as reported above.

`python tools/build.py --tests` produces ARM unit SHA-256
`43274502cb12f5b5a18f113a6e1def63172232306899ac45bf43528247378715`,
byte-identical to the frozen strict cached compile. The complete cartridge
passes 1,245,112 assertions with zero failed suites using the existing
`isolated_unit_test.py` mGBA libretro runner, independent of the shared Qt
debugger. Its optional timeout controls only the replay deadline; the default
remains 240 seconds. No tests are skipped. The tested playable and unit
images are retained in `build/boss-scheduler/integrated-final/` and
`integrated-unit/`. Their identity-bound report is
`build/boss-scheduler/verification.json`.

## Reproduction

```powershell
python -m unittest discover -s tools -p test_boss_scheduler_rom.py -v
python tools/checks/boss_opening_compare.py --checkpoint boss-son-of-the-sun --reference build/boss-snes-reference/battle-son-of-sun/encounter-00.state --rom build/Grandleon Advance (USA).gba --out build/retained-sun --match-scheduler-phase --script-trace
```
