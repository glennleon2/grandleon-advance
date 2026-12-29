# Map collision, sprite priority and layer audit

The current imported catalogue contains 480 SNES-side maps (471 original field
rooms, one authored dome-interior map and eight world maps) and 126 DS fields.
`tools/checks/map_layer_audit.py` compares every imported field's complete layer
grids, collision words, property-grid dimensions and main/subscreen flags with
the supplied ROM data. `tools/checks/test_map_layer_sources.py` runs this check
in the normal source-verification suite. Unknown mismatches fail the check.

## Source-data result

All 1,535,232 field-property cells and 3,922,688 layer-map cells match.
Properties include collision shape, both passability planes, ignore-plane and
door flags, both sprite-front bits, mover solidity, conveyors and battle-wall
flags. The comparison includes the ninth metatile bits and follows shared
array references rather than assuming that each map owns an array.

The SNES check compares the generated data with `maps.scene_props` and the ROM
map decoder. It separately records changes between the original ROM and the
source-bound authored dome map. The authored map is not represented as an
original room. DS properties are independently reconstructed from the three
original property planes, and the original NitroFS file hashes are checked.
All eight world property grids pass `test_world_property_assets.py`; 1999's
intentional completed map remains under its existing source-divergence rules.

`test_scene_map_packing.py` also passes for SNES and DS: compressed runtime
maps, properties, pooled entry groups, mirror flags and DS tile dictionaries
reconstruct the extractor arrays. No cartridge or runtime map data needed a
correction during this audit.

## Collision and sprite-priority behavior

The original C0:9AD3 shape routine was executed for 8,192 pixel verdicts across
all 32 collision shapes; the native fixture hashes match. Native ARM tests
also cover the separate plane gate, stairs, doors, mover solidity and conveyor
behavior. Matching properties does not mean every tile should be traversable:
the source intentionally blocks terrain and can select different planes.

The renderer's committed priority pairs follow the distinct source writers:
arrival, a successful ordinary step, script placement, velocity setup and an
explicit priority command. The native world tests verify the bedroom's
unequal stair-mouth flags, the source's crossed placement behavior, and the
retained pair on an idle or blocked actor. Source sprite units own their
priority; they are not cut by an arbitrary pixel-row boundary. The seven
sprite-priority source tests pass, as does the independent reconstruction of
all 436 generated sprite banks, including each retained priority-ownership
hash. Raw SNES script inspection found no literal writes to the committed
priority, actor-priority or contact-mode pages needing another live-state
consumer in the current imported programs.

The imported DS NCER banks contain 17,174 OAM records. Every one has normal
OBJ mode and encoded priority zero; this inspection found no nondefault NCER
priority or object-window flag silently discarded by the cell converter.
That static fact does not establish every runtime priority override or every
actor overlap in every quest state.

## Displayed output

The current DS graphics proof cartridge passes both camera positions of all
126 fields: 9,676,800 actual GBA PPU pixels match the source-bound converter.
Its SHA-256 is
`c0363eb017a4fa004a7817214d0385a55a6ce78e9c5c1f92cd2f03d02d15db82`.
The old proof cartridge differed in scene 595; rebuilding it from current
assets removes that stale-artifact mismatch. The proof tests static maps,
scrolling, priority and blend registers. It has no actors and is not an
independent DS-emulator comparison or a quest-completion test.

The independent SNES background decoder passes all imported maps against the
ROM-derived reference with the converter's recorded differences retained.
There are 94 scenes with 20,767 differing pixels in those reference rasters;
these counts are not the number of differing pixels across every full map.
The report retains each scene's count, composite-palette error and preview
adaptation metadata under `recorded_visual_differences`.

These differences prevent a claim of pixel-perfect SNES rendering. Five
scenes' counts are accounted for by their Select-preview colour reduction;
17 other scenes have recorded composite-palette approximation. The remaining
72 have recorded differences without either explanation, including the
main/subscreen blend adaptations. They are not reclassified as correct
merely because the historical count still matches. In particular, scenes
331 and 333 each retain 2,142 reference-pixel differences. No new priority-bit
or layer-map mismatch was found, but these existing colour/compositing
limitations remain for further renderer work.

## Verification and limits

The game and ARM test cartridges build using the existing generated assets.
The ARM suite passes 2,608,055 assertions across 12 parts; the checkpoint replay
passes 804 checks, and the area-map replay finds marks for all 449 checked rooms.
The game image used by those replays has SHA-256
`00797b112c7585280e3b788226d5209439241fc998d1c6303d540bc331c797f8`.

The full verification initially reports one battle-layer-preservation failure:
Fire Whirl in Mystic Mountains compares a newly prepared ring cell against
its pending VRAM upload. The current checker separately bounds such late
cells to one cell for one frame rather than accepting a persistent missing
background. Its focused rerun is recorded separately. Other source checks,
including the complete map comparison, pass. No renderer or storage code was
changed by this audit, so cartridge size, persistent RAM and scene-entry work
are unaffected by the new checks.

Static source agreement and these driven fixtures do not prove every possible
moving-actor overlap, script-driven tile state, camera pan or collision route.
The Magus stage and the permitted Dream Devourer/Lavos staging divergences
remain outside source-staging correction. The detailed report and logs are
under `build/map-layer-audit/`; the DS PPU report is
`build/dream-fields-gba-verification.json`.

The focused battle-layer repeat was stopped before completion; no passing
result is claimed for that repeat. The initial full-suite failure remains
recorded for the separate layering investigation.
