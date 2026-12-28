# 1999 A.D. as a place to visit

The original releases show 1999 A.D. only as the Day of Lavos. Their data
still holds an unfinished overworld for the era. The port completes it and
lets the party walk it (DIV-013 in [source-divergences.md](source-divergences.md)).

## What the ROM holds

World 7 (scene 503) has its own tileset, palette and grid. The grid is
finished only for Truce, northern Zenan and the western half of the middle
landmass. The rest is flat grass, the walkability table is mostly empty and
the entrance list is one unarmed record. The DS release ships the same grid
beside a finished overview, `menu/bg/minimap_W-1999`, which shows the whole
world with its coastlines, domes and roads.

## The completed map

`data/world-1999.json` holds both layers as block numbers. A `..` cell keeps
the ROM's own block, so the finished part stays the ROM's. The rest follows
the DS overview: 1000 A.D.'s terrain in 1999's tiles, with its castles, towns
and bridges gone and Medina's half two blocks further east.

The map goes beyond the DS overview in these places:

- Roads that stopped in open country now lead to a door, and the clearing in
  the forest north of Medina Dome has a dome.
- The highway crosses the strait between Truce and Zenan, and a causeway
  reaches the island that was Lucca's.
- Porre has a port: three piers off the southern shore.
- The northern dome of the Choras continent is a machine dome.

Bridges and piers use twelve added 8x8 tiles (posts, lit pylons and pier
ends) in the road's own palette. They fill tile numbers 896-907 and cover
blocks 120-125, which the era leaves unused.

Every door stands on the middle of a road block, so the roads are the ROM's own straight
pieces, corners and crossings. The ROM draws no dome that way, so the pictures move instead:

- The city is drawn three pixels right of the ROM's place, from 65 added tiles.
- A small dome is drawn half a block right of its two-block footprint, from the ROM's tiles.
- The machine domes keep their place. The road to each is three pixels right for its whole
  length, in cover blocks 158-160.

The added tiles take numbers 908-979 and the moved domes cover blocks 150-183. Where a moved
dome overlaps a forest's edge, the dome's 8x8 tile replaces the trees'.

`tools/world_1999.py` turns the data into the packets the world extractors
read. Walkability comes from 1000 A.D.'s table, whose ground blocks are the
same pictures. The engine looks walkability up by ground block, so a dome's
walls and door use a copy of the block below them under an unused number.

Three trees of the ROM's grid stand on ground its unfinished table leaves open, so the
Epoch could land inside them. `trees` in the data file marks them, in 8-pixel cells, with
the bit an entrance has: it refuses the Epoch and lets the party walk. The
landing rule is the original's (C2:4533): it asks only whether the ground under the Epoch
is walkable, never what is drawn over it.

## Places

| Place | Region | Interior borrowed from scene |
| --- | --- | --- |
| Arris Dome | Truce | 228 |
| Observatory | Truce | 358 |
| Truce Cottage | Truce | 16 |
| Ashtear Museum | Island | 4 |
| Trann Dome | Zenan | 269 |
| Fiona's Garden | Zenan | 402 |
| Porre Dome | Zenan | 248 |
| Energy Works | Middle | 267 |
| Workers' Lodge | Middle | 62 |
| Relay Station | Middle | 56 |
| Smith's Rest | Middle | 40 |
| Medina Dome | Middle | 360 |
| Ruins Survey | Middle | 359 |
| Choras Dome | Choras | 476 |
| Archive Dome | Choras | 403 |

## Rooms

`data/rooms-1999.json` gives each place its people, dialogue, song, arrival
and exit. `tools/visit_rooms.py` assembles a field event program from it, and
`tools/extract_events.py` writes the programs to
`build/generated/visit_room_assets.c` and the dialogue into the event text
catalogue under table `3FFF00`, which no ROM script names. The dialogue is
original to the port.

An entrance record marks a room with destination bit `2000`, which no ROM
record sets. `enter` in `src/world/world_entry.inc` loads the borrowed scene's map and runs
the room's program instead of the scene's own (`event_enter_program`). The
borrowed scenes hold no treasure chests, and their own exits are not used.
Arris Dome and Trann Dome sell supplies, Smith's Rest sells equipment, and
the cottage and the lodge restore the party. All use the ROM's shops.

The wall screens of Arris Dome, Porre Dome and Choras Dome are black in the maps. Their
picture is a sprite (NPC 7F) that the borrowed scene's own script places and keeps
switched off (animation 4) until someone uses the console, when it powers up (0, 1), shows
its picture (2) and powers down (3). In this era the screens are in use, so a room gives
the sprite's position in pixels as `screen`, on the console's object, and it loops
animation 2.

The small buildings are domes too, so their rooms have no windows and are lit by white
lamps. `covers` lists copies of map tiles, [x, y, width, height, to x, to y], that put a
plain wall, a shelf or a hanging of the same map over each window. The room's program
makes them (event command E4) before the picture shows, without the floor's properties.

Each room has a `tone`: red, green and blue multipliers in sixteenths, that set its
interior apart from the scene it borrows: within three of 16 in the large domes, and up to
eight, most in blue, for the white light of the small ones. It is
applied once on entry to the 128 map colours of both palette pages. Colours
that a palette sequence drives (lamps, screens, flames) are left alone.

The menus and the area map show the place's own name. Saving is off inside,
since a save names a scene and would resume in the borrowed one, and the
borrowed scene's area map does not fill in.

## Getting there

On the Epoch's time gauge, A on 1999 A.D. starts the Day of Lavos as before.
Select on the same mark visits the era: the Epoch arrives as it does in any
other. The Select button and the choice show at the top of the screen while the needle rests on 1999 A.D.

## Cost

The map, rooms, dialogue, caption and tones add about 77 KB to the cartridge
(32,443,628 to 32,520,508 bytes, measured together with the save point flash
and a boss checkpoint). Entering a toned room takes about 52,000 cycles more,
a fifth of one frame; other scenes do no extra work.

## Checks

`tools/checks/test_world_1999.py` checks that original blocks keep their picture,
every door opens and is joined by land to its neighbours, no road ends short
of a dome or pier, everyone in a room stands on its floor within reach, and
each program and message is well formed. `visit_room_tests` in
`tests/test_world_travel.c` enters and leaves all fifteen rooms on the ARM
cartridge. The `world-1999` checkpoint starts
beside Arris Dome.
