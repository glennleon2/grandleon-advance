# Colours of the DS bonus rooms

The Lost Sanctum and the Dimensional Vortex are built from the tile sets of
SNES rooms, and most DS rooms keep those rooms' colours. The port gives many of
them palettes of their own. Only colours change: tiles, maps, collision, exits
and scripts stay as in the DS release (DIV-020 in
[source-divergences.md](source-divergences.md)).

| Look | Scenes | Rooms |
| --- | --- | --- |
| Aurora night | 602-607 | Vortex ice cliffs, with a shimmer |
| Cooled basalt | 608-615, 655 | Vortex volcano |
| Cryo laboratory | 616-623 | Vortex laboratory |
| Blossom wood | 628, 650 | Vortex forest |
| Ginkgo falls | 634, 644 | Vortex waterfall |
| Emerald dawn | 532-535 | Prehistoric Mount Emerald |
| Sandstone | 540-555 | Lost Sanctum fortress |
| Ancient gold | 559-575, 652 | Tower of the Ancients |
| Red clay and fern | 583, 584, 653 | Prehistoric reptite village |

The Middle Ages sides of the mountain and the village (536-539, 668, 585, 586,
654) keep their DS palettes, so the two ages still look apart. Lights,
chests and torches keep their source colours.

## Data

`data/room-recolours.json` lists surfaces: a name, palette entries written
`row.first-last`, and a ramp from dark to light. `tools/room_recolour.py`
places each entry on the ramp by its own OKLab lightness, so the shading drawn
into the tiles survives. Entries under `follow` take the ramp's colours without
widening its range. An entry given to two surfaces stops the build.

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
as before, so no step was added to a load. The heaviest frame of every ice
battle is unchanged, and all 12 fights played out identically under the same
inputs.

## Checks

`tools/checks/test_room_recolour.py` holds the surfaces, the unlisted rooms, the
laboratory's lights, the programs' timing, and the shimmer's first phase and
entry seed.
