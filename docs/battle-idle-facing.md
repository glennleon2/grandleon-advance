# Battle standby poses and facing

The USA SNES ROM (`06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`)
is authoritative. `build/re/battle-idle-facing-rea.json` retains the REA raw-byte
observations used here; the readable C reference supplied the search addresses.

* C1:350F–354A stages every enemy before turning each PC toward its nearest
  living enemy. Ties use the later enemy slot. C1:2F54–2F94 repeats that scan
  through a rotating PC latch. Both use C1:0222's quantized angle and C0:F700's
  four-direction lookup. The port shares this lookup with action choreography.
* C1:2E20 decrements a PC's pose timer once per PC-group visit. C1:2EC7–2ED7
  reloads it with `max(1, E4_dwell / 5)`, rather than treating that duration as
  rendered frames. C1:2EA6 advances the cursor before reading its frame.
* C1:2EF2–2F10 publishes an idle frame only for a changed window, changed
  direction, or the selected member (`$95D5`). Waiting members still advance
  their internal cursors. C1:2E11 defers later members when one upload has been
  queued; C1:2DAD–2DFA rotates a deferred member to the front on the next visit.
* CC:F77F's ordered status records select the standby window. With no status
  match, C1:B093 and C1:302C–3054 select the kneeling window at
  `currentHP <= floor(maxHP / 8)`. The kneeling cursor resets on each expiry.
* C1:106E dispatches idle service between two frame waits. Action service
  C1:10FA has no such dispatch, so idle cursors and standby poses hold during
  actions. Hurt and action animation clocks continue separately.

The native PC service preserves the nominal alternating 13/7-frame group
visits (20-frame period) rather than emulating the SNES PPU upload queue.
Occasional extra source queue stalls are deliberately absent. It uses four
bytes of battle state, including the generic action's saved standby facing.

ARM tests in `tests/test_battle.c` cover the two visit intervals, active versus
waiting animation, deferred timer ownership, an action's idle freeze, all four
initial directions, the exact low-HP boundary and recovery, re-aiming after an
enemy crosses the party, and preservation of pre-attack standby facing.
