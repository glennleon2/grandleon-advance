# 1999 A.D. as a place to visit

The original releases show 1999 A.D. only as the Day of Lavos. Their data
still holds an unfinished overworld for the era. The port completes it and
lets the party walk it (DIV-013 in [source-divergences.md](source-divergences.md)).

## Connected areas and regional quests

The fifteen overworld entrances now lead to 32 connected rooms, including
service areas, museum galleries, seed storage, the surviving garden and the
Medina woodland survey route. Three short quests keep their own saved progress
and award their rewards once. See [connected areas](1999-connected-areas.md)
for routes, lore boundaries, encounter provenance and verification scope.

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

That table leaves the ground open below many of the era's mountains and forests, where the
party would walk inside them. `close_hidden_ground` walls every cell corner at which the
mountains and trees would hide at least half of a member. A cell takes a ground
block that shows the same below its cover, so no pixel of the map changes. Ground blocks
that look and act alike share one number, which frees enough numbers for the copies;
three are left. A file saved on ground that is walled now, or in one of the small clearings
the walls close off, loads with the party at the nearest location's door, and so does an
Epoch parked there (`src/world/world_refuge.c`).

Some trees of the ROM's grid stand on ground its unfinished table leaves open, so the
Epoch could land inside them. `trees` in the data file marks the cells still open there with
the bit an entrance has: it refuses the Epoch and lets the party walk. The
landing rule is the original's (C2:4533): it asks only whether the ground under the Epoch
is walkable, never what is drawn over it.

## Places

| Place | Region | Interior borrowed from scene |
| --- | --- | --- |
| Arris Dome | Truce | 228 |
| Observatory | Truce | 463 |
| Truce Cottage | Truce | 463 |
| Ashtear Museum | Island | 463 |
| Trann Dome | Zenan | 228 |
| Fiona's Garden | Zenan | 463 |
| Porre Dome | Zenan | 248 |
| Energy Works | Middle | 267 |
| Workers' Lodge | Middle | 463 |
| Relay Station | Middle | 463 |
| Smith's Rest | Middle | 463 |
| Medina Dome | Middle | 360 |
| Ruins Survey | Middle | 463 |
| Choras Dome | Choras | 476 |
| Archive Dome | Choras | 403 |

## The small domes' interiors

The eight small buildings are domes, so their rooms are built from the large domes' walls,
floor and doorway, with the furniture of ordinary homes. No room of the ROM looks like
that, and the port composes them on one map of 64 by 64 blocks, under location 463, whose
own map and script the ROM leaves empty.

`data/dome-interiors.json` names the wall and floor cells of Porre Dome (248), the pieces
of furniture and the scenes they are cut from (4, 16, 40, 248, 358, 476), and where each
piece stands. The Relay Station is laid out as a checkpoint: a guard rail with control
boxes and a marked gate, a console counter below the wall screen, and seats to wait on.

`tools/visit_maps.py` draws the rooms and stores them as the ROM stores a map: tiles,
blocks, a grid, floor properties and a palette. It writes the packets into unused space of
the ROM image in memory, so that the extractors read location 463 like any other. The map
has 666 tiles of the 768 a map can hold and 264 blocks of 512. The pieces use more colours
than seven palette rows hold: 87% of the pixels are exact, and the rest take the nearest
colour of their row. A colour of the dome never replaces one of the furniture.

The rooms stand far enough apart that none shows at the side of another. The area map
shows the room the party is in and no other (`area_map_own_part()`).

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
borrowed scenes' own chests and exits are not used;
[the added rooms](1999-connected-areas.md#chests) have six chests of their own.
Arris Dome and Trann Dome sell supplies, Smith's Rest sells equipment, and
the cottage and the lodge offer a bed. The shops are the ROM's, and follow the
story: the era opens with the Epoch (story point `AE`), so until `D2` each sells what
the Dark Ages do then (Kajar's supplies, shop 11, and Algetty's equipment,
shop 13), and afterwards its later stock (shops 15, 14 and 9, the last the Last
Village's after the Ocean Palace).

A rest follows Guardia Castle's (ROM script 244): the choice, the lullaby on a dark
screen, the party in the beds, and the walk away from them. `beds` in the data file gives
each member's place and walk, in party order, and `bed_view` the scroll. The
lodge has a bunk for each member. The cottage has two beds, so the third member lies on the rug
between them in the pose of a fallen fighter. A member sleeps and rises in one function,
because one whose function has ended follows the lead again. Everyone steps out at the side of
the bed and walks round it, never across a bed.

Every display is on. The wall screens of Arris Dome, Porre Dome, Choras Dome, the
Observatory and the Relay Station are black in the maps. Their
picture is a sprite (NPC 7F) that the borrowed scene's own script places and keeps
switched off (animation 4) until someone uses the console, when it powers up (0, 1), shows
its picture (2) and powers down (3). In this era the screens are in use, so a room gives
the sprite's position in pixels as `screen`, on the console's object, and it loops
animation 2. On the small domes' map the position comes from the piece. The round displays
have dark glass in a colour that nothing else on those maps uses, so a room lights them
through that one colour (`CT_VISIT_DISPLAY_LIT`).

No building of the era has a window. `covers` lists copies of map tiles, [x, y, width,
height, to x, to y], that put a plain panel of the same map over each window of Medina Dome
and Archive Dome. The room's program makes them (event command E4) before the picture shows,
on the wall's layer only, so that plants in front of it stay. `copies` do the same for other pictures: they put
bookshelves in place of the archives' candelabra and clear the glow around them (layer 3,
mask 4), and lift the laser barrier of Arris Dome's rising belt, as scene 228's own
script does. Its other belt only runs down. Trann Dome has the same map with the
barrier left shut and a worker in front of it, so its upper floor is out of reach
and its lift stands on the ground floor.

Each room has a `tone`: red, green and blue multipliers in sixteenths, that set its
interior apart from the scene it borrows: within three of 16 in the large domes. Every room
that is not in the style of 2300 A.D., the small domes, houses, archives and forge, takes
the same white tube light, [18, 20, 24] unless its scene is white already. In a small dome that is the
furniture's tone. Its walls and floor have a `shell_tone`, the recolour of a large dome near
by made 15% lighter by the lamps: Arris Dome's in Truce and on the island, Porre Dome's in
Fiona's Garden and Medina Dome's in the middle of the world. `ct_visit_shell_colours` tells
the two kinds of colour apart. It is
applied once on entry to the 128 map colours of both palette pages. Colours
that a palette sequence drives (lamps, screens, flames) are left alone.

The menus and the area map show the place's own name. Saving is off inside,
since a save names a scene and would resume in the borrowed one, and the
borrowed scene's area map does not fill in.

## Clothes of the era

Eighteen of the rooms' people wear clothes of the late 1990s: polos, blouses, cardigans,
trousers, work aprons and peaked caps. `data/npc-outfits-1999.json` holds
the pixels that differ from the person's own sprite, standing in each of the four facings,
in that sprite's colour numbers, so no palette is added. The rest of each picture comes from
the ROM when the game is built. Only the professor, who is drawn anew, has whole canvases.
`tools/visit_sprite_assets.py` turns them into actors numbered 768 above
their sources, which `tools/pack_rom_assets.py` stores with the original ones.
`dress_residents()` in `src/render/render.c` points the sprite lookup at them when a room of
the era loads and back when another scene does. The same people in other eras are
unchanged, and scripts still go by the source sprite.

Each has a portrait in the same clothes, chosen by rows for dialogue bank `3FFF00` in
`data/dialogue-portraits.json`. The guide of the Ashtear Museum shares Lara's sprite, but
neither her portrait nor her clothes: she has no gold hair clip. The professor keeps the
Zeal scholar's glasses, under an ivy cap. The cat, the imps, the figure in Medina's library
and the people without modern clothes look as they do elsewhere.

## Getting there

On the Epoch's time gauge, A on 1999 A.D. starts the Day of Lavos as before.
Select on the same mark visits the era: the Epoch arrives as it does in any
other. The Select button and the choice show at the top of the screen while the needle rests on 1999 A.D.

## Cost

The map, rooms, dialogue, caption and tones add about 77 KB to the cartridge
(32,443,628 to 32,520,508 bytes, measured together with the save point flash
and a boss checkpoint). Entering a toned room takes about 52,000 cycles more,
a fifth of one frame; other scenes do no extra work.

The clothes and their portraits add 58,592 bytes. Entering a room takes 7,800 to 9,400
cycles more, for the pass over the lookup; the frames after it cost at most 1,100 more of
the 280,896 in a frame. The rest scenes and the walls below the mountains add 1,336
bytes and no work in a frame.

The small domes' map, with the lit displays and the covers of the last windows, adds 31,336
bytes. Entering a room takes about 6,600 cycles more, for the second tone and the displays'
glass, and Medina Dome and Archive Dome 21,500 and 16,400 with their covers. The small rooms load in 317,000
to 340,000 cycles, where the maps they borrowed took 208,000 to 395,000. The frames after
the entry keep their rate in all fifteen rooms.

## Checks

`tools/checks/test_world_1999.py` checks that original blocks keep their picture,
every door opens and is joined by land to its neighbours, no road ends short
of a dome or pier, everyone in a room stands on its floor within reach, and
each program and message is well formed. It also checks that no pixel outside the roads
and domes changes, that no spot open to the party is half hidden by a mountain or a forest,
that nobody stands behind the furniture, that sleepers rise together, that the composed map
reads back from the ROM image, that every display is lit and that no window is left. `visit_room_tests` in
`tests/test_world_travel.c` enters and leaves all fifteen rooms on the ARM
cartridge. The `world-1999` checkpoint starts
beside Arris Dome.
