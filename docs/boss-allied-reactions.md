# Allied enemy reactions

Lavos Inner's left arm (CC, seat 6) opens with tech B1 targeting the right
arm (CD, seat 3). The original action records command bytes `56 B1 04 00`
at `$B19E` and puts seat 3 in the reaction target list at `$B3AC`.
The right arm selects CC:BD6C, tech 43, through condition 13 at CC:BD67.
C1:D508 records commands for every target; C1:8682 scans the reaction list
without restricting the attacker to a party seat.

The native host previously recorded and armed enemy reactions only for player
attacks. It skipped tech 43 entirely. The host now records original enemy
action classes from record byte 1, elements from byte 2, and arms allied
targets as well. Player element handling and the DS bonus enemy's separate
action records retain their existing paths.

The frozen gameplay candidate `phase-allied-final.gba` has SHA-256
`e3e1513decc3d4bc6bad59be920ae5f4a6cabadc3d1c4d2f28a10605a6913cf0`.
Its checkpoint replay passes 663 checks with all 106 PNGs identical to the
previous verified gameplay build. The standard ARM unit cartridge passes
1,244,939 assertions with no failed suites, including the live allied-tech
reaction. The unit image is SHA-256
`c9c8a6a880a417e37b09df3644e67d2c8e4eadd23c8260d57c0dcfa8d199a080`.

The matching opening now includes tech 43 in the original actor sequence.
The aggregate absolute open/show/close timing differences decrease from
2,899 to 279 frames in the 1,900-frame diagnostic window. Timing still differs.

## Which actions arm reactions

C1:8626 copies the committed action's targets from `$AD8E` to `$B3AC` and scans
them once while `$B2C0` is set; C1:881F clears it. Three cases arm nothing:

- a counter: its own targets are never scanned, so counters cannot chain;
- an allied tech whose element byte (CC:6FCA + tech * 11, byte 2) has bit 3 set
  (C1:8E97), which covers techs 01, 50, 69, 7E, 7F, 94, A0-A4 and B7;
- any action by a confused enemy, ailment bit 4 (C1:8657).

`action_arms_reactions` in `src/battle/battle_actions.inc` applies these rules to enemy
reactions. `test_enemy_actions_without_reactions` checks them. Death reactions
follow [the same scan](boss-turn-targets.md#death-reactions-need-the-reaction-scan).

## One action, and before anything else

`C1:8626` runs inside the turn whose action it follows. It visits each enemy that was
hit and calls `C1:8CF9` once for it, so two rules hold for every reaction:

- **It is one action.** `C1:8E4D` skips the step that moves an action list on while
  `$B2C0` is set. Op `04` therefore draws one of its four entries and the other three
  are not played. Yakra and Johnny list a second action that never runs.
- **It comes before the next command.** No gauge moves and no chosen command starts
  until the scan is over. The port keeps a delay of four frames before a reaction, and
  `reaction_waits()` in `src/battle/battle_turns.inc` holds everything else meanwhile.

Reactions drawn with op `04` belong to Mud Imp (`0F`), Sentry (`32`), Base (`68`),
Nizbel II (`9C`), Lavos's copy of Magus (`C9`), Magus (`F9`, `FA`) and record `FB`.
Of the added DS enemies, Steel Shade, Alabaster Shade, Soul Stalker, Nu Guardian,
Nu Master and Master-at-Arms use it. Goldhammer lists two stat changes, of which only the
first is played, [as in the DS game](#goldhammers-second-stat-change).

Magus with full gauges and commands chosen as early as possible:

| | Original, 9,000 frames | Port before, 6,000 frames | Port, 6,000 frames |
| --- | --- | --- | --- |
| Spells to one reaction | 1 | 1 to 4, the last always Shadow | 1 |
| Attacks followed by their reaction | All | 3 of 18 | All |

The Masamune's reaction is a drop of his magic defence from 50 to 20 without a spell.
His next reaction restores it. Both consoles do the same.
`test_random_reaction_is_one_action` and `test_reaction_precedes_queued_command`
check the rules.

### Goldhammer's second stat change

Goldhammer (287, scene 589) answers element `02` with `14 36 0D 37 00 37 00 37 00`, which
adds 13 to its magic, and lists `11 3C D2 3C D2 3E 6E 3E 6E` after it, which would set its
magic defence and defence. The DS game never plays the second. While its
reaction flag (`+52A`) is set, `02135394` in overlay 3 plays the action the scan found and
returns before the code that saves a place in the list, as `C1:8E4D` does.

The two actions were run by the DS game's own code, in an emulator, in the reaction list of
the first Archaeofang (290) with the condition always true, for 5,000 frames:

| Reaction list | Changes to magic | List position reached | Magic `36` | `3C`, `3E` |
| --- | --- | --- | --- | --- |
| As Goldhammer has it | 14 | first action only | +13 at a time, stops at 255 | unchanged |
| First action alone | 14 | first action only | the same, frame for frame | unchanged |
| The two swapped | 0 | first action only | unchanged | `D2`, `6E` |

The limit of 255 comes from a run that began at `E0`. Goldhammer's own fight was not
played. `test_goldhammer_repeats_first_change` in `tests/test_dream.c` checks the port
with its own script.

## Bounded layer preparation

The restored action exposes a first-use room-layer composition stall in scene
475. The 40-checkpoint runtime sweep finds one late commit in Lavos Inner:
1,731,191 net-plus-IRQ cycles, spanning eight refreshes. The other 39
checkpoints report no late commits, over-budget commits or script faults.
That gameplay-only candidate does **not** meet the performance acceptance gate.

The field-register path costs about 1,533,241 cycles on that frame; the
composite cell construction accounts for about 1,481,050 cycles. Profiling
and unsuccessful warm-up/compiler experiments remain isolated under
`build/boss-phase-fixes/`; they are not accepted renderer changes.

The accepted renderer prepares Destruction Rain's BG3 composites during its
tinted lead, two cells per preparation step. It reuses the menu scratch buffer,
keeps nearest-colour selection unchanged, and adopts only a complete matching
cache. Animated tile changes invalidate cached composite pixels or changed
transparency. Colour-only changes in directly mapped tiles remain valid, and
preparation waits on frames with pending background uploads.

The same-assets canonical control is 17,434,264 bytes, SHA-256
`2172aa1f50ba7231eec5d60caec6115840cf93ded1dcb61a3cbf32ed35b51771`.
The corrected image is 17,435,072 bytes, SHA-256
`b91415e590cfa0f695db89beeb39b385fd98b3383edbe6e387f95262e57adc5d`.
The renderer adds 808 cartridge bytes and no persistent RAM: both images use
259,748 EWRAM bytes and 30,648 IWRAM bytes. Both include the corrected Giga Gaia
checkpoint and the same ambient/caption implementation.

Both canonical checkpoint replays pass 663 checks; all 106 captured PNGs are
identical. A separate Lavos replay compares 918 matching committed battle
updates with zero pixel differences. The integrated runtime sweeps preceding
the checkpoint correction pass all 40 non-Magus checkpoints and all 373 casts
in each of the native and pressure tech sweeps, with zero late commits,
over-budget commits or script faults. These are performance and regression
checks, not complete SNES encounter parity.

The canonical corrected-route sweep also passes all 40 checkpoints over
132,259 observed refreshes, with zero script faults, late commits or
over-budget commits. Its peak is 263,419 cycles. Lavos Inner peaks at 225,021
cycles; Giga Gaia peaks at 208,676 across its 3,600-frame combat window.

Before the Slash phase correction, the standard playable build was 17,435,200 bytes, SHA-256
`5edff13839b1e16b28049128616e9e7b3ac6668d866bb021c6c2025081c809b1`.
It includes the subsequent world camera fix and passes the same 40-checkpoint
runtime totals, all 663 checkpoint checks, and all 106 unchanged checkpoint
pictures. Its required ARM unit build passes 1,245,033 assertions with zero
failed suites; the unit cartridge is SHA-256
`6a4d98ae1de535c8c9852037c38c54ef20f369ae4cd1f3a37d00fd557fcc3d87`.

The corrected Slash snapshot is 17,435,296 bytes, SHA-256
`913e86a2d188d6b1b7c9a6eb0a6755b8d1c0ff0867648c4d72f5affb879923ac`.
It passes all 40 runtime checkpoints (132,259 refreshes, peak 263,419 cycles),
663 checkpoint checks, and 373 casts in each tech sweep. There are zero script
faults, late commits or over-budget commits. The tech peaks are 267,708 cycles
with native allocation and 274,206 under full pressure. All 372 distinct
action traces have zero state, render or picture differences, both between
allocation modes and against the preceding integrated renderer. All 106
checkpoint pictures match the same-catalog renderer control.

The rebuilt ARM unit cartridge passes 1,245,033 assertions with zero failed
suites, SHA-256
`8047bd4e40312f6ae9a7f485e2b3ab2df9685c03e0539b2da13f9d410243e04b`.
The frozen source uses the standard compiler flags. The later shared-tree
standard build is blocked by separate world-gauge edits referencing missing
WorldAmbient fields in `src/world/world_gauge.inc`; those edits are retained. The
tested cartridge remains the immutable snapshot above, rather than the stale
shared output. Artifact identities and scope limits are recorded in
`build/boss-phase-fixes/final-verification.json`.

## Encounter identity

Opening comparisons now require identical enemy IDs in all eight seats.
The earlier Slash fixture compared unarmed 9D (3,200 HP) against armed 9E
(5,200 HP) in the same room. An intermediate diagnostic used the second
recorded encounter. The checkpoint now restores A3 bit 6 and correctly starts
with 9D, so its matching source is encounter 00 again. The original transition
to 9E is verified separately. See [phase staging](boss-phase-parity.md).
All seven retained openings still fail strict parity; none is certified as a
complete matched encounter.
