# Blackbird Golem Boss encounter

Enemy F3 is the Blackbird's Golem Boss, distinct from the Zeal Palace Golem and
the Golem Sisters. Scene 363 object 21 loads `83 F3 03`; object 22 requires
global `$D2 = 0`, lead tile row 25 and column at most 16. Its original party
placement, dialogue and object-21 summoning animation precede `D8 90 C0`.
The checkpoint starts on the walkable wing at `(232,383)` and walks south.
Placing it below the wing at y447 leaves the party on blocked terrain.

## Prepared original reference

`events-blackbird.ctm` ends in scene 364 without reaching Golem Boss.
`tools/checks/golem_boss_source_reference.py` prepares an independent original SRAM
fixture before boot. Original file 2 supplies its restored equipment, inventory
and character sheets; it is copied into file 1 with only scene/coordinates,
facing, story `$CF` and the `$D2 = 0` event state changed. The original checksum
is recomputed. Files 2 and 3 remain intact. The jail save is unsuitable: merely
setting equipment-recovery flags still makes the original party collapse
immediately. That state is not used as a combat comparison.

The shared `tools/checks/boss_prepared_reference.py` boots each source fixture and
records its field and encounter states through ordinary input, with no
post-boot memory writes or ROM patches. The refactor reproduces the existing
R-Series state captures byte for byte. A prepared encounter is not an earned
Blackbird route.

## Observations

The 1,900-frame opening has identical feet, collision grid, turn order, RNG and
movement cadence. ATB and scheduler-pointer timings retain measured differences.
The source-visible clipping test reports no avoidable clipping. Raw LCD clipping
of an original-screen rectangle is retained separately from that feasibility
test.

`python tools/checks/golem_boss_route_test.py` records both passive normal programs,
their departure and return to scene 271. It verifies all 13 countdown/fear
messages in their ROM order: DD through E2, 6C, DE through E2, then DB. The
program is at CC:C7CF; its departure ends at CC:C81A. Native cursor prefetch
occurs before its announcement opens, so cursor timestamps are not message
presentation timestamps. The native HP-zero transition occurs two frames
earlier after aligning its intro with the source encounter entry. This is a
timing diagnostic, not a hardware-delay compensation rule.

The integrated passive run peaks at 155,825 work-plus-IRQ cycles and misses no
display commits. The separate controller attack runtime also exercises victory
without faults, budget overruns or avoidable clipping. These are distinct runs:
one waits for the boss's own departure; the other permits attacks.

The passive normal branch alone does not certify counter section CC:C81C, its
fallback at CC:C824, early player kills, every effect frame or an earned Blackbird
route. Subsequent [reward phase comparisons](boss-reward-phases.md) add attacks
and an early player defeat, checking all seven XP totals and gold against the
original. Complete effect-frame parity and every reaction interleaving remain
open. Magus scene 172 is unchanged by this encounter recipe.

The later [idle-time discovery fix](boss-idle-discovery.md) removes a separate
Son of the Sun performance regression found while testing the expanded catalog.
