# Native world vehicles

The world object arena now runs the original Epoch, shadow, boarding manager,
lead/follower boarding paths, Dactyl and follower/shadow state machines. The
native field host owns walking; source object modules take ownership for
boarding, flight and disembarking. Flight retains the original fixed-point
velocities, eight-pixel steps, world wrap, Dactyl cliff checks and Epoch landing
restrictions. The original C2:4AAD/4B8C programs own time departure and arrival.

On GBA, A boards or lands, the D-pad flies, and R opens Epoch time selection.
The seven-era selection uses a native handheld window, with the source era
tables, four-unit needle rotation, current-era skip/bounce and cancel/result
semantics. The original Mode7/HDMA gauge artwork has not been recreated.
Start/L and Select use the native field menu and map preview while aboard.

Native cold Continue rebuilds the Dactyl's four cached terrain probes before
accepting landing input. The native boarding box also consumes A before a
field entrance at the same position. These host initialization/ownership
rules have dedicated controller regression coverage.

The source C2:2B61 party tile copies are represented as ROM pointer selections,
covering the main32-tile blocks and both private2-tile strips for all seven
characters. Source C2:2882's first eight palette colors are installed in party
rows12–14. This adds8192 graphics bytes,112 palette bytes and1536 original
heading/facing/trigonometry bytes, without another mutable sprite atlas.
The world extraction manifest records the source packets and hashes.

Epoch's C3 animation programs use opcode 06 to queue graphics DMA at
C2:0F00. C2:27BC loads their source from C6:FDF0 packet 1 into $7E:C800.
The port stores the packet once as 4,096 bytes of native 4bpp tiles and
retains six byte-sized selectors for the destination pairs in the two OBJ
rows. Each selector change invalidates the cached world sprite pieces.
Ordinary era tiles, party graphics, and the animated tiles use the same
OBJ assembler. It reads both source tiles separately when the pair spans
two source ranges.

C2:2D13–2D2C sets the first four colors of world OBJ palette row zero
after loading the era packet. The extractor applies those writes, including
the shared shadow ramp used by the Epoch and Dactyls.

The parked Epoch, straight flight and right-facing turn match the original
captured sprite tiles and visible OBJ palette entries byte for byte. The same
comparison covers the three Dactyls, riders and shadows. In the mGBA prepared
flight route, the Epoch's peak work plus IRQ during the rightward turn rises
from 211,978 to 240,521 cycles as the changed tiles are presented. Both runs
present each frame after one VBlank throughout the sampled vehicle route.

Landing restores the song from the original packed96x64 region map and the
world script's mutable1B9B song table. The field-song hold29AE remains separate
from the current world song02AE. Original C2:29BA also establishes that the
collision packet selector is descriptor12 (hex), while descriptor14 names
BG3's map. Correcting the old14 lookup changes later-era collision/flight
properties; the opening worlds0/1 had matching indices and hid that error.

Version3 native saves append the original FF:FA7B records:027E:2 and0290:17.
Version1/2 files remain readable. The active vehicle selector028F is reconstructed
from a restored riding module2/3; it is transient in the original save design.

## Evidence and verification

The pinned readable reference is BelthasarProject revision
`9dcdf6261fa1b85ad282bfa82222350008633032`; its MIT attribution is retained in
`src/world/world_vehicle.inc`. Original USA-ROM observations are saved in:

- `build/re/rea-world-vehicles-20261028.json`, Evidence
  `ev_b3eec07483a8c219f12bb3516a382cf7c7d153199663c5f200ead5b0c315911a`:
  boarding/source-era tables and source instruction inventory. Linear decoder
  width errors outside selected valid entries are retained as a limitation.
- `build/re/rea-world-vehicle-graphics-20261029.json`, Evidence
  `ev_f23fbba54596fa6458866091c78d0b9df8a71e1d139760b032a474aeede43e30`:
  the original graphics packet, party copies and VRAM upload ranges. MVN's
  trailing bank-byte decoding is inaccurate in the linear listing; raw bytes
  and isolated instruction fixtures settle the selected copy operations.
- `build/re/rea-world-party-palette-20261029.json`, Evidence
  `ev_202c51773d9c1face43dae1e1c25afa81b2c0720199e236f2670c86ce46c6ffe`:
  packet0 character palette selection and original8D80/8DA0/8DC0 destinations.
- `build/re/rea-world-region-music-20261029.json`, Evidence
  `ev_72250b7edb503e1437468e66c4fd6ecb0e35f14c91bbee9d41f0b33b437b06b8`,
  and `build/re/rea-world-region-song-table-20261029.json`, Evidence
  `ev_b4fe3f1369edcd83a5eb4b9f4390f73823e4c68e6e1b781194656e27946d26a0`:
  the original property/region selectors and C2:2F4E landing song lookup.

`tools/checks/test_world_vehicles_rom.py` executes original65816 boarding, guard,
party-count and disembark-manager decisions in isolated scratch RAM. It also
executes the region-nibble and landing song routines for all eight eras,
including held field music, and checks source era/needle/palette tables and
prepared version3 fixture exports.
`tests/test_world_travel.c` adds native object-arena boarding, flight, landing,
gauge cancel, original trip and forbidden-landing tests.

`tools/checks/world_vehicle_route_test.py` is the controller/video route for
`epoch-world` and `dactyl-world`; it records its actual ROM identity and checks
in `build/world-vehicle-route-report.json`. Its scenarios mount prepared FRAM
before cold boot and subsequently use ordinary controls. They are separate
prepared entries, not earned vehicle access or an uninterrupted story route.
The route result must pass on the final cartridge before treating its bounded
claims as verified. No physical GBA result is claimed.

The catalogue's `staff-credits` row starts the ending at Leene's Bell; see
[developer checkpoints](developer-checkpoints.md#ending-credits).
