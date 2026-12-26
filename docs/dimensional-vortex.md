# The Dimensional Vortexes

The three post-game Vortexes keep their DS rooms, enemies, bosses, chests and
story. The port changes how long it takes to reach their dungeons, what a
second visit costs, one boss and what the player is told. The changes are in
`tools/vortex_rooms.py` and `data/dimensional-vortex.json`; the divergence is
recorded as DIV-021.

## What the DS game does

Each Vortex rolls one of eight fixed chains of rooms when the party enters
(`FC31`, kept in dream service byte `20`). A chain crosses about five rooms from
earlier in the game, then reaches a refuge with a save point. The refuge opens
onto a new dungeon with a Shade at its end.

Reviews and player accounts agree on the weak half and the strong half:

| Criticised | Praised |
|---|---|
| Old rooms are crossed exactly as before | The new dungeons and their puzzles |
| Old enemies are far too weak for the party | Equipment and the Shades' stat rewards |
| Bosses other than Dalton and the Dream Devourer are dull | Dalton, the Crimson Shade and the Dream Devourer |
| Little story explains the place | The link to Schala |

The DS data shows why:

| Measure | Present | Future | Antiquity |
|---|---|---|---|
| Highest level in the old rooms, apart from the new-monster rooms | 46 | 30 | 31 |
| Levels in the new dungeon | 30–60 | 60 | 45–60 |
| Chains (of 8) that show the era's own new room | 3 | 4 and 5 | 5 |

The new rooms of the Future and Antiquity routes hold chests, among them a
Master's Crown and an Angel's Tiara. The DS game shows them only on some rolls.
Leaving for the world and returning repeats the whole chain.

## Changes

**Three rooms, one always new.** Every chain is now three rooms long. The
Present always has Hallowed Falls (597), Antiquity always has Strath (596), and
the Future always has both the Ancient Keep (598) and the Curious Village (599).
Every old room still appears in at least one chain. The order varies by roll.

**A direct way back.** The first arrival at a refuge is remembered for the rest
of the game. After it, the mouth of that Vortex offers to go straight there or
to take the long way. The long way remains for its chests and for charming.

**Won fights stay won for the visit.** In the cliffs and the volcano, a beaten
group does not return when its room is entered again. Entering the Vortex from
the world brings every group back, so the dungeons can still be used to gain
levels and capsules. The laboratory is left alone: its fights are the price of
being seen by its robots.

**The Alabaster Shade.** It is the only Shade with a single attack spell.
Below half HP it now lowers its guard for one turn, with the DS game's own
line, and then casts its two Icefalls together instead of apart. The guard drops
by 60 of 150 and returns after the second cast. This is the opening move of the
Dream Devourer's strongest attack, seen first where it is survivable. Its HP,
statistics, spells and the number of casts in a cycle are unchanged.

**Gaspar's lines.** Once the Vortexes are open he says where they are and that
they are made of the party's memories. He has one new line after the first and
the second Shade. The DS warning after the third is unchanged. Each line is said
once; the next conversation is his ordinary one.

## What was left alone, and why

- **Old enemies are not made stronger.** A stronger enemy in a room that exists
  only to be crossed makes the crossing longer.
- **Shades other than the Alabaster.** The Steel Shade has four attacks and a
  counter, the Crimson Shade's partner removes status protection, and Dalton
  changes phase. The accounts that rank them do not ask for more.
- **Rewards.** The Vortex equipment is already the best in the game.
- **The Dream Devourer.** Its rules stay those of the DS game.

## Tying the added content together

A single five-part questline (Sanctum, bridge, tower, Vortexes, Eclipse) was
examined and not adopted. The parts that hold up are already in the game or are
listed above. The rest fails for these reasons:

- **Lavos stands in the middle.** The Sanctum opens when the Black Omen appears,
  the Vortexes after an ending. A chain across the two makes a player finish the
  least liked content to reach the best liked.
- **New Game+ resets quests but keeps levels.** Level bands of 38 to 60 describe
  a first playthrough only. The Vortex needs an ending, so most of its visitors
  are above them.
- **Themes by era do not fit the rooms.** The Antiquity route does have the
  cliffs and the Future the machinery and a split party. The Present has the
  volcano, whose lava switches are navigation, not combat.
- **One cause weakens each story.** The Sanctum is about a settlement and what
  the party's help becomes. The Dream Devourer is about Schala. Making one the
  symptom of the other takes the point from both.
- **The Arena is a pastime.** A story reason to visit it would turn it into an
  obligation.

What does connect them is light and optional: the Vortex laboratory already
opens into the Sanctum's Millennia Wood, Gaspar names memory as the thing being
fed upon before the Eclipse shows what feeds, and the Alabaster Shade teaches a
move of the final fight.

## Saved bits

| Dream service byte | Use |
|---|---|
| `20` | Rolled chain (DS) |
| `25` | Refuges reached: bit 0 Present, 1 Future, 2 Antiquity |
| `26` | The last of Gaspar's rift lines spoken |
| `32`–`39` | Fights won during this visit, cleared as the party leaves a Vortex's mouth |

The mouths' first function must roll its chain within one visit of the script
budget, so the clearing is done where the party steps into the rift.

No DS script uses the added bytes; `tools/vortex_rooms.py` checks this. They
reset with the other quest bytes in New Game+.

## Storage and load cost

The scripts, text and fight table add 1,824 bytes to the cartridge and use no
new RAM. The fight table has 46 more rows. It is searched when a room's enemies
are set up, when a fight ends and when a script in a DS room calls another
object, never while drawing.

## Tests

`tools/checks/test_vortex_rooms.py` walks all 24 chains through the edited scripts.
`tests/test_sanctum.c` wins every listed fight and checks its bit.
`tests/test_dream.c` checks when each of Gaspar's lines is due.
