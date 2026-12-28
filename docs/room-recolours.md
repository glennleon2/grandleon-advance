# Colours of the DS bonus rooms

The Lost Sanctum and the Dimensional Vortex are built from the tile sets of
SNES rooms, and most DS rooms keep those rooms' colours. The port gives many of
them palettes of their own. Only colours change: tiles, maps, collision, exits
and scripts stay as in the DS release (DIV-020 in
[source-divergences.md](source-divergences.md)).

| Look | Scenes | Rooms |
| --- | --- | --- |
| Aurora night | 602-607 | Vortex ice cliffs, with a shimmer |
| Cooled basalt | 608-615, 655; rock only 630, 642 | Vortex volcano; the caves built from its tiles |
| Cryo laboratory | 616-623, 637, 659, 660 | Vortex laboratory; the factory hall and the two rooms it leads into |
| Blossom wood | 628, 650 | Vortex forest |
| Ginkgo falls | 597, 634, 644 | Vortex waterfalls, Hallowed Falls among them |
| Emerald dawn | 532-535, 596, 625, 649 | Prehistoric Mount Emerald; Strath, the mountain path and the summit of the Vortex |
| Sandstone | 540-555, 598, 632 | Lost Sanctum fortress; the Ancient Keep and the broken floor of the Vortex |
| Ancient gold | 559-575, 641, 652 | Tower of the Ancients; the long hall of the Vortex |
| Warm house | 599, 600 | The Curious Village of the Vortex and the room behind it |
| Cryo sewer | 636 | The sewer of the Vortex, in the laboratory's colours |
| Moonlit chapel | 627 | The cathedral of the Vortex |
| Overgrown ruins | 629 | The ruined laboratory of the Vortex |
| Jade palace | 633 | The Ocean Palace room of the Vortex |
| Mossy dungeon | 635 | The prison of the Vortex |
| Violet void | 638 | The Black Omen room of the Vortex |
| Twilight maze | 639 | The Forest Maze of the Vortex |
| Copper dome | 643 | The 2300 A.D. dome of the Vortex |
| Red clay and fern | 583, 584, 640, 653 | Prehistoric reptite village; the overgrown cave of the Vortex |

The Middle Ages sides of the mountain and the village (536-539, 668, 585, 586,
654) keep their DS palettes, so the two ages still look apart. Lights,
chests and torches keep their source colours.

A Vortex room takes the look of the room it shares a tile set with. "Shares" is
measured: of the room's drawn 8x8 tiles, 81% to 100% also occur in the listed
rooms of that look, in the same palette row. Rooms 630 and 642 take the volcano's rock without
its lava, because the entries of the lava hold the sand floor of 630. The Vortex rooms
599, 627, 629, 633, 635, 636, 638, 639 and 643 share too little with any
other bonus room and have looks of their own. Rooms 626 (the hazy mountain) and 631 (the
moonlit stairs) keep their DS colours, which their light depends on. So do the entrances (595, 661, 662), the
refuges (601, 663, 664) and 624, 665 and 666: the DS release already gives each Vortex
colours of its own there.

## Data

`data/room-recolours.json` lists surfaces: a name, palette entries written
`row.first-last`, and a ramp from dark to light. `tools/room_recolour.py`
places each entry on the ramp by its own OKLab lightness, so the shading drawn
into the tiles survives. Entries under `follow` take the ramp's colours without
widening its range. An entry given to two surfaces stops the build.

Three things depart from the ramp:

- `tone` scales red, green and blue in sixteenths instead, as the rooms of 1999 A.D. do.
  The warm house uses 18, 16 and 12, twice the shift of the wooden homes' first tone there.
- `keep` lists, by scene, entries of the surface that stay on the DS colours. The mist
  over Hallowed Falls (597) does, while the falls behind it take the ginkgo water.
- `accents` give a value to an entry that none of the room's tiles uses, and repaint one
  leaf with it in each listed tile. The gold trees get orange leaves this way: 45, 28 and
  82 in rooms 597, 634 and 644. The tiles are changed in place, so no room holds more tiles.

In the violet void only the lines change. The bright floor and the glow around it hold
the same hues in rows 4 to 6; row 6 and the light entries of rows 4 and 5 stay on
the DS colours, so the floor has no seams.

A DS room has two copies of its palette, and both come from this data:

- the field graphics, `tools/dream_field_assets.py`, whose composite rows are
  derived after the recolour;
- the event program's palette page, `tools/dream_routes.py`.

Palette programs (running water) are recoloured with the same ramps. A program
that no room uses unchanged is not stored.

## The aurora

A shimmer is one more record of the room's palette program, the service that
already moves water and lava. It runs in the field, in dialogue and in battle,
so the aurora adds data and no code. Each has 16 phases of 14 frames, about 3.7
seconds from green through teal to violet and back. "Aurora ice" uses record 4
in all six rooms, and "aurora sky" record 5 in the three rooms with a horizon.

## Cost

Measured against the same sources without the recolours, before the waterfall's
grass (two rooms, palette values only) was added:

| | Without | With |
| --- | ---: | ---: |
| Cartridge | 33,204,952 bytes | 33,207,480 bytes (+2,528) |
| EWRAM, IWRAM | | unchanged |
| Scene load, mean of 63 rooms | 348,325 cycles | 348,402 cycles |
| Ice battles, median work per frame, 12 fights | 86,511 cycles | 86,595 cycles |
| Ice battles, late frames | 0 of 22,642 | 0 of 22,642 |

A frame is 280,896 cycles. The largest single load change is +6,920 cycles, in
scene 634, where different colours merge into different composite rows; scenes
628 and 650 lose as much. Entry copies the same seed and the same palette page
as before, so no step was added to a load. The rooms added since are measured in
[rom-size.md](rom-size.md#sample-copies-movies-and-room-palettes). The heaviest frame of every ice
battle is unchanged, and all 12 fights played out identically under the same
inputs.

## Checks

`tools/checks/test_room_recolour.py` holds the surfaces, the unlisted rooms, the
laboratory's lights, the rooms that lead into each other, the tone, the kept mist, the
accents, the void's light, the programs' timing, and the shimmer's first phase and entry seed.
