# Dream Devourer and prerequisite Vortex port

An Eclipse replay clears the 32,000 HP encounter, plays the DS knockout
script and records Dream's Epilogue in the Ending Log. The End of Time has
the DS warning and bucket choice. The full Vortex traversal still needs integration.

## Implemented components

`src/bonus/dream_battle.c` projects the complete source509-byte Dream Devourer AI into
the native battle operand format. It preserves all three normal blocks and
four reaction blocks, the32,000HP stats, and wide announcement identities.
The planner uses the existing cursor storage and adds no persistent RAM.
Its16 attacks come from the DS control, effect, extra-effect and targeting
tables. The battle host admits enemy 296 in scene 592, initializes its stats,
registers its Bestiary identity and uses its DS planner and messages. The
shared battle interpreter runs all sixteen attack tracks through completion,
including their hit steps. Atel592:0901 provides the encounter body. The other
wide actors in that scene serve the cutscene. Overlay03's enemy knockout at
`02142B60` dispatches animation `7A` before the battle loop at `021317BC`
publishes the result. The DS track header at `MonSeqDat.bin+632F` and its
tracks match the SNES sequence at `0DD13B` byte for byte. The battle host
queues that action when the boss dies and waits for the same battle script
runner before publishing victory. It restores the body to its field pose
for the script after D8.

The DS condition1B selects its block when the number of **present** party
members is below operand+1. Incapacitated roster members remain present.
`tools/nds_ai.py` now reports `party_member_count_below`. Static handler
evidence: `build/re/nds/dream-ai-semantics.txt`, function021391F0.

`src/bonus/dream_progress.c` implements the decoded Shade/Gaspar/bucket stages in
port-owned quest bytes2E80/2E81, outside the permanent Extras collection page.
Failed fights and incorrect source PCs cannot clear a Vortex. Repeated writes
cannot reduce the stage. The DS overworld scripts mirror story byte `1FB`
at `1BB2`. `Event_0000` at `0411` tests bit `01`, `Event_0002` at `0453`
tests bit `04`, and `Event_0006` at `046E` tests bit `40`. The script
branches lead to the map updates and entrance arming for their respective eras.
The shared overworld A-button path now reads the DS entrance records generated
by `tools/dream_routes.py`. It checks the matching era bit in `1FB` and uses
the source field destination and arrival tile. The location label uses the same
lookup. The purple portal map animation is still pending.
Overlay06 at `021234EC` writes `45` when accepting the completed file. The port
restores these bits from the same save's Lavos ending discoveries for older
save records and sets them when completing an ending or starting New Game+.
Native ARM9 reset02029C28 clears80 service
bytes at main-state+2503 and seeds byte0=1, while preserving the preceding
collection records. The port resets service2E00..2E4F and its quest shadow
on New Game+, retaining Ending Log discoveries and leaving the donor save
unchanged. Ending discovery's collection journal cannot carry these quest
clears into a saved checkpoint.

`tools/dream_routes.py` retains raw scripts, actor function PCs, maps, enemy
loads, item-award instructions and conditional destinations for69 scenes:

| Route | Entrance | Shade scene | Possible route scenes | World portal tiles |
|---|---:|---:|---:|---|
| Present |595|646|24|`1E,10`|
| Future |661|647|22|`46,29` through `47,2A`|
| Antiquity |662|645|19|`4B,17` through `4C,18`|

The remaining four scenes are591..594, the Eclipse and ending sequence.
These are possible graph edges; the port must execute the source random-room
selection and conditions. Scene604's nonempty destination0/flag1 exit is
retained as unresolved rather than turned into a warp to scene0.
The generated native program records use16-bit identities and original
file-relative function PCs. `event_vm.c` recognizes genuine DS programs and
uses the separate source instruction-length table, wide text IDs, scene IDs
and verified DS memory-page selectors. Synthetic original test scripts retain
the original decoder. Wide item operations resolve the DS Potion, Mid-Potion,
and three capsules to their original inventory items. Other DS item identities
remain unsupported. Combat rejects other unsupported wide enemy identities
before populating original enemy units.

Overlay04 `021275E4` extends the active dispatch budget by the operand plus
one. `021221C4` consumes one dispatch count after the handler returns.
The port shortens these chains and lets a refuge be entered directly; see
[dimensional-vortex.md](dimensional-vortex.md).

The route entrances use `FC31` so their random-room selection can run within
one visit. The two service-copy commands use the field service page at
`0207458B`, and the roster command reads the party through `0202A834`.

`tools/dream_text.py` converts 3,457 messages with source character-name and
paragraph controls, including Arena dialogue. Another 256 messages retain unsupported dynamic
controls and are not substituted with invented text. Source Atel645's Marle
reward executes through the native scheduler with verified stat caps99/16/99.

`tools/dream_sprite_assets.py` converts89 actor resources, including all cells
for Dream Devourer, scenic Magus and Schala. The native DS88mode8 palette
operation copies the source Atel palette's partial row and preserves the
remaining colors. Scenic Magus and Dream Devourer have dummy NANR files;
field-action mapping and timing must come from the legacy animation services
before their converted graphics are connected to the main renderer.

`tools/dream_room.py` converts the original room592 graphics into native GBA
4bpp tiles and screen maps. This includes the shell in the background layer.
It uses scene-header byte1 to select the eight-bank layout and byte5 for
the palette. Graphics banks are228/229/230/179/180; palette96. The earlier
assumption that byte5 directly selected a graphics file was incorrect.
Static maps are lossless; source actor, scrolling and cutscene animation
services are separate work. The graphics admission cartridge is explicitly
a room test, not a playable boss encounter.

`tools/dream_field_assets.py` converts 69 Vortex/Eclipse fields and Arena scene
667 to native scene, collision, exit and 4bpp graphics records. It preserves all eleven source
palette rows before reserving five composite rows. Initial maps and the
converter's next-metatile door state reject references outside loaded graphics.
Scene630 has two such corners in unused metatiles197/198; these are excluded,
not wrapped into another graphics bank.

Layout bank 6 holds the frames of the animated tiles. The loader (overlay 0,
0210BA10) takes the program number from scene header bytes 10-11, with FFFF
meaning program 63, and finds it through overlay 4's pointers at 0214018C. The
tick (0210BCE8) uses the same counters as FD:E022 ($051D and $05B0), so the event
VM runs these rooms with the original routine. 61 of the 64 programs equal the
SNES ones. Programs 4 and 44 read frames from tiles past the original bank, and
program 0 has a tenth slot; those three are stored in the route assets. The DS
copies a frame when the counter enters it and the SNES one update later, so the
port shows each frame 4 video frames after the DS does.

The palette loader clears colour 0 (ARM9 02035BBC), so the backdrop is black.
Scene header byte 6 selects a palette program (ARM9 0203E984): its offset is in
overlay 4's table at 0213FF30, its records are at ARM9 02057948, and its colours
are in `PaletteAnimeColor.bin`, which holds bank F6 from 7380. Programs 0-89
are the original FD:FA77 ones with DS colours. Program 90 is new and rotates
three rows of the Eclipse arena (592). `tools/dream_routes.py` writes the
colours; the event VM runs the records as it does for original rooms.
Many rooms have palettes of their own; see [room-recolours.md](room-recolours.md).

Per-scene composite adaptation error is retained in
`build/generated/nds/dream-field-assets.json`. The shared world loader and
renderer consume the packed collision, tile-map and tile dictionary records.

The fight's picture is a perspective stage: see
[The Dream Devourer's arena](battle-stage.md#the-dream-devourers-arena).

Its first move, tech 143, is a SNES enemy tech. The DS effect record and animation tracks
equal the original's bytes. Cast on the SNES by a stand-in enemy
(`tools/checks/snes_enemy_tech_lab.py --techs 143`), it shows the same sequence as the port: the
target turns white, two starry triangles turn and meet on the caster, the screen
whitens, and the damage appears.

## Source anchors

Supplied DS ROM SHA256:
`46df8e729e5f0d67ad382ff208d803efd88154a16b39e820d318bb1a1e7549d5`.
Generated manifests retain each NitroFS asset's original hash and ROM offset.

| Source writer | Meaning |
|---|---|
| Atel645@035B, `45 00 22` | Antiquity Shade clear, service22bit0 |
| Atel646@0333, `45 02 22` | Present Shade clear, service22bit2 |
| Atel647@0328, `45 01 22` | Future Shade clear, service22bit1 |
|645@0363 /646@033B /647@0330, `3A 01 0A` | All three clears, stage1 |
| Atel283@1429, `3A 02 0A` | Gaspar warning complete, stage2 |
| Atel591@027F /02DE | Eclipse stages3 /4 |
| Atel594@007A, `3A CD 42` | Genuine final ending13 handoff |

The bucket tests service0A>=2 after Gaspar's warning. Atel592's loss branch
ends withFF07 at0365 and must never register ending13. Its success branch
transitions to593 at0472;593 transitions to594 at005A. Ending registration
must follow the genuine final handoff after this sequence, not the boss HP
reaching zero, visiting the room or opening the Ending Log. Overlay06 consumer
02124B38 passes service42&3F to02122AC4; CD&3F is13. The native interpreter
now registers and journals ending13 at this source handoff, gated by completed
file and all prerequisite stages. It does not award discovery at the loss
continuation. This hook is tested directly; full route traversal is pending.
The ending-save path at `02123540` calls the inventory service with weapon
`0060`, one copy, for ending 13. Packed item `0060` is Dreamseeker. The native
inventory representation and ending-save UI still need that reward path.

The original End of Time is scene 464, running script 283. Its object 28 is
Gaspar and object 9 is the bucket. Both use their regular A-button interaction
boxes. After the portal flags and three clears are present, Gaspar runs the
DS warning from Atel283:`13AE` through the stage write at `1429`. The next
bucket interaction uses the DS three-option message from bank 16. The Day of
Lavos resumes the original bucket continuation at `07A0`. Time's Eclipse
uses the DS entrance flag, destination and tunnel service at `0D18`,
`0D23` and `0D33`. The tunnel starts from the original standing position,
with the extended DS party movement immediately before the tunnel omitted.

Native DS attack getters021103E8 and021103FC select20-byte controls and
12-byte effect headers in overlay00, loaded at020FD800. Source offsets are
19EB0 and19238. Consumer021280C0 reads16-bit effect indices at control+6
and extra-effect indices at+12. Target records start19024; extra-effect
triples are in ARM9 at60324. All16 effect/control projections are compared
to the shared original records independently in `tools/checks/test_dream_content.py`.
Overlay03 at `0213174C` loads `PS_BIN/BattleAnimeDate/MonSeqDat.bin`. All 16
Dream Devourer techs have matching track masks and complete pointer lists at
the corresponding DS offsets after subtracting `6E0C` from the SNES addresses.
The extractor records those offsets and track pointers in `dream-content.json`.
It also checks every command through the track terminators and follows each
called CE subroutine into `PS_BIN/YANBIN6.BIN`. All 1,953 command bytes in
the 87 distinct tracks and subroutines match. The port reuses the shared
interpreter and cartridge bytecode.
Ghidra output is retained in `build/re/nds/dream-tech-getters.txt` and
`dream-tech-consumers.txt`; this is supplemental generated pseudocode, not
misrepresented as retained REA Evidence.

Native graphics loader020358A4 and layout getter0213EDB4 are retained in
`build/re/nds/dream-bg-banks.txt` and `dream-bg-layout.txt`.

The field pose banks are separate from Nitro NANR. Overlay04 at `02128588`
loads the action bank from each enemy record. The ARM9 getters `02044DE0`
and `02044DF0` supply offsets into `SlotAddress.bin` and
`IntervalAddress.bin`. The overlay uses `0213E2A0` for dwell values and
`0213E5B8` for facing-specific slots. `0213E6B0` passes the selected slot to
`02042194`, and the target `02048A58` indexes the NCER cell bank. The sprite
manifest records these legacy rows with the original file hashes. Scene
592 object 15's `AB 12` at `099B` looks up Magus's bank 6. Its two intervals
are 25 and 35, and the two cell IDs depend on the facing. Wide actors share the
existing renderer's tile and mask dictionaries. The original battle camera
positions the Eclipse view four pixels lower on screen. Schala's independent
cell sits ten additional pixels lower during the fight. Field coordinates and
the combat arena origin are untouched.

## Verification

`python tools/build.py --dream-tests` builds the test cartridges and
`tools/checks/unit_cartridges.py` runs them. They comprise independent component/graphics cartridges,
runs the component cartridge on emulated ARM7TDMI, and compares76,800 actual
GBA PPU pixels across two camera positions against the DS room decoder.
The component cartridge passes 73,797 assertions. A separate all-field
admission cartridge checks 5,376,000 actual GBA PPU pixels across all 70 scenes
at two camera positions against the source-bound converter. This establishes
native packing, scrolling, priority and blending, not an independent DS runtime
comparison. Five source/graphics Python tests pass.
Reports: `build/dream-tests-test-report.json` and
`build/dream-room-gba-verification.json`,
`build/dream-fields-gba-verification.json`.

The static graphics cartridge in `build/tests/dream-fields-proof.gba` uses
R/L to change room and Down/Up to select the far/near camera position.

The candidate uses 27,209,668 cartridge bytes, 249,232 EWRAM bytes and
30,688 IWRAM bytes. The Arena map adds 9,504 raw tile bytes, which add
1,014 bytes to the shared DS tile dictionary and indexes. Its map and
collision packets add 2,072 bytes, and its entry groups add 3,112 bytes.
`tools/checks/test_scene_map_packing.py` verifies restoration of the source arrays.
The candidate's ARM suite passes 454,998 assertions. The controller replay
passes 651 checks and all 104 captured frames match the pre-change ROM
pixel for pixel. The comparison is recorded in
`build/vortex-arena-checkpoint-frame-comparison.json`.

The normal-entry build uses 26,929,156 cartridge bytes, 249,232 EWRAM bytes and 30,688 IWRAM bytes.
Prepared overworld saves verify walking to each of the three portals and
pressing A to enter. Clearing the corresponding era bit leaves the party on
the overworld. The ARM suite passes 455,010 assertions. The checkpoint replay
passes 651 checks and matches all 104 baseline frames pixel for pixel. See
`build/vortex-normal-controller-report.json` and
`build/vortex-normal-frame-comparison.json`.

The battle build's checkpoint replay passed 651 checks and all 104 baseline captures
matched pixel for pixel. The ARM suite passed 455,059 assertions, including
opening the encounter through its AI and dispatching each source attack
through completion. A prepared Continue file in scene 592 stopped at
object 15's `AB 12` before the battle. See
`build/dream-battle-frame-comparison.json`,
`build/core-tests-test-report.json`, and
`build/dream-battle-scene-replay.json`.

The full Eclipse replay starts from a prepared completed End of Time file
after Gaspar's warning. It selects the bucket destination, walks to the portal
in scene 591 and confirms the fight. The scene 592 cutscene runs through the
32,000 HP encounter. The controlled victory replay uses a one-HP boss and an
immediately ready Crono for the final strike. Scenes 593 and 594 finish the
story and commit ending 13 to that file's collection journal. A cold title
boot opens Dream's Epilogue from the journal. The ordinary loss replay
returns to the title with the entry locked. The ARM tests exercise the final
writer with no portal flags, a missing Vortex clear, an incomplete Eclipse
stage, and a loss. Logs are `build/eclipse-full-victory-from-bucket.log` and
`build/eclipse-full-loss-from-bucket.log`.

The full-health knockout replay starts with a prepared completed file with
all three Vortex clears and Gaspar's warning. It selects the bucket and
confirms the encounter from the field. A level 99 Crono, Lucca and Ayla
fight from the boss's initial 32,000 HP, using magic in the first phase and
physical techniques after the defense change. Battle commands are submitted
through the emulator debug mailbox. The replay leaves HP and combat
statistics under the game's control. The knockout script ran for 300 battle
updates before victory. Scenes 593 and 594 then committed ending 13. A
cold boot showed Dream's Epilogue locked on the starting save and available
on the earned save. A loss returned to the title and left the entry locked.
The standard playable build passed all 651 checkpoint checks. The ARM test
cartridge passed 455,086 assertions in both mGBA Qt and mGBA libretro. See
`build/eclipse-retail-full-health.log`, `build/eclipse-retail-ending-log.log`,
`build/eclipse-retail-loss.log` and `build/eclipse-official-checkpoint.log`.

The shared sprite pool admits 47 wide sprites. Their native tiles add 697,088
bytes before pooling. The common dictionary and indexes grow by 221,676
bytes, and its opacity pool grows by 216,064 bytes. The renderer's sprite
lookup uses an additional 1,024 EWRAM bytes. The isolated Eclipse framing
build uses 27,345,756 cartridge bytes, 250,288 EWRAM bytes and 30,656 IWRAM
bytes. The native pixel test reconstructs every wide sprite cell and checks
its source pixel hash after repacking.
The prepared scene 592 load profile reports 255,485 cycles for the prior
battle candidate and 263,077 for the Eclipse access candidate. Those
measurements include intervening field interpreter and ambient changes.
The renderer lookup is populated at boot. Scene entry streams from the
existing tile dictionary on demand, with no new asset decompression.
Both matched renderer builds passed 651 checkpoint checks. All 104
matched screenshots are pixel-identical. See
`build/eclipse-matched-frame-comparison.json`.
The main cartridge also passed all 651 checkpoint checks and both ending
replays. The isolated ARM cartridge passed 455,080 assertions. The main
source tree's ARM run reported a failure at the overworld property
assertion in `tests/test_world.c:1512`.

Prepared files load through ordinary Continue in all three entrance scenes
and both Eclipse approach scenes. The `g_scene_load_profile` totals are
254,306, 254,049 and 259,236 cycles for the entrance scenes and 318,251 and
254,836 cycles for scenes 591 and 592. The established Gato checkpoint took
82,026 cycles compared with 81,532 before the additional scheduler and
service handlers. The dispatch budget applies during normal field work and
the entry hooks need the additional interpreter dispatch. File 667 returns
to the title because the Arena entry services remain unsupported. See
`build/bonus-scene-load-candidate-report.json` for the load profile and ROM hash.

## Remaining playable integration

1. Execute every branch of the 69 source programs. The three routes run from
   portal to Shade and out; optional branches were not all taken.
2. Finish the portal visuals.
3. Implement the Dreamseeker reward.
4. Verify fresh/completed/New Game+ files and actual controller traversal in
   an isolated main build. Preserve the dedicated scene172 Magus redesign.
