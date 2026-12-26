# Comparing battles with the SNES

`tools/checks/battle_trace.py` records a fight on SNES9x and on the port into the same
fields every frame, lines them up and scores the differences. It covers enemy
walking, turn and hit timing, arena collision and sprite clipping for any
enemy, so a new fight or enemy needs no new measuring code.

```bash
python tools/build.py
```

```bash
python tools/checks/battle_trace.py
```

| Command | What it does |
| --- | --- |
| `python tools/checks/battle_trace.py` | Compares every scenario in `data/battle_scenarios.json` and prints the first difference per field. |
| `--enemy 0x13,0x1E` | Runs those enemies in the scenario's arena, on both sides. |
| `--enemy sweep --frames 1000` | Runs one enemy per distinct mover record and body size in the ROM's E4 table (81 today) and prints a table. |
| `--check` | Fails if any score is worse than `data/battle_trace_baseline.json`. `tools/verify.py --routes` runs this. |
| `--update-baseline` | Accepts the current numbers. Use it after an improvement. |

Results go to `build/re/battle-trace-<scenario>.json`, with the raw recordings
next to them as `.pkl` files.

`python tools/checks/battle_trace_divergence.py --all` summarizes the first mismatch
of each recorded field across saved pairs. It ignores foot offsets of at most
one pixel, shows nearby movement/turn/action context, and records hashes of
the input traces in `build/re/battle-first-divergences.json`. It does not run
either emulator or establish causation: frame-zero differences can reflect the
alignment or setup, and forced-enemy formations remain diagnostic leads.
The report also lists one-sided idle cadence ticks only when both recordings
had the same prior counters, excluding reloads and action spans. For example,
the retained original Blue Imp pair has an SNES-only tick at aligned frame 77.
This observation does not identify the cause or justify a fixed skip rule.

## Adding to it

- **A fight.** Add a scenario with a SNES save and walk, and a port developer
  checkpoint. `config` pokes the port's settings to match the save; the Blue Imp
  save is in Active mode (`$2990` C4, `$2989` 00) while the checkpoint is in Wait
  mode.
- **An enemy.** Nothing to add: `--enemy` pokes `$1101+obj*2` on the SNES and
  `g_battle_enemy_override` on the port before the fight. Sweeps also give Crono
  999 HP on both sides. These are measurement pokes, never fixtures.
- **A field.** Add it to `snes_frame` and to the port's `g_battle_trace` export
  in `battle.c`, then to `record_port`.

## What it compares

| Field | SNES | Port |
| --- | --- | --- |
| Feet | `$1D0C+i`, `$1D23+i` | `g_battle_feet` |
| ATB | `$AFAB+i` | `units[i].atb` |
| Arrival latch | `$9826+i` | `movement.arrived` |
| Mode, leg active, cadence, heading | `$974A`, `$98A7`, `$9897`, `$9786` (`+e`) | `units[3+e].movement` |
| Random index | `$26` | `rng.index` |
| Turn pointer and order | `$B185`, `$B163` | `turn_ptr`, `turn_order` |
| Action span and damage | `$A013`, `$AE91`, `$A3D1` | `action`, `actor`, `script.show` |
| Arena cells | `$7BFD` bit 6 | `g_battle_grid` |
| On-screen rectangles | none (the SNES shows the whole arena) | `g_battle_view` |

Clipping is scored two ways. `clipped_frames` counts every frame a unit's opaque
rectangle leaves the LCD or the field rows. `clip_avoidable` counts only frames
where the whole formation would have fit, which is always a camera bug. A forced
tall enemy in the canyon arena can't fit, so only `clip_avoidable` means something
for most of the sweep.

## The rules it established

All of these were read from the ROM, then confirmed by the traces.

- **Arena collision.** C1/285A + C1/2926 test every 16x16 cell under the body
  box against `$7BFD`: a border template (CC/E46D) plus each field tile's mover
  bit. See `arena_blocked` in `battle.c`.
- **Random stream.** Battle boot draws the turn order (C1/8030) and then a
  permutation of the enemy slots (C1/8097, `$B23A`). Missing the second one
  shifted every later AI roll onto the wrong enemy.
- **Turn channel.** On odd idle passes (`$27`), C1/82B3 scans the turn order from
  `$B185` for the next unit whose ATB has run out, and C1/847E offers that one
  unit a turn.
- **The lost frame.** That scan overruns, so the frame after an odd pass's ATB
  tick runs no pass, handler or ATB tick. The per-frame stepper (CF/F978) still
  steps. Ticks therefore take 2, then 3 frames. This replaces the old fitted
  "4 of 5" rule.
- **Mode arming.** `$974A` reads FF for the first 15 frames of the fight, so
  handlers count down but do nothing. Slow Blue Imps never showed this; faster
  enemies stepped 10 frames early until it was modelled.
- **Enemy actions.** `$A013` rises 3 frames after the turn, and the first op runs
  24 frames after that. `$A013` clears 5 frames after op 01, against a PC's 2.
- **Enemy scripts.** Every enemy action except Gato's song now runs its ROM
  script. The hand-written Blue Imp attack struck 59 frames early, and its tech 7
  ran 185 frames against the SNES's 256.
- **Missing targets.** C1/8DB2 checks the target when the turn starts. An enemy
  seat with no live unit ends the turn at mode 4, with no action and no cursor
  step. Any other missing target redraws a living PC (C1/8DE4).
- **Selector 5.** C1/A452 redraws until the seat is alive, and that is one random
  draw per try (`raw % 99`). The port already does this.
- **Status actions.** A poison tick (C1/8945) and an MP regen tick (C1/8BB1) each
  run tech 7F as a whole action through C1/895B, with PC 0 as actor, one at a time,
  and the fight waits for it. The port used to show only a popup. Enemy record byte 7
  loads into `$5E4E` and `$5E53`; only enemy A7 sets it.
  `--status poison` inflicts poison on seat 0 on both sides and prints its ticks. In the
  Blue Imp fight the first tick opens on the same frame, with the same damage; it shows
  2 frames late and closes 1 early. The HP falls at the close, 65 frames after the popup.
- **Slot 2's opening target.** Three frames after the opening AI pass, `$B170`
  (`$B16E+2`, enemy slot 2's tech target) drops by one, once, for any enemy and any
  `$B23A` permutation. So slot 2's first single-target tech aimed at seat 0 reads
  FF and redraws through C1/8DE4, which is where the extra draws in enemies 14, 35
  and 95 came from. In a three-PC fight the same drop would aim it one seat lower.
  This is measured by poking `$B16E` in the Blue Imp fight only. The instruction
  wasn't found, and no other formation or party size has been checked.

## Where it stands

In the Blue Imp fight, the turn order, random stream and arena grid match. ATB,
pointer, cadence, feet and every mover leg match frame for frame through frame
76, apart from the third imp's 1 px. The four actions run 1, 5, 6 and 11 frames
late at open, show and close, with the correct actors. No frame clips.

In the 81-enemy sweep over 1000 frames, `clip_avoidable` is zero for every enemy.
First steps and action spans stop at the end of the window or of the fight, and an
action still open at the end counts. The tool used to read past both, so the
SNES's game-over teardown (07, 7E, B0) looked like walking.

What's left, by cause:

- **Skipped lost frames.** This is a CPU budget race, not a game rule, and the port
  doesn't model it. `tools/checks/snes_scanline_probe.py` logs the scanline at each frame
  wait. On a skipped frame the work finishes at V222-224, just before the NMI at V225;
  on a lost frame it just misses, and the next wait is reached around V50. Margins are
  so thin that the probe's own stub, a few instructions per wait, parts from the clean
  run by frame 672. Measured predictors failed: in the 82 recordings a handler firing
  or a running mover calls 61% of odd passes right, against 77% for always guessing
  lost, which is what the port does. Matching it exactly would need SNES cycle counts
  for all the battle's per-frame work. Sweep rates may also be skewed by enemies
  running with graphics that aren't loaded.
- **Enemy 0F (sweep artifact).** Its counter tech 6D names seat 7 as a co-actor
  (`$AE98`), which this forced formation leaves empty. The SNES action then never
  closes, and its "walk" is that script. The port carries on without the partner.
- **Status action timing.** Poison and MP regeneration now retain separate
  C1/82A2-style turn-order cursors. Each expired timer waits for its own
  channel's odd-pass offer; MP regeneration is rearmed after each 25-visit
  expiry instead of batching all ten. This reproduces the mechanism that
  staggered A7's three timers. In the 1,800-frame A7 fixture, the original
  opens/closes the first three status actions at 618–704, 711–797 and
  804–890; the port reaches 627–712, 717–802 and 807–892. Before this
  change the port reached 604–689, 690–775 and 776–861. Thus the staggering
  is closer, but there is still a 9/6/3-frame open difference and a one-frame
  duration difference. `python tools/checks/test_status_channel_rom.py` executes the
  original cursor routine, and `python tools/checks/status_a7_compare.py` records
  both machines with A7 substituted in emulated RAM. Other status channels
  and SNES frame-overrun timing remain separate limitations.
  The next shared-scheduler step is to represent the remaining status timer
  flags and their pending handlers, following the source's C1/8231 timer
  pass, C1/82A2 cursor pass and C1/8313 handler-resumption order. Verify
  the two implemented channels are not a substitute for all 13 channels.
  The original C1/8B2C handler reloads MP regeneration at 25 visits normally,
  12 under Haste, and 50 under Slow (including both effects together); the
  port now uses the same reload, verified by `python tools/checks/test_regen_reload_rom.py`.
  Stop is still different: the C1/8231 original-instruction fixture shows a
  Stop timer at 60 falling to 57 when Stop, poison and ATB channels are active,
  or 58 when poison is already pending. A timer at 2 wraps to 255 in that same
  pass. The port does not yet model this shared-channel interaction.
- **Random draws.** 12 of the 81 enemies end the window at a different index, down
  from about 23. 07, 16, 47, 0E, 3B, 3F, 8D and B6 look like action timing drift
  pushing a draw past the window. 0F and 3E are artifacts of the forced formation. D9
  draws a different count on one action, not traced. F6's slot 2 draws 3 extra in the
  opening pass that also drops `$B170`, also not traced.
- **Failed transforms.** With no hidden form (forced 3E), the ATB stays at zero on
  both sides, but the port retries the AI at each offer and draws more, while the SNES
  draws far less often. Real formations carry their hidden forms.
- **Opening load time.** A few enemies (3A, 58, 9D, 9E, B3) hold their ATB up to 36
  frames longer at the start on the SNES. It varies by enemy, and looks like
  graphics load time. Not modelled.
- **Third imp's landing.** It lands 1/16 px lower than on the SNES, inside the
  event engine's jump.

Forced enemies stand at Blue Imp positions and use graphics that aren't loaded,
so a sweep finding is a lead to check rather than proof of a bug in that enemy's
real fight.
