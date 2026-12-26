# Missed-action effect preparation

C1:4844-4857 skips CD:0018 when the action's $AE94 variant flag is set,
except when $AE93 is tech $37. C1:4093 derives the alternate track selection
from that flag. The native interpreter previously selected the alternate
tracks but still loaded the successful action's effect program and retained
its preparation delay. A miss or immune result could therefore prepare an
unused background, tint or window effect and spend time in its loader.

`battle_script_begin` now loads an empty effect program for these alternate
actions and computes the existing preparation lead from the program actually
loaded. The configured effect remains available independently of that loaded
program. Normal actions and tech $37 keep their effect setup. The redesigned
Magus stage explicitly retains its previous missed-action effect behavior.

This also avoids a false post-effect recovery: the existing recovery gate
already tests the loaded program's effect ID, so an empty program does not
arm arena restoration. No renderer, movement, AI, entry coordinates or source
alignment rules change.

The new source-ROM leaf test executes the original branch with normal and
alternate flags, six tech IDs and four effect IDs. It verifies both the load
decision and preservation of $987C. Existing original C1:E8E2 and C1:F132
tests verify how hit and instant-death results select the alternate variant.
The ARM tests cover an ordinary effect, a BG3 effect, the tech $37 exception
and retained Magus behavior, including the configured/loaded effect split,
disabled program slots and omitted preparation delay.

## Scope

This is a shared missed-action loader correction. It does not replace the
common fixed loader lead with the original CPU work clock. All eight matched
opening comparisons retain their previous action and foot error results;
they remain failing parity obligations. Entry history and the asset-dependent
main-loop clock described in [source clocks](boss-source-clock.md) still need
implementation. Full boss phase/victory parity is not established.

## Validation

The cartridge is 17,448,712 bytes, 32 bytes larger than its control. EWRAM,
IWRAM and battle structure sizes are unchanged; the new action flag occupies
existing structure padding. The strict cached game build uses the standard
`-Wall -Wextra -Werror` flags, and the changed C translation units also pass
`-Wshadow -Wmissing-prototypes`.

The standard `python tools/build.py --tests` build succeeds. Its full
ARM suite passes in both libretro and the required standalone Qt debugger run
with 1,245,215 assertions and no failed suites.
The source-ROM scheduling and combat-expansion tests and repository Ruff pass.
All 663 checkpoint checks pass and all 106 captured PNGs are byte-identical
to the control.

All 40 non-Magus boss runtime checkpoints pass over 129,939 observed frames,
with no faults, avoidable clipping, late commits or over-budget commits. The
peak is 268,680 cycles against the 280,896-cycle frame budget, 43 cycles above
the control's peak. Native-allocation and constrained-background sweeps each
complete all 373 casts without faults or missed budgets, peaking at 267,898
and 274,409 cycles respectively, unchanged from the control peaks. Their
372 distinct action traces are identical to each other in state, sound,
rendering and pixels.

The strict comparison with the prior release identifies one changed trace,
enemy tech $1B; the other 371 distinct actions are identical. $1B's original
header at CD:A5E8 has normal mask $9080 and alternate mask $8000. Both native
captures start at the original alternate actor track CD:A665. The corrected
capture omits configured effect $42's unused program and removes 25 frames of
preparation, completing in 140 updates instead of 165. The source-ROM branch
test independently verifies that $1B with $AE94=$40 does not call CD:0018.
This difference is the expected correction, rather than a passing strict
identity comparison with the buggy control.

Reports, paired captures, frozen build inputs and acceptance assertions are
under `build/boss-miss-loader/`. The published playable cartridge SHA-256 is
`8b9a3692f696b93c12b283d11200413e58f8721140cfb3fdd5e0e4c15a637883`.
