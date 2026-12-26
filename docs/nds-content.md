# DS content extraction

The supplied USA DS ROM has been extracted for the extra dungeons, enemies,
bosses, Bestiary and Item Encyclopedia. The result is a reproducible data
pipeline that the runtime catalogs are built from.

The follow-up [script, AI and collection-flag decoding report](nds-decoding.md)
records the expanded scene graph, decoded instructions, discovery bits and
save-payload layout, with explicit remaining unknowns.

The [dialogue conversion report](ds-dialogue.md) records the recovered
centering and four-choice formatting controls. The compiled scene banks now
contain 3,625 converted messages and 88 rejected messages; in-game dialogue
branch verification remains open.

Run from the project root:

```powershell
python tools/extract_nds_assets.py
python tools/checks/test_nds_assets.py
python -m unittest discover -s tools -p 'test_nds*.py'
```

The extractor uses Python's standard library, verifies the input identity,
reads the cartridge without modifying it, and writes game data under ignored
`build/`. The input `.nds` is also ignored. Structural metadata lives in
`data/nds-tables.json`.

## Extracted outputs

| Local output under `build/generated/nds/` | Contents |
| --- | --- |
| `manifest.json`, `filesystem.json` | ROM identity and all 10,381 named NitroFS files, with file IDs, source offsets, sizes and SHA256s |
| `nitrofs/` | Every named filesystem payload, including maps, events, graphics, AI and menu art |
| `messages/` | 69 English message tables, 15,318 source rows; each row retains its pointer index, source byte range and raw hex |
| `dungeons.json` | 40 bonus-area location labels, DS quest milestone labels, 137 expanded map assets, 157 expanded event scripts and 40 added-enemy AI files |
| `enemies.json` | 333 stat/reward slots, with 24-byte stats and 10-byte rewards |
| `ds-enemies.json` | The 40 added enemy/boss records, including separate forms |
| `bestiary.json` | 158 ordinary and 88 boss display records, connected to primary battle IDs, locale text and tech/counter text |
| `items.json` | 347 name/description/detail/subtitle slots |
| `item-guide.json` | The separate 257-row treasure/item-label catalog and 337-row acquisition catalog |
| `guide-ui.json` | Bestiary, Extras, menu, start and system UI text |
| `scene-decoding.json`, `maps/` | 669 scene bindings, 1,020 exits and all 137 expanded tile/property maps |
| `event-decoding.json`, `dungeon-events.json` | 157 expanded scripts with all 98,006 body bytes structurally decoded, source offsets, selected operands, dialogue candidates and native service exits |
| `ai-decoding.json` | All 333 AI slots; 329 structural programs including Deathcreeper's native entry profile, and four empty slots |
| `discovery-flags.json` | Item/enemy discovery bit locations, form aliases, registration triggers and serialized payload offsets |
| `item-guide-decoding.json` | Packed item IDs and the correct acquisition-text index mapping |
| `ending-tracker.json` | Thirteen endings, including Dream's Epilogue, with conditions, notes and completion-bit locations |

Counts describe records, including empty/dummy/noncombat slots; they are not
counts of distinct playable entities. Bestiary text has 260 slots, of which
246 correspond to the recovered ordinary/boss display records. Numeric
identities for scenes, map assets, event scripts, combat enemies, Bestiary
entries and packed inventory items are separate domains.

The compressed ARM9, all 19 ARM9 overlays, their decoded images and provenance
are in `build/re/nds/`. The decoded ARM9 is 416,024 bytes. Offsets into decoded
images are **not direct ROM offsets**: their provenance points back to the
compressed source range and records both hashes.

## Bonus dungeons and quests

The ROM names Lost Sanctum in Prehistory and the Middle Ages, Dimensional
Vortex in Antiquity, the Present and the Future, and Time's Eclipse. Its
bonus-area labels also include Arena of the Ages.

Lost Sanctum labels cover Millennia Wood, Great Southern Swamp, Southern
Glade, Winding Passage, Lightless Cave, Primeval Fortress, Mount Emerald,
Great Bridge and Tower of the Ancients. The expanded labels also include
Planar Interstice, Strath, Hallowed Falls, Ancient Keep, Curious Village,
Nameless Cave, Frozen Cliffs, Volcano, Temporal Research Lab, Twilight Grotto,
Abyss and three dreamscape locations.

`debug_evt.msg` rows 900–946 label the Lost Sanctum quest chain: Golden Sand,
Golden Hammer, the Prismastones/Saintstone, Reptmark, Waystone, the fortress,
bridge materials/lunch and tower. Rows 947–966 label the three Vortices,
Dalton, the Shades and other bonus locations; row 967 labels Time's Eclipse.
These are shipped debug milestone labels, not proof of the corresponding
unlock conditions. All four `exms` dialogue tables are preserved separately.

The dataset preserves all expanded Atel script headers, including each
actor's sixteen function pointers. A native DS opcode profile now identifies
all 98,006 body bytes. The five special-service sections now have reviewed
two-byte service extents and explicit nonlocal exit metadata.
The expanded scene table supplies actual map/script bindings. All 137
expanded MapTable payloads decode with exact source-byte consumption.

## Added enemies and bosses

The original 256 combat slots align with the SNES stat layout, extended to
24-byte records. Every original 23-byte stat record is identical except the
three reused slots 252–254, now the Shades. XP/gold/TP likewise differ only
in those three original slots. Slots 260–296 add 37 further records.

The 27 ordinary records include Exile, Slate Imp, Pink Imp, Wonder Rock,
Deathcreeper, Jackpot, Ogan Chieftain, two Ogan Youth variants, Kingfrog,
Dire Rat, Black Bat, Chrysosaur, Pterranyx, Twin Snake, Hercules Beetle,
Jadewing, Deathguard, Bone Knight, Soul Stalker, Chaos Mage, Snowbeast,
Red Ghaj, Fireball, Prototype, Searcher and Iron Maiden.

| Battle ID | Boss/form | Source HP | Bestiary locale |
| --- | --- | ---: | --- |
| 287 | Goldhammer | 5,800 | Lost Sanctum |
| 288 | Nu Guardian | 6,100 | Lost Sanctum |
| 289 | Nu Master | 8,800 | Lost Sanctum |
| 290 | Archaeofang (Elder) | 8,000 | Lost Sanctum |
| 291 | Archaeofang (Younger) | 7,500 | Lost Sanctum |
| 292 | Master-at-Arms | 14,500 | Lost Sanctum |
| 293 | Bladesman | 9,000 | Lost Sanctum |
| 294 | Once-King Dalton | 26,000 | Dimensional Vortex |
| 252 | Steel Shade | 20,000 | Dimensional Vortex |
| 253 | Alabaster Shade | 16,000 | Dimensional Vortex |
| 254 | Crimson Shade | 12,000 | Dimensional Vortex |
| 295 | Eggsterminator | 10,000 | Dimensional Vortex |
| 296 | Dream Devourer | 32,000 | Beyond Time's Eclipse |

The JSON also includes level, attack/defense, magic defense, speed, other
base stats, raw status/element coefficients, XP, gold, TP and packed drop/Charm
identities. It retains complete source record hex. The Bestiary's technique
and counter descriptions are extracted text; raw `MonAct` programs are also
preserved. All 40 added programs now have structural coverage. Deathcreeper's
unusual entry is resolved through the native two-condition dispatch and
delimiter scan; its shared bytes are retained without removing the prefix.

## Bestiary and Item Encyclopedia

The DS source places these entries under **Extras**, with the labels
"Bestiary" and "Item Encyclopedia". Putting shortcuts in this port's Settings
would be a new navigation choice, not an observed DS Settings behavior.

The Bestiary UI text supplies HP, Defense, Magic Defense, EXP, TP, gold,
Treasure, Charm, Elements, Weak/Absorbs/Immune, Locales, Techs, Attributes,
Discovered percentage, Toggle form and Toggle type. The split display tables
recover the primary battle IDs even when the display name differs (for
example, the three Dragon Tank parts and two Archaeofangs).

The Item Encyclopedia text supplies Consumables, Weapons, Helms, Armor,
Accessories and Key Items, plus Effects, Attack, Defense, Usable by,
Purchase and Sell. Item descriptions and acquisition notes include the new
equipment and Lost Sanctum quest objects. `ex_item` also contains treasure
bundle and reward labels, so its index must not be treated as an item ID.
The acquisition catalog has a different tail from the name catalog. Native
category-base tables now supply the correct join: key-item acquisition
indices are ten lower than their name indices. Packed inventory IDs,
Bestiary/item discovery bit locations and save-payload copies are decoded in
the follow-up report.

## Arena prizes and battle art

The Arena's seven DS equipment rewards go into the ordinary inventory. The
equipment menu uses the ARM9 masks at `020403EC` and shows the DS item
descriptions. The save format continues to store a byte per item and equipment
slot. On load, the old Arena prize counters transfer to the bag up to each
stack's capacity. A title Arena save merges prize and equipment changes into
the selected file's existing story record.

| Item | Who can equip it | Effect |
| --- | --- | --- |
| Angel's Tiara | Marle, Lucca, Ayla | 36 defense, Auto-Haste and status ailment immunity |
| Nu Arcana | All seven characters | Eligible attacks can leave an enemy at 1 HP |
| Uranian Mirror | Crono | 25% chance to counter a non-Light hit |
| Pontic Mirror | Marle, Frog | 25% chance to counter a non-Water hit |
| Promethean Mirror | Lucca | 25% chance to counter a non-Fire hit |
| Hadean Mirror | Magus | 25% chance to counter a non-Shadow hit |
| Aresian Mirror | Robo, Ayla | 25% chance to counter a non-physical hit |

The equipment tables use the ARM9 getters at `02040314` and `02040328`. The
Nu Arcana branch starts at `02129740` in overlay 03 and checks its roll at
`021297A4`. Enemy record byte 21 supplies its target guard through overlay
00's `02112AF0`. Mirror reactions in the GBA battle host execute the wearer's
ordinary attack without consuming a charged turn.

`tools/dream_routes.py` calls the Arena asset generator during the existing
build step. The match screen uses the original DS bridge tile map and palette
in a centered 240 × 128 crop. Overlay 13's `0213CE20` selects the Arena-specific
character bank and palette for each species. The generator applies each NCER
cell's VRAM transfer offset and NANR cell translation, then packs the opaque
bounds in 4bpp. The renderer reads those cells directly and redraws the bitmap
when the visible cell or match display changes. Either shoulder button
toggles the bottom item window over the battler panels during an active match.
B closes it. A queues the selected supply, marking its row in the same gold
as an active battle combo tab until the supply executes. The highlight follows
the pending or committed command on wireless clients. The item list uses the
proportional battle font in a 240 × 40 window at y 104. Its 240 × 16 description
strip at y 144 always shows the hovered item's DS description. The two windows
reuse the shared dialogue gradient and row strips. The normal battle triangle
marks the highlighted row. The Equipment footer centers descriptions in the
proportional window font. All seven DS descriptions fit within 197 pixels.

The two battler panels use the regular battle texture, palette, proportional
font and turn gauge. Each 120 × 32 panel shows the monster name, player slot,
and current and maximum HP. The panels fill the bottom band from y 128 to 159.
Names and HP lines are centered in the existing 5-by-8 port font. The text
and centered 104-pixel ATB bars sit one pixel below their earlier positions.
Fill width follows charge divided by charge limit, preserving turn timing.
Combat messages appear one at a time in a floating top box, using the same
box and font drawing routine as the regular battle victory rewards. An action
shows its move, then any critical-hit announcement, then damage or healing.
The 4bpp battle canvas is reused during
Arena matches and blitted into the existing menu bitmap. A 300-frame solo
sample measured a median render cost of 79,461 cycles and a peak of 889,929
cycles. The preceding Arena display measured 79,430 and 1,236,324 cycles.

The packed art round-trips all 30,720 bridge pixels to their original BGR555
values and all 486 selected animation entries to their original palette
indices, placement and duration.

The linked bridge and sprite data occupy 177,672 bytes. The compact item windows add 3,120 source bytes in row strips and
indices. All existing window strips, palettes and row layouts match the
preceding asset generation. The window data is read directly during drawing.
All 663 checkpoint replay checks passed and all 106 captures matched the
preceding build. The gold row remained selected after moving the cursor and
turned grey after the last reserved unit executed, while the description strip matched the
hovered item's original display. The ARM regression cartridge passed 460,628
assertions.
A full solo match and a two-instance gpSP wireless match both reached
the prize settlement screen. The ARM unit cartridge tested all seven saved
slots, haste and ailment immunity, Arcana HP reduction, and Mirror counters.

## REA evidence and source identity

ROM: 134,217,728 bytes; title `CHRONO_T`; game code `YQUE`.

```
ROM SHA256:          46df8e729e5f0d67ad382ff208d803efd88154a16b39e820d318bb1a1e7549d5
Decoded ARM9 SHA256: 4c5b89f97ef65ff14f0da9b3b27412857f875e8b2f9bd4b29233ce2379dddfb5
```

The REA container loader rejected `.nds`. Its Windows Ghidra adapter also
rejected raw ARM. The supported REA Rizin backend successfully inspected the
extracted ARM code instead; no provider installation or configuration change
was needed. This is static inspection, without running the DS game.

| REA observation | Evidence ID |
| --- | --- |
| Original ARM9 startup at `0x02000800` | `ev_17de9c0db0ec7461539d9f35b5802f8f05d048037765ddae02d04f325acb836c` |
| Stat/reward accessor bases and strides | `ev_acfd9594467522380282160f0db6d63210d84a491df15de36f133a480699dd79` |
| Bestiary copies twelve stat halfwords and five reward halfwords | `ev_7442d1d894212f144f2fba88574f27a0baf6ac6166265d1461beb0cf761fe508` |

The accessor at `0x02044DB8` computes `0x02062868 + enemy_id * 24`;
`0x02044DCC` computes `0x02061B64 + enemy_id * 10`. Complete REA records are
exported to `build/re/nds/rea-evidence.json`. NitroFS parsing, font/text
decoding, compression decoding and table extraction are observations from
the local Python tools, not REA decompilation claims.

The backward-LZ format was checked against the primary
[ndspy format implementation/documentation](https://github.com/RoadrunnerWMC/ndspy/blob/master/ndspy/codeCompression.py).
The project decoder is independent and rejects malformed bounds rather than
guessing missing bytes.

## Coverage and remaining integration work

| Question | Status |
| --- | --- |
| Preserve dungeon maps, graphics, event programs and added AI | Extracted, hashed, source-bound |
| Read bonus-area names, dialogue and quest milestone labels | Decoded; unknown controls retained byte-for-byte |
| Recover added enemy/boss base stats and reward records | Decoded; record sizes corroborated by REA |
| Recover Bestiary primary ID ordering, locale and tech text | Decoded; opaque UI words retained |
| Recover Item Encyclopedia UI, descriptions and acquisition text | Decoded as separate source catalogs |
| Decode map layout/exits and scene bindings | 137 expanded layouts and all 669 scene/1,020 exit records decoded |
| Decode DS AI/event opcodes and verify unlock conditions | Native extents and selected operands decoded; full quest execution remains unverified |
| Trace alternate forms and discovery/completion save flags | Discovery bits, registration aliases and serialized copies decoded; some UI/runtime attribution remains open |
| Map packed inventory IDs and acquisition-guide text | 347 slots mapped using separate source category bases |
| Decode all item prices/stat records and screen ordering | Further work |
| Add content and guide screens to the GBA game | Arena equipment and match art are integrated |

Before runtime integration, enemy/item identity types need a deliberate
mapping or widening: many current port structures use `uint8_t` while DS enemy
IDs already exceed 255 and loot identities are category-packed halfwords.
The SNES-based Settings "Tech/Item Info" option is a description toggle,
distinct from either DS encyclopedia.

Validation checks every extracted named file against the source, every English
message pointer and size, all decoded program identities/overlay lengths,
expanded script function bounds, representative enemy/boss records and the
split Bestiary bindings. This does not establish DS runtime execution or GBA
playability.
