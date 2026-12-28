# 1999 A.D. connected areas

The expansion continues DIV-013. The fifteen overworld locations retain their
contemporary interiors. Seventeen additional rooms use the same scene loader,
event interpreter and renderer. Their entrances are local to the buildings or
woodland they extend; the borrowed scenes' original story exits are suppressed.

## Short regional quests

- **Room for One Tree:** read the seed-library advice, open the surviving
  garden's irrigation valve, then plant its seedling. The reward is a Speed
  Capsule. The old forest remains cleared; this is one small garden.
- **Keep the Channel Open:** compare the Works' instruments, restore its
  maintenance circuit, then ask the relay operator to distribute the readings.
  The reward is an Elixir. The warning concerns observed tremors; residents
  neither predict Lavos nor avert the Day of Lavos through this quest.
- **The Names Beneath:** match Medina's civic invoice with a woodland stone's
  maker's mark. The rubbing can be found before the invoice. Returning it
  restores ordinary human and imp names to a public record and awards a Magic
  Capsule. The stone and sealed enclosure remain in place.

The museum also has a small repair interaction with a local dialogue epilogue, and a
locked case that opens for Lucca alone and holds the [Pico Magnum](restored-items.md).
Its state is byte 2E79.
Quest rewards are awarded once. Ordinary victories remain cleared; escaping
leaves an encounter available. Saved state occupies the existing save block at
system offsets 2E70-2E7F, after the Sanctum and before Dream progress.

## Chests

Six chests stand where the borrowed maps have theirs:

| Room | Item | Bit |
| --- | --- | --- |
| Medina Woods | Lapis | 0 |
| Medina Woods | Hi-Ether | 1 |
| Fallen Stone | Strength Capsule | 2 |
| Arris Service Bay | Barrier Sphere | 3 |
| Arris Seed Vault | Turbo Ether | 4 |
| Trann Pollinator Gallery | Shelter | 5 |

`chests` in `data/rooms-1999.json` gives each its tile, item and bit. The bits are
those of system byte 2E78, numbered from chest 344, so opening one changes neither the original
scene's chest nor another room on the same map, and the original's never opens these.
A new game, New Game Plus included, closes them again. `world_treasures` in
`src/world/world_tiles.inc` chooses the list for collision, the A button, the
opened picture and the Select map. `visit_chest_tests` in
`tests/test_world_travel.c` opens every chest both ways.

The enemy the ROM and the DS call a Prehistoric Frog is a Tree Frog here (`species` in
the data file); in the Hunting Range it keeps its name.

## Strength of the enemies

The era can be visited as soon as the party has the Epoch. The way on then leads up Mount Woe
(scenes 392 to 394), whose ordinary enemies are of level 29 to 31 with 250 to 260 HP and 216 to 253
EXP. `strength` in the data file puts this era's enemies a little below that: level 25 to 27, 100
to 220 HP and 150 to 185 EXP. The ROM's own values, level 8 to 19, suit the times it meets them in,
and stay there. What a strength does not name (resistances, items, AI) is the ROM's. Acid and
Alkaline trade most of their armour for HP: a sword no longer needs ten strokes, and
lightning still hurts them most. `visit_enemy()` in `src/battle/battle.c` reads the rows.

## Ways between rooms

A way down has a picture and a movement of its own (`way` in the data file):

- `lift`: a square pad of floor grating. The party gathers on it and it sinks into its
  shaft. The floor round the pad is drawn again over the party (`cover`).
- `hatch`: a door in a machine wall (Porre Dome, Energy Works), which opens first.
- `arch`: a doorway the party walks into (Medina Dome, Archive Dome).
- none: a gap in the wall or the wood, at the edge of the room.

`watch_ways()` in `tools/visit_rooms.py` writes the script and `visit_room_way_taken()`
in `src/world/world_entry.inc` makes the change of room. The Select map marks a lift with a
green square and any other way with a line on its edge.

An object without a person stands on the picture its line describes. The Bore
Monitor holds the lower dial and the relay breaker of "Keep the Channel Open".

Enemies patrol between fixed points until a battle starts, then return to
their places. The ROM bars its own walkers from most of the floor in scenes 249 and 257, so a
patrol ignores that tile bit (command `0D`) and still stops at a body.

## Lore boundaries and inspiration

All new conversations and quest events are original expansion fiction, not
recovered or official 1999 dialogue. Geography follows the completed overworld.
Fiona's former forest has been cleared for the domes; only the garden remains.
The larger woodland route is north of Medina, reached through the survey camp.

The local source scripts establish these historical boundaries:

- Arris' seed and food scenes: scene 214, text table F7:4900, indices 26, 34,
  59, 5A, 5E and 64. The Enertron sustains people; it does not grow food.
- Fiona's restoration: scene 158, table F8:4A50, indices 66-71. Global 19E
  bit 0 records the undertaking; bit 1 records Robo's recovery. Dialogue must
  not assume that the optional restoration was completed.
- Medina's changed leadership: global 1A1 bit 7, checked in scenes 33 and 36
  and set in scene 181. New civic relationships do not assert that this
  optional outcome already occurred in the party's history.

The local CT PLUS.sfc matches the supplied CT+Final.2.1.ips applied to the USA
source ROM (5,700 records; output SHA256
153ab210d395dd10919a5319c9839b506dc3049a36586819234b11df5b40ea94).
Its layouts, dialogue and quests are not imported. Regular encounter inspiration:

| Formation | Local hack evidence |
| --- | --- |
| Acid and two Alkalines | Scene 229, script 40 at DB:4190; enemy loads at body 119, 147, 175 |
| Two Gnawers and a T-pole | No hack source: a forest formation of ordinary enemies, in place of the hack's |
| Two Tree Frogs and a Vampire Bat | Frogs and bats are shown as wildlife in biodome scene 420; this forest formation is new |

No hack bosses are imported. Enemy rules remain those of the
unmodified source ROM; their strength is above. Existing music assets are reused.

The domes are lived in, not sealed. Traders and travellers use the outer doors
every day, while other residents choose to stay inside. What the party sees of
a large dome is its entrance: the residents mention levels, homes and a market
farther in, and only some of those can be visited.

## Presentation and verification

Plain-wall replacements remove bright, shuttered and kitchen windows from
borrowed interiors. They use ordinary E4 tile copies into the existing mutable
map buffer, without copying collision properties or changing other eras.
The same copies lay floor over the closed chests of the borrowed maps, except where
the room has a chest of its own in that place.
The custom dome interiors and their furniture remain the current era art.

The existing event extraction step assembles the added rooms; no separate
loader, renderer or extraction step is introduced. Required validation includes
the cartridge build, ARM tests, source checks and checkpoint replay. Baseline
frame comparisons distinguish intended 1999 changes from other scenes.
