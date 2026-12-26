# Original boss entry approaches

Heckran and Rust Tyranno's developer checkpoints now enter through the
controller approaches recorded by the original SNES movies. Their previous
shortcuts did not reproduce the field movement and follower history preceding
the original staging scripts. The shared event loader, movement rules, boss AI
and animation interpreter are unchanged by this entry correction.

## Source evidence and recipes

The original controller movies are replayed without ROM patches or combat
memory writes. Their final complete WRAM matches the retained original
encounter fixture. Field-history recordings are retained under
`build/boss-entry-approach/` and `build/boss-miss-loader/`.

Heckran's party enters scene 47 at original fixed coordinates (840, 543.9375),
becomes available at movie frame 3019, then walks north at frame 3142 for
40 refreshes. The native checkpoint uses field coordinates (840, 544), waits
123 refreshes, walks north for 40, and acknowledges the original dialogue.
It no longer invokes a distant object function from (232, 543).

Rust Tyranno's party enters scene 197 at (128, 975.9375), rather than the
shortcut's (128, 670.9375). The source approach waits 226 refreshes, walks
right for 56, then north for 288. It lets the boss finish its original idle
movement cycle before the encounter staging interrupts it. The native recipe
uses those inputs from field coordinates (128, 976). Original D9 scripts
choose the battle destinations; no actor is snapped to measured source feet.

`data/checkpoints.json` contains these recipes. `tools/checks/boss_checkpoints.py`
retains their source definitions so regeneration preserves them. Partial
route overrides now retain the solver's scene and tuple inputs until the
final recipe override; otherwise a flags-only override could lose its entry.
A temporary-project regeneration test verifies both accepted recipes.

## Matched opening results

The paired builds contain identical current game sources and assets except
for the two checkpoint recipes. Existing comparison alignment and the
one-pixel foot tolerance are unchanged. Each opening observes 1,900 refreshes.

| Boss | Foot mismatches, control → corrected | Action-marker error, control → corrected |
| --- | ---: | ---: |
| Guardian | 1453 → 1453 | 57 → 57 |
| Heckran | 1900 → 0 | 126 → 110 |
| Rust Tyranno | 1900 → 208 | 29 → 29 |
| Son of the Sun | 0 → 0 | 45 → 45 |
| Dragon Tank | 52 → 52 | 94 → 94 |
| Slash | 1900 → 1900 | 45 → 45 |
| Giga Gaia | 146 → 146 | 191 → 191 |
| Lavos Inner | 0 → 0 | 231 → 231 |

All eight strict comparisons still fail. The shared asset-dependent loader
clock and missed main-loop visits remain open; these recipes do not certify
full boss phase or victory parity. Heckran's corrected entry is within the
existing tolerance throughout its opening. Rust Tyranno's remaining 208 foot
mismatches occur after entry, alongside the existing animation timing errors.

## Slash prelude remains isolated

A generic ordinary-input encounter step was prototyped to win Lost Souls
before approaching Slash. The source scene-169 object-9 function contains
`65 06 A3 DA`: it sets the unarmed visibility flag and scatters the followers
after victory. The prototype reproduces that history, uses no combat-memory
writes, and reaches unarmed Slash with both follower centering flags zero.

Its matched opening reduces foot mismatches from 1,900 to 225, but increases
aggregate action-marker error from 45 to 70. Correct positions shorten parts
of the current native animation while the missing source work clock remains.
This candidate is not accepted: the original Slash checkpoint remains in the
published catalog. The prototype, runner, lifecycle tests and full ARM pass
are retained under `build/boss-entry-approach/held-prelude/` and the isolated
prelude captures. No prelude opcode or experimental checkpoint runner enters
the accepted cartridge.

## Cartridge and regression measurements

The corrected cartridge is 17,451,248 bytes, 608 bytes smaller than its
same-source control. Both use EWRAM through $0203F70C and $5220 bytes of
resident IWRAM. The recipes add no RAM, codec, buffer or per-frame work.
The six-word scene-load profiles are identical between the paired builds:
Heckran totals 360,918 cycles and Rust Tyranno 223,594 cycles. The longer
Rust approach is ordinary controller movement, not additional scene loading.

Both builds pass all 663 checkpoint checks. Of 106 captured PNGs, 104 are
byte-identical; only the two corrected boss entries change. All 40 non-Magus
boss runtime checkpoints pass over 129,939 observed frames with no faults,
avoidable clipping, late commits or over-budget commits. The peak is 269,009
cycles against the 280,896-cycle budget.

The native-allocation control and candidate, and the candidate's constrained
allocation, each complete all 373 casts. All 372 distinct paired action traces
are identical in state, sound, palettes, priorities, tile data and pixels.
The standard `python tools/build.py --tests` build and both full ARM
replays pass with 1,245,517 assertions and no failed suites. Repository Ruff,
checkpoint catalog tests and original boss-reference tests pass.

The candidate SHA-256 is
`9264c1e6b6fce8f20404bd26592b4d806a461062295d59f908a3d87e30d72457`;
the same-source control is
`334eac23af3a011167e0a8ced3214aab06f0fb4553d7c248ff491af7d0fd2611`.
Frozen inputs, paired reports and captures are retained in
`build/boss-entry-approach/`. The builds preserve the current shared gameplay
and palette changes; the entry comparison isolates the two recipe changes.

The later [practical staging correction](boss-practical-parity.md) accepts the
ordinary-input Slash prelude under bounded native scheduling (DIV-008).
Its position improvement and measured timing difference remain visible;
the earlier held status above describes the strict-clock experiment.
