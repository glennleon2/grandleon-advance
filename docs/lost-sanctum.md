# The Lost Sanctum

The Lost Sanctum is the DS release's side story: a reptite village in
Prehistory and a human village in the Middle Ages, joined by two Gates, with
Mount Emerald, a fortress and a tower between them. Its rooms, scripts,
characters, enemies, chests and story are the DS ones. The quest line is
shorter (DIV-016 in [source-divergences.md](source-divergences.md)).

## What the DS version gets wrong

Reviews and player reports agree on the causes:

- the same mountain is climbed about ten times, with fights that return on
  every visit and cannot be avoided;
- most errands are one object carried between the two ages, so each step is
  two Gates and a world map walk;
- the bridge asks for three materials one after another and then five meals,
  and none of these returns shows anything new;
- the rewards arrive after the point where they would matter.

The rest of the game avoids all four. Its enemies stand in view, a cleared
path stays quick, and a place is visited again when something in it has
changed. The changes below apply those rules and keep every place, boss,
item and story scene.

## Changes to the quest line

| Place | DS | Port |
| --- | --- | --- |
| Ordinary fights | return on every visit | stay cleared once won, except in the two woods, where materials are gathered |
| Gate rooms | lead to the world map | also lead straight to the other age |
| Mount Emerald | climbed on foot each time | the Nu Guardian, once beaten, carries the party up; another Nu carries it down |
| Water Vines, Prismastone and cave | open one after another | can be looked for in the same outing |
| Bridge materials | one at a time | all three can be brought together |
| Feeding the bridge Nu | five trips with five meals | one Hearty Lunch from the cook; the Nu finishes the bridge in the same scene |
| The other four foods | quest objects | useful items found on the spot |
| Tower of the Ancients | fourteen rooms | five rooms without a chest or an event are bypassed |
| The fortress | first mentioned when it opens | an elder in the Middle Ages tells of it beforehand |

## Bosses

Script edits are data (`boss_ai` in `data/lost-sanctum.json`). HP, attack and
rewards are unchanged.

- **Goldhammer** announces the stance that answers blows with Rush.
- **Nu Guardian** answers two blows in four with Stop or Sleep, not three.
- **Nu Master** answers half of the blows, not all of them.
- **Archaeofangs** use Soul Link once each, and the partner returns with a
  quarter of its HP. A spent link is held in the enemy's unused vigor byte
  (`CT_SANCTUM_LINK_SPENT`), so its own revival does not renew it.
- **Tower spirit** answers one sword blow in four outside its stance, and
  magic is safe outside it.

## Items and chests

The DS adds weapons, armour, helmets, accessories and quest objects that have
no SNES inventory ID. Each has an unused native ID in `data/lost-sanctum.json`
with the DS numbers. The Lapis, Elixir and similar items keep their own IDs.

A chest record is `x, y, payload` at overlay 4 `1FE9C`. The table at `1F424`
holds the number of records before each scene, so a scene's own records lie
between its entry and the next one. Records 256 to 319 belong to the Sanctum
and 314 to 342 to the [Dimensional Vortex](#the-vortex-chests).

### The Vortex chests

The Vortex rooms hold 29 chests, records 314 to 342, in scenes 596 to 650. They
use the same table, saved bits and opening code as the Sanctum's. Eight pieces
of gear appear only there:

| Item | Native ID | Effect |
| --- | --- | --- |
| Venus Bow | `2D` | basic attacks deal 777 |
| Spellslinger | `49` | last digit of MP scales the damage |
| Apocalypse Arm | `4A` | critical hits deal 9999 |
| Dreamreaper | `BC` | critical hits deal four times the damage |
| Regal Plate | `45` | Stamina +10, Magic Defense +10 |
| Regal Gown | `46` | all damage reduced by a third |
| Shadowplume Robe | `47` | Magic Defense +20, less magic damage |
| Master's Crown | `48` | damage x1.25, prevents status ailments |

IDs `45` to `48` are the original's stronger fists. The original picks Ayla's
fist from her level while a fight runs (`C1:FAD0`) and always saves `44`, so
those IDs never reach the inventory.

The DS applies the Crown, the Venus Bow and the Nu Arcana to the finished
damage, after Protect, then the 9999 cap (overlay 3 `02129690`).

## Saved state

| Bytes | Use |
| --- | --- |
| `2E10`-`2E30` | the DS story flags, at their DS addresses |
| `2E51`-`2E58` | 64 opened chests, records 256 to 319 |
| `2E59`-`2E64` | up to 96 won fights |
| `2E65`-`2E67` | 24 opened chests, records 320 to 343 |

These bytes were unused and zero before, so an older save opens with its
new chests closed.

## Script details

`tools/event_relink.py` edits scene scripts as assembly and lays them out
again, so every branch and function address follows. With no edit it returns
the source bytes. `tools/sanctum_quests.py` holds the edits.

- **Poses past a sprite's own bank.** In scenes 587 and 589 the scripts play
  finite actions that a sprite's bank does not have. The DS has no bound
  there (`0213E5B8`, `0213E2A0`) and reads on into the next rows.
  `RUN_ON_ACTIONS` in `tools/dream_sprite_assets.py` exports those rows.
  Playback ends with whichever of the cell and time rows is shorter.
- **Objects without a sprite.** A quest flag can keep an object's sprite from
  loading while its script still runs. A finite action then takes no time.
- **Result check after a silent reaction.** An enemy whose corpse stands runs
  no death sequence. If its last reaction only stores a flag, no later action
  runs the result check either. `silent_reaction_result` in `src/battle/battle.c`
  runs it. The Archaeofang fight needs this when both fall.

## Checks

- `tools/checks/test_sanctum_quests.py`: chest tiles and bits, item IDs, bypassed
  rooms, unchanged relinking, added messages.
- `tests/test_sanctum.c` in the `dream-tests` cartridge: item
  records, equipment effects, saved bits, shops, cleared fights.
- The ten Sanctum checkpoints in
  [developer-checkpoints.md](developer-checkpoints.md).
