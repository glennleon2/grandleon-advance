# Enemy battle parity audit

This is a bounded audit, not a claim that all encounters match. The USA SNES
ROM is authoritative; scene 172's redesigned Magus battle is excluded by the
repository's exception.

## Reproduce

- `python tools/checks/battle_timing_suite.py` runs SNES, isolated ARM, and playable
  cartridge Wait-mode movement fixtures, the first-encounter SNES trace, controlled A7 status comparison,
  playable battle route and 110-tile dissolve budget checks. Results and logs go in
  `build/battle-timing-suite/`; the command exits nonzero for measured parity
  differences as well as test errors. Its report distinguishes those outcomes.
- `python tools/checks/battle_trace_divergence.py --all` groups first differences in
  saved trace pairs, including nearby action/movement context. Forced-enemy
  formations remain diagnostic leads and are not treated as real encounters.
- `python tools/checks/test_battle_move_modes_rom.py` checks CC:FBAB's final movement
  dispatch entries and the C1:4021 centre-aim handler against ROM bytes.
- `python tools/checks/test_battle_wait_move_snes.py` checks a moving enemy segment
  with Wait active on SNES9x, using a recorded canyon battle state and a
  temporary in-memory setup.
- `python tools/build.py`, then
  `python tools/checks/battle_trace.py --scenario blue-imps-idle --check` runs a
  controller/checkpoint comparison against SNES9x and mGBA. This is an
  encounter-specific comparison, not proof for other formations.
- Add `--require-parity` to fail when the measured positions, action actors or
  timing, arena grid, or opening turn order differ. A passing `--check` alone
  only means the permissive stored regression baseline was not exceeded.
- `python tools/checks/battle_script_report.py` runs each dispatchable action script
  in an isolated GBA test arena; completion does not prove a real encounter's
  targets, damage, movement, effects, or timing.
- `python tools/checks/test_combat_inventory.py` checks the static ROM dependency
  inventory. `python tools/checks/combat_inventory.py` generates its 256-enemy report.

## Results and boundaries

The first-encounter trace has matching initial turn order and arena grid, but
577 of 1,478 observed frames have at least one foot more than one pixel from
the SNES; the recorded action opening/show/close differences reach 11 frames
for the four completed actions. The source's CPU-dependent lost frames,
status service timing, some enemy target-list reductions and arena traversal
are not completely modeled. See `docs/battle-trace.md` and
`docs/battle-runtime.md` for evidence and additional boundaries. Forced-enemy
sweeps are leads only: their formation and loaded graphics can differ from
actual encounters.

The static inventory now parses all 256 source enemy AI programs. Red Beast
(ID 7F) shares its normal action-list and section terminator at CC:A3FC.
The original C1:8CAC sign-bit test resets its action cursor to CC:A3EE, as
verified by execution of the original ROM instructions. The inventory leaves
FF for the enclosing section scanner. This resolves the grammar boundary;
the native interpreter already implements the reset. See
[boss phase parity](boss-phase-parity.md) for current encounter evidence.

CC:FBAB modes 19–1F now dispatch to their ROM-defined handler classes. Mode 19
uses the arena-local centre at (128,112), while 1A–1F use the corresponding
parked, approach or charge handlers. The isolated ARM regression suite and
ROM-byte checks cover the dispatch and the mode 19 handler; they do not prove
that every formation exercising those modes has been compared end to end.

The former isolated enemy tech 1D timeout used a Blue Imp animation despite
the ROM's enemy AI assigning the technique to enemy IDs 9D, B4 and C4
(including Slash and Lavos). With those actors the isolated action census
reaches the end for all three users. The remaining 22 census timeouts are non-battle items DC–F1;
none establishes enemy action parity beyond script completion.

The final rebuilt playable cartridge reached victory in the mGBA route and
passed its display-commit check after the inventory scan was moved to fast
memory. Its maximum measured net work plus IRQ was 264,681 cycles. Reproduce
with `python tools/checks/gba_route_test.py
--capture-only blue-imp-battle,blue-imp-hit,blue-imp-enemy-dissolve,blue-imp-victory`.
Separately, `python tools/checks/dissolve_timing_test.py` and the same command with
`--invalidate-age 24 --flush-cache` use an in-memory 110-tile enemy fixture.
Both passed the display-commit check; the cache-flush run verified 31 committed
OBJ frames and measured at most 261,326 cycles of net work plus IRQ. These
bounded fixtures do not establish the frame budget for every encounter.
