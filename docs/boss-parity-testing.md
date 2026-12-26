# Boss and tech verification

The final cartridge passes the recorded boss, tech, ARM-unit and checkpoint
acceptance gates. The palette ownership fix prevents field colours from using
slots overwritten by battle effects. Nearest-colour matching remains enabled
within the available slots. Rendering changes and the lossless opacity layout
are described in [battle rendering](battle-renderer-performance.md).

## Cartridge identity and budgets

The playable cartridge is `build/Grandleon Advance (USA).gba`, SHA-256
`f359d9977128518fca10e212613310cac132694c4379c7e23b54071dda3cf572`.
Its immutable copy, matching ELF and symbols are in
`build/boss-parity-audit/final/`. The standard build is reproduced byte for
byte by the isolated control compiler recipe.

| Budget | Same-assets control | Final | Change |
| --- | ---: | ---: | ---: |
| Cartridge bytes | 16,836,328 | 17,430,520 | +594,192 |
| EWRAM bytes | 261,732 | 259,580 | −2,152 |
| Allocated IWRAM bytes | 30,712 | 30,648 | −64 |

The cartridge remains below 32 MiB. The application stack reserve is unchanged.
The source-opacity data stays directly readable; no frame-path decompression
or expanded mask buffer is added. On the controller-driven Mega Mutant entry,
`g_scene_load_profile[0]` measures 173,569 cycles in the control and 170,904 in
the final build. The scene-ownership guard advances a counter instead of
clearing the cache records.

The original USA SNES image has SHA-256
`06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`.
The control cartridge has SHA-256
`275c30aad387d6ca18578dd000b4aa5537be3ebadc4827682f05083b41153a31`.
Machine-readable results and input identities are in
`build/boss-parity-audit/verification.json` and the individual replay reports.

## Boss runtime

`tools/checks/boss_runtime_test.py` enters every non-Magus `boss-*` checkpoint through
ordinary controller input, checks the actual enemy identities through the
matching ELF layout, and pulses A during combat. Combat RAM is read-only.
Both Magus checkpoint rows are excluded.

All 40 checkpoints pass across 132,294 observed video refreshes: 291 party
attacks and 185 enemy attacks, with no VM faults, script faults, missed display
commits or over-budget commits. The maximum sampled net work plus previous
VBlank IRQ is 262,483 cycles. The GBA frame budget is 280,896 cycles.

The four previously failing fights pass on the final cartridge:

| Checkpoint | Control missed commits | Final missed commits | Control peak cycles | Final peak cycles |
| --- | ---: | ---: | ---: | ---: |
| Black Tyranno | 1 | 0 | 342,726 | 255,120 |
| Final Queen Zeal | 13 | 0 | 294,823 | 262,483 |
| Son of the Sun | 3 | 0 | 360,050 | 250,677 |
| Mega Mutant | 64 | 0 | 377,590 | 259,750 |

Each fight runs for at most 3,600 refreshes, stopping on victory, defeat or a
fault. This is bounded runtime coverage; it does not complete every encounter
or exercise every AI phase, counter or scripted transition. The commit gap
independently detects missed refreshes even when the sampled cycle sum is below
the frame budget.

```powershell
python tools/checks/boss_runtime_test.py --require-smooth
```

The final report is `build/boss-parity-audit/final-bosses/report.json`.
The same-assets control measurements are in `final-control-bosses/report.json`.

## Tech rendering and performance

Both native allocation and full 1,024-tile background pressure complete all
116 player/combo tech records and all 256 enemy-tech records. Each sweep has
373 casts because the enemy smoke case is repeated: 372 distinct action IDs.
Each sweep observes 123,789 action updates with no incomplete casts, script
faults, missed commits or over-budget commits. The peak summed costs are
266,715 cycles for native allocation and 273,065 for full pressure.

The strict comparisons pass for every action: script state, movement, sound
cues, tint, blend state, palettes, OAM, decoded objects, field tiles and recorded
pictures have zero differences. The final native-versus-pressure comparison
and the native before/after comparison both cover all 372 IDs. This checks
allocation independence and preserved rendering; it does not substitute for
matched SNES encounter recordings.

```powershell
python tools/checks/battle_lab_test.py --sweep --enemy-techs --native --trace --require-smooth --out build/techs-native
python tools/checks/battle_lab_test.py --sweep --enemy-techs --trace --require-smooth --out build/techs-pressure
python tools/checks/battle_lab_compare.py build/techs-pressure build/techs-native --require-identical --expect-actions 372
```

Final traces and reports are in `build/boss-parity-audit/final-native/` and
`final-pressure/`. Comparison results are `final-pressure-comparison.json`
and `final-before-after-comparison.json`.

## Required checks and remaining scope

The standard cartridge build passes `-Wall -Wextra -Werror`. The required
`python tools/build.py --tests` and `tools/checks/emulator_test.py --unit`
pass 1,244,914 ARM assertions with zero failed suites. The unit cartridge hash
is `3e3a6dc85752839f45b059d40872f90c5f467184c8ffd8570296518945a70c40`.

The checkpoint replay passes 663 checks. All 106 captured images are byte for
byte identical to the same-assets control, including the Magus previews.
The lossless native-video validation passes all 13 checks, including every
emitted sprite's opacity bits and the field palette reservation. The 91 focused
host checks and repository-wide Ruff also pass.

The separate opening-controller route retains its pre-existing empty-Item-list
expectation failure on both controls; it is not counted as a passing gate.
The dependency inventory now parses all 256 original enemy programs; the
shared Red Beast terminator is verified by an original-ROM execution test. See [enemy parity audit](battle-enemy-parity-audit.md)
and [battle lab](battle-lab.md) for the matched-interpreter evidence and its
fixture limits. Full phase-by-phase SNES encounter parity still requires
matched original-ROM encounter recordings. No battle mechanics or script waits
were changed by these rendering and storage fixes.

The continuing source encounter recordings and failing opening comparisons are
documented in [phase parity](boss-phase-parity.md). They do not change the
acceptance scope of the frozen cartridge above.

The later [battle camera framing checks](boss-camera-framing.md) bind the
clipping correction to a separate cartridge, full tech sweeps and checkpoint
image comparison. Their runtime checks remain bounded encounter observations.
