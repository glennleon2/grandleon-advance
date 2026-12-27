# Player and enemy tech stress audit

The measured cartridge is `ead001e0707da84e07fa63ae37f5f4c4863ab1292e3db43c79192345f84a9b50` (31,658,976 bytes).
Its immutable image, ELF and symbols are in `build/tech-stress-audit/cartridge/`;
the aggregate data is [summary.json](../build/tech-stress-audit/summary.json).
The build started from `fa1cf31` with local changes, most subsequently committed
as `626e5e1`. Other edits continued during the measurements. Results apply to
the preserved cartridge, not automatically to later source or asset changes.

## Current checkout

The public repository is `glennleon2/grandleon-advance`. The source and tool
layout has moved to subsystem directories and Python build/verification drivers.
Recent work includes native cutscenes and endings, expanded dialogue portraits,
menu targeting and sounds, DS bonus encounters, retained room lights during
effects, the audio mixer, effect-map loans and field rendering. The audit uses
the working build, including the lighting and performance changes.

## Findings

1. **Allocation-dependent slowdown:** native allocation is smooth, but the
   896-tile fixture has nine late commits and five over-budget commits. This
   reservation brackets the largest original rooms (893 tiles); it is still a
   synthetic Canyon fixture, not evidence that each affected action slows in
   each naturally dense room. Maximum cost is 294,244 cycles against 280,896.
2. **Allocation-dependent picture differences:** Shock (32), Super Volt (65)
   and Frog Flare (101) differ from native allocation at 896 tiles. Differences
   affect respectively 156, 257 and 171 captured updates, beginning at action
   updates 225, 294 and 237. At update 320, the differing pixel counts are 290,
   512 and 64, in small strips with x coordinates 16–47 near the top of the
   screen. Isolated reruns reproduce them. This is a GBA allocation comparison,
   not a matched SNES picture comparison.
3. **Exhaustion slowdown:** reserving all 1,024 tiles causes 90 late commits and
   70 over-budget commits, peaking at 329,533 cycles. It exceeds every original
   room's occupancy. Its pictures match native allocation for all 628 distinct
   paired actions, despite the slowdown.
4. **Source parity remains bounded:** player and enemy comparisons retain
   path/cue and timing diagnostics described below. No refresh-only mismatch
   is classified as a gameplay defect, and no source CPU stalls were added.
5. **A detailed profiling tool was broken:** `battle_speed_profile.py` passed
   the wrong arguments to `bank_damage` and named obsolete/incomplete IWRAM
   banks. The corrected tool checks every current frame and work bank. Its
   eleven actual heavy-tech measurements finish with zero bank damage.
6. **Shock's developer-lab repeat does not start:** making Shock the first
   single-case cast triggers `Select repeats the completed presentation` at
   native and 896 allocation, while the initial cast completes without faults.
   Eight restoration updates do not resolve it, and a diagnostic extension
   at 1,024 tiles observes no repeat within another 180 neutral updates. The full sweeps only
   test Select-to-repeat on their first action, Cyclone. This remains a separate
   lab repeat-path failure, not proof that Shock cannot be recast in ordinary
   fights. Logs are `logs/grandleon-audit-shock-repeat.log` and
   `logs/grandleon-audit-repeat-delay.log` under the audit directory.

## Complete presentation sweeps

Each main sweep casts all 116 player single/dual/triple tech records, all 256
original enemy tech records and all 256 enemy identities' primary attacks.
One enemy-tech smoke case is repeated: 629 casts, 628 distinct trace names.
The enemy identities and tech records are separate axes, not all enemy/tech
combinations. Reserved records and body parts are not extra standalone bosses.

| Allocation | Casts | Incomplete/fault/unsupported | Late commits | Over budget | Peak cycles |
| --- | ---: | ---: | ---: | ---: | ---: |
| native | 629 | 0 | 0 | 0 | 264,166 |
| tiles896 | 629 | 0 | 9 | 5 | 294,244 |
| exhausted | 629 | 0 | 90 | 70 | 329,533 |

At 896 tiles the late player records are Luminaire (8), Frog Squash (40),
Aura Whirl (57), Falcon Hit (71) and Aura Beam (75); late enemy records are
58, 155, 180 and 187. Shock, Super Volt and Frog Flare's picture differences
do not require a late commit in this fixture. Full slow-frame records are
retained in each allocation's `report.json` and in the aggregate JSON.

All layer-preservation checks finish without approximated cells. The strict
native/896 and native/1024 comparisons each pair 628 actions over 176,688
updates, including eight restoration updates per action. Blend/layer/OAM,
planned palette, field-tile and sound comparisons have no reported differences.
The 896 comparison has three picture differences; the 1024 comparison has none.

The strict gates **fail**, with live-state differences in 66 and 64 actions
respectively. `GbaOracle.tick` explicitly documents that live VM and shadow
state may already describe the next update at a libretro PPU boundary, while
the copied video is the completed picture. These state differences are retained
as unresolved diagnostics. They are not silently discarded or presented as
proof of allocation-independent script timing.

## Real encounters and heavy effects

All 46 non-Magus boss checkpoints reach battle, with 147,825 observed refreshes,
zero script faults, zero late commits and zero over-budget commits. Peak sampled
cost is 248,172 cycles. Archaeofangs and Tower Spirit initially time out in the
generic idle-entry harness; normal northward movement and A pulses reach both
fights, and their separate 3,600-refresh runs pass. Each encounter is bounded at
3,600 refreshes, stopping earlier at an outcome; this is not every phase or a
complete victory route for every boss. Clipping was not enabled as a gate.

Eleven prepared heavy-tech casts in Magus, Dream Devourer, Heckran, Golem Boss
and Lavos Core cover 6,434 action updates with no late or over-budget commits,
no IWRAM bank corruption and a minimum measured stack margin of 256 bytes.
The fixtures learn techs and refill MP before entry, then use the ordinary
command validator. They do not patch enemy rules, timings or render state.
Magus is measured for performance only; its mechanics remain exempt from
SNES parity. Dream Devourer and 1999 Lavos retain their staging exceptions.

## Original-ROM comparisons

The SNES recordings execute the verified local original ROM in SNES9x. The
recorders' in-memory setup is documented in `snes_tech_lab.py` and
`snes_enemy_tech_lab.py`; these synthetic fixtures are not natural boss routes.

Player recording tries all 116 techs across 37 parties:
97 casts are captured on SNES, 19
are refused or excluded there (including revival). The port replay compares
87 completed casts; 84 have matching
paths, feet trajectories and sound sequences. Missing completed port cases are
[13, 14, 15, 48, 57, 64, 69, 71, 102, 105]. A zero process exit does not conceal these gaps.

The retained non-timing differences are:

- Heal Beam (29): SNES-only tail cursor on track 10, `208A`.
- Grand Dream (116): SNES-only tail cursor on track 9, `8116`.
- Twin Charm (81): matching paths/motion and 389-update close on both sides,
  but the port lacks the SNES's final `18:C0` cue in this replay.

These need matched outcomes, RNG/combat stats and instruction-boundary capture
before attributing them to a mechanic. The tail-cursor observations alone do
not establish a different executed program.

The enemy source sweep addresses every original tech. Position/seat-matched
replays are restricted to completed SNES casts whose target list is Crono alone.
The lab still has three PCs, so party-size-dependent repeats, hit outcomes and
co-actor behavior need their own fixtures. Both sets are compared against all
256 current Blue Imp traces, with separate completion and timing accounting.

| Enemy fixture | Cases | Outcome counts | Cases with interval diagnostics |
| --- | ---: | --- | ---: |
| all | 256 | {'same': 169, 'other': 31, 'repeat_candidate': 35, 'snes_incomplete': 21} | 91 |
| matched | 228 | {'same': 162, 'other': 30, 'repeat_candidate': 36} | 34 |

The first Blue Imp encounter retains 577 feet samples over one pixel from SNES
and an action-delta sum of 82; the last observed opening delta reaches 13
refreshes. Controlled A7 status action spans differ too. These raw comparisons
remain visible; permitted incidental CPU stalls are not gameplay failures.
The source and playable ARM Wait-mode movement fixtures pass after restoring
the previously missing local SNES state.

DS verification includes the 79 attack-record script-completion cases in
`test_dream_attack_tracks_complete`, ten added-tech animation mappings, DS
effect/control/target comparisons, and the bonus-content ARM cartridge. The
original 256-entry lab is not a separate full DS-tech sweep. No independent
matched DS runtime recording was available, so full DS timing, AI phases,
targeting and picture parity are not certified by this audit.

## Verification and reproduction

- Game and standard test builds pass. `tools/verify.py` passes its source
  checks, standard ARM cartridges and 802 checkpoint checks with 129 captures.
- Standard plus bonus ARM cartridges pass 2,591,969 assertions in 12 parts.
- The profiler passes Ruff lint and formatting; seven commit-ring checks and
  ten timing-comparison checks pass. Real heavy-tech replays verify the repair.
- Both large-enemy dissolve fixtures pass, including cache invalidation/flush.
- The aggregate timing suite is not green: it records the strict source
  differences above and its playable route stops at the ordinary new-game
  confirmation (`scene271`). Unaffected dissolve tests were run separately.
- The cartridge uses 259,864 EWRAM bytes and 30,680 allocated IWRAM bytes.
  This audit changes no gameplay code, storage representation or hot attributes.

Primary commands (matching local original-ROM fixtures are required):

```powershell
python tools/build.py
python tools/build.py --tests
python tools/verify.py
python tools/build.py --dream-tests
python tools/checks/unit_cartridges.py
python tools/checks/battle_lab_test.py --sweep --enemies --enemy-techs --native --trace --settle 8 --verify-layers --require-smooth --out build/tech-stress-audit/native
python tools/checks/battle_lab_test.py --sweep --enemies --enemy-techs --tiles 896 --trace --settle 8 --verify-layers --require-smooth --out build/tech-stress-audit/tiles896
python tools/checks/battle_lab_test.py --sweep --enemies --enemy-techs --trace --settle 8 --verify-layers --require-smooth --out build/tech-stress-audit/exhausted
python tools/checks/battle_lab_compare.py build/tech-stress-audit/tiles896 build/tech-stress-audit/native --require-identical --expect-actions 628
python tools/checks/boss_runtime_test.py --require-smooth --trace --out build/tech-stress-audit/bosses
python tools/checks/snes_tech_lab.py --out build/tech-stress-audit/snes-player
python tools/checks/snes_enemy_tech_lab.py --out build/tech-stress-audit/snes-enemy-all.json
```

The source replay job manifest lists every player comparison and the exact
eligible-tech list for the seat/position-matched enemy run:
`build/tech-stress-audit/source-replay-jobs.json`. Logs, screenshots, compressed
per-update traces and both failing allocation comparisons remain under
`build/tech-stress-audit/`. No parity baseline was loosened.

## Dense-field follow-up

The [dense-field repair](battle-pressure.md) addresses the reachable allocation
issues above. DS Mount Emerald reaches 910–912 tiles. The repaired 896- and
912-tile sweeps complete all player/enemy techs without late frames and preserve
all native-allocation pictures. The original findings remain as control evidence.
