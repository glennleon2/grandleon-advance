# Boss phases, endings and stat-tech targets

This page records the boss comparison made after the decision fixtures: what each
fight does at three HP levels, how it ends, and two rules that were wrong.
Magus is included for his rules. His stage, camera and positions stay redesigned
(see [boss stage](battle-stage.md)).

## Stat-tech turns without a remembered target

Actions `12` and `15` change the enemy's own stats and then cast a tech at the
target remembered in `$B16E`. That byte is `FF` until the enemy's first action
`02`. The native turn used to give up in that case and plan the same entry again,
so the enemy never acted while that section applied.

Eighteen enemies can reach such an entry before any `02`: `0A`, `99`, `9B`, `9C`,
`9F`, `BC`, `BE`, `C5`, `C6`, `C7`, `C9`, `CB`, `CE`, `E3`, `E5`, `E6`, `EF` and
`F9`. They include the Mammon Machine (`0A`), Black Tyranno (`BC`), the Lavos
Core (`CE`) and Magus (`F9`). The Lavos Core rolls one of four programmes
(action `04`), and stopped for good when it rolled the one that starts with tech
`98`.

The original turn (C1:9FD2, C1:C1DD, C1:8DB1) resolves the target like this:

| Tech group (CC:86C9) | Target seat is empty or fallen | Target is `FF` |
| --- | --- | --- |
| `01`, all allies | First living ally, no random draw | Same |
| `08`, all party members | First living member, no random draw | Same |
| `07` and `0B`, one opponent | Draw among the three party seats (C1:C82D) | General redraw at C1:8DD1 |
| Others | Party seat: general redraw. Enemy seat: movement mode 4, no action (C1:8DB8) | General redraw |

The turn is kept only when no party member is standing. `src/battle/battle.c` follows
this table for actions `02`, `12` and `15`. The stat changes wait for the enemy's
approach, as the original's arrival gate at C1:84A3 comes before the whole turn.
`test_stat_tech_without_remembered_target` covers one-opponent and all-party
techs with an unset and an empty target.

Actions in 9,000 frames with every enemy held at 6% HP and a passive party:

| Fight | Original | Port before | Port after |
| --- | --- | --- | --- |
| Magus | 9 | 0 | 10 |
| Mammon Machine | 9 | 0 | 9 |

## Death reactions need the reaction scan

A death reaction (counter condition `20`) comes from the same C1:8626 scan as any
other reaction. The scan covers the targets of the action just closed, and skips a
counter and an enemy tech whose element has bit 3 (C1:8E97). The port used to arm
a death reaction for every enemy that fell, so some reactions ran that the
original never plays:

| Fall | Original | Port before |
| --- | --- | --- |
| Atropos XR spends herself with tech `76`, which targets the party | Falls once | Used `76` a second time |
| Black Tyranno's death reaction `7F` also fells Azala | Battle ends | Azala answered with tech `1F` |
| An enemy fells itself with `7F` | Falls once | Used `7F` a second time |
| Ozzie's switch counters with `7F` | Counter arms nothing | Used `7F` a second time |

`7F` is not a heal: it fells every enemy on its user's side. The original was
observed for the first two rows as they stand, and with listed techs replaced by
`7F` in memory for the turn and counter cases. Ozzie's switch follows from the
counter case; its own fight was not run on the original.
`withdraw_unscanned_death_reactions` in `src/battle/battle_actions.inc` applies the rule, and
`test_self_destruct_runs_once` and `test_counter_that_fells_its_own_enemy` check it.

## Phase comparison

Forty prepared fights ran on both consoles at 6%, 45% and 100% enemy HP for 9,000
frames with a passive party. At 6% and 45%, 35 of the 40 use the same actions and
end the same way; at 100%, 36 do. The random streams differ, so action sets are
compared, not their order. The rest are explained:

- **Lavos Core:** the four random programmes make short samples differ. Runs from
  eight RNG values reach programmes 1, 2 and 4, and runs from other values reach 3.
- **Slash:** the port's checkpoint starts with the Lost Souls prelude. His own
  fight, reached through it, alternates tech `1D` and attack `01` as the original
  does.
- **Son of the Sun:** the original's battle flag stays set through the victory
  text. The flames go out one at a time on both.
- **Golem Boss:** the same scripted departure, 212 frames apart.
- **Lavos in the Ocean Palace:** a scripted loss. The original's prepared party
  has more HP and survives longer.

Yakra XIII and Atropos XR were compared separately, with story value 213. Atropos
uses the same 13 actions in the same order at every HP level. Yakra uses the same
actions in the same order at 6% and 45%. At 100% the order is the same too, but
his tech `77` confuses the original's unequipped party, whose own attacks take
turns between his; the port's checkpoint party wears gear that prevents it.

## Endings

Prepared victories of the same forty encounters lead to the same scenes, story
value, party and event flags. The Ocean Palace Lavos is compared as a scripted
loss. Losing to Magus, to Magus in the ocean palace flashback or to Yakra ends
the game on both. These are prepared fights, not earned playthroughs.

Yakra XIII and Atropos XR also end the same way on both:

- **Yakra XIII:** scene 438, then the castle epilogue in scene 21, with the same
  party and flags. Control returns on both.
- **Atropos XR:** control returns in scene 268 with Robo's party restored and the
  same flags.

Their checkpoints now start the fights as the rooms do. Yakra's uses the trial
room's event byte (`$69` = `10`) and Atropos's walks onto the room trigger
(`$13C` = `06`). Starting Atropos's scene directly left its trigger armed, so she
was fought twice.

## Reactions with an absent target

- **Sun Flame with the sun gone:** the original falls through to an entry with no
  attack and the port drops the tech. ATB, movement mode, RNG and HP end equal.
- **Melphyx's companions with Melphyx gone:** both commit tech `39` to the empty
  seat and drop it.
- **Son of the Sun without flames:** the original stays on entry CC:C87B and idles;
  the port idles once and moves on. The flames have 30,000 HP and 254 defence, so
  ordinary play does not reach this. It is left as is.

## Verification

- 2,476 ROM/ARM decision fixtures for Magus's two records (`F9`, `FA`) pass.
- The ARM unit cartridge passes 1,313,284 assertions.
- The checkpoint replay passes 795 checks.
- The Mammon Machine and Lavos Core each draw 3,000 frames with none late. Magus's
  stage has the same median, 90th-percentile and maximum render cost as before.

## Still open

- Full effect-frame comparison of later phases.
