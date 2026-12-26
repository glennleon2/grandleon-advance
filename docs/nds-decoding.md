# DS script, AI, guide and Ending Log decoding

The follow-up pass decodes the expanded dungeon scene bindings, all event
instruction boundaries, enemy AI structure, Bestiary/item discovery storage,
and the thirteen-entry DS Ending Log, including **Dream's Epilogue**.
The playable GBA cartridge remains unchanged.

The source remains the verified USA cartridge described in
[the extraction report](nds-content.md). All game data stays under ignored
`build/generated/nds/`; native observations and analysis artifacts stay under
`build/re/nds/`.

## Reproduce

```powershell
# Complete extraction and all decoding stages, starting from the local ROM:
python tools/extract_nds_assets.py

# Repeat only decoding, using the already extracted payloads/program images:
python tools/decode_nds_content.py

# Source identity, grammar, byte coverage, mappings and boundary checks:
python -m unittest discover -s tools -p 'test_nds*.py'
```

Python's standard library is sufficient to reproduce the datasets. Native
analysis was used to recover the formats; running Ghidra or REA is not
required for subsequent extraction.

## Outputs

| File under `build/generated/nds/` | Contents |
| --- | --- |
| `decoding-summary.json` | Counts, coverage and remaining limitations |
| `scene-decoding.json` | 669 scene records, actual map/script IDs, all 1,020 exit records |
| `maps/map_NNNN.json` | Exact tile layers and three decoded property planes for 137 expanded maps |
| `event-decoding.json` | 157 expanded Atel scripts, native handler bindings, instruction offsets, operands, branch targets and dialogue candidates |
| `dungeon-events.json` | Selected branch/flag/item/enemy/battle/transition operations joined to scene IDs |
| `ai-decoding.json` | 333 AI slots, with a separate forty-record DS addition catalog |
| `discovery-flags.json` | Item/enemy/ending bit layouts, source aliases, registration calls and save-payload copies |
| `item-guide-decoding.json` | All 347 item slots mapped between packed IDs, names, acquisition notes and discovery bits |
| `ending-tracker.json` | Thirteen Ending Log entries, Timing/Notes, completion bits and source menu art |

The existing `items.json`, `enemies.json` and `bestiary.json` also include the
recovered discovery/mapping information. Counts of source slots are distinct
from counts of obtainable or unique entities.

## Dungeon scenes and event programs

The ARM9 accessor at `0x0204BA88` selects a twenty-byte record from
`0x02059E04`; the next accessor reports 669 scenes. The map asset is the
halfword at record `+8`, and the event script is the halfword at `+12`.
These bindings expose real aliases: scene 514 uses map/script 513, rather
than a nonexistent same-numbered map.

All 157 expanded scenes have corresponding map and script payloads. Their
exit records contain 206 transitions. The complete scene table has 1,020
eight-byte exits, with source tile, horizontal/vertical extent, transition
flags, destination word and destination tile preserved.

The native field loader `0x0212FCAC` establishes the MapTable layout: a
six-byte header, dimensioned raw tile layers, then run-length encoded triples
for three property planes. A repeated triple uses bit 7 of its first byte;
a zero repeat byte means 256 tiles. All 137 expanded payloads consume exactly
their source length. Full collision/priority labels and transition flag
interpretation remain separate from this byte/layout decoding. Three special
original-map layouts are outside this strict expanded-map decoder.

Header byte 4 designates the screens: the low nibble is the main screen and
the high nibble the sub screen, each with BG1-3 in bits 0-2 and the sprites in
bit 3. Byte 5 is the colour math (CGADSUB). Fifteen rooms, among them the
three Vortex mouths (595, 661, 662) and their refuges, show only BG3's fog on
the main screen and keep the party on the sub screen. The fog is therefore
added to the sprites as it is to the room, and `screen_layers` in
`tools/dream_field_assets.py` passes the sprite bit on to the GBA blend.

The event interpreter has a mixed ARM/Thumb dispatch table at field-overlay
offset `0x1D750` (`0x0213EE30`). Its cursor globals are `0x0207B448` and
`0x0207B44C`. The DS profile is recovered from native handlers and their
helpers; SNES command widths are not substituted.

Examples of material differences include four-byte address-byte commands
`48/49/4A`, a two-byte `B8` message-bank command, halfword message IDs,
four-byte enemy loading with a halfword enemy ID, and six-byte scene
transition commands. Palette and special-service forms use their reviewed
selector-specific extents. Commands that suspend can revisit the same cursor;
their byte extent is not a claim that they advance every frame.

The pass identifies **44,658 instructions covering all 98,006 script body
bytes**. The five previously opaque sections contribute 122 instructions
and 304 bytes. Every decoded branch target lands on an instruction boundary
or script end. This is complete structural coverage of the 157 expanded
scripts, with some operation meanings still opaque.

| Script | Former opaque file range, end exclusive | Service |
| --- | --- | --- |
| 591 | 1664–1670 | `FF83`: field transition variant 3, mode 6 |
| 591 | 1919–1925 | `FF83`: field transition variant 3, mode 6 |
| 592 | 869–1145 | `FF07`: special-event selector 7, mode 2 |
| 667 | 2731–2739 | `FF82`: field transition variant 2, mode 5 |
| 667 | 2977–2985 | `FF82`: field transition variant 2, mode 5 |

The key distinction is physical instruction extent versus native handoff.
The `FF` handler at `0x0212F8D4` reads one selector byte for selectors below
`90`, writes next cursor `old + 1`, and transfers service state. The exit
classifier at `0x02122B7C` then returns 3, stopping the dispatch loop before
that cursor can be interpreted as an ordinary next opcode. The decoder
records both bytes and attaches these exit facts; it does not simulate a
return into the following instructions.

`FF82/83` reach `0x0212FC34`, which writes variant + 3 to mode global
`0x020708EC`. Their callback table binds variants 2/3 to `0x0204FBE8` and
`0x0204FD08`. `FF07` reaches `0x020FD854`, stores selector 7 at the object
owned by `0x0207B520`, offset `0x384`, and selects mode 2. The main mode
dispatcher loads overlay 11 and `PS_BIN/SpecialEvent.bin` on that path.
Selector 7 is a service identity, not an inferred Ending Log index.
`event-decoding.json` exposes all five in `special_handoffs`, and the
scene-joined `dungeon-events.json` now includes special operations.

Expanded rooms also use these DS-only commands:

| Opcode | Native handler | Meaning |
| --- | --- | --- |
| `93` | `0x021271DC` | Original `94` (follow an object) with the object read from a local |
| `9B` | `0x02127240` | Original `E7` (scroll the view) with the tile read from two locals, one row lower |
| `A2` | `0x0219BE70` (overlay 16) | Copies a rectangle of the lower screen's map |
| `BF` | overlay 4 | Abandons the running function of the named object |

BG3 chip tables number four-colour sub-palettes in the tile word's palette
field, as the SNES tile words do, although the tiles are stored at 4bpp. Bank
135 is the one BG3 bank with true 4bpp inks. ARM9 `0x0203EEDC` expands
sub-palettes 5–7 into rows 11–13 after every palette change.

`B8` maps through the ARM9 path catalog at offset `0x563F4`, with a bias of
27. Banks 26–29 select `exms0`–`exms3`. Message references retain every source
bank candidate; the decoder does not pretend to simulate branch dominance.

Native field-service tracing also connects event rewards to inventory
registration. `CA` adds a packed item, `CB` removes one, `CC` tests money,
and `CD/CE` add/remove money. The add path reaches `0x0202C278`, which converts
the packed identity and marks discovery when it creates a new inventory stack.
That avoids treating a widened gold amount as an item ID.

Concrete source enemy-load references include Goldhammer in script 589,
Archaeofang in 555, Master-at-Arms in 575, Once-King Dalton in 624, the three
Shades in 645–647, and Dream Devourer in 592. These are static load operations,
not evidence that a complete gameplay route has executed.

## Enemy AI

The shipped action-length table is at battle-overlay offset `0x6F698`
(`0x02190D78`). Dispatch covers 41 condition opcodes and 23 action opcodes.
Ordinary conditions use four-byte records. `FE` separates condition/action blocks;
`FF` ends each of two sections. Section roles are labeled turn/reaction
candidates from the corresponding interpreter shape.

The decoder covers all 329 nonempty programs across the 333 numeric slots:
328 ordinary layouts and Deathcreeper's verified native entry layout.
Four statue slots are empty. All forty added DS records have structural
coverage; selected behavior and unresolved operands remain labeled separately.

Recovered operands include halfword tech and announcement IDs, target selector
bytes, four-way random choices with the source's 25/50/75 thresholds, and
stat writes/adjustments. For example, Master-at-Arms contains tech `0x109`
with announcement `0x11F` (the matching text row names Holy Light). Truncating
either to an eight-bit SNES ID would select the wrong data.

Stat-adjustment operations use signed-magnitude changes with floor 0/cap 255;
their offsets address a DS 128-byte battle block, not the 24-byte base-stat
record. Target selectors, several condition meanings and the state-refresh
action remain partly understood. These limits are attached to the decoded
records instead of silently assigning meanings.

Deathcreeper's `MonAct_264.bin` begins with `FE 00 00 00 00 FE`. The native
normal planner starts at byte zero. Its first dispatch uses index `0x7E`
and reaches the default path without a condition handler. Because byte 4
is not `FE`, the planner also dispatches the second condition at byte 4:
opcode `00` commits the action group. Its scan increments the cursor from
4 to 5 before reading, finds `FE` at 5, and stores action pointer 6. The
first action is therefore tech `0x5A` at byte 6 without removing the prefix.

The second condition reads only its opcode. Its nominal four-byte slot at
4 overlaps delimiter byte 5 and action bytes 6/7. The output records that
overlap and retains each source byte once. This native entry profile requires
the exact shipped payload SHA-256; it does not relax parsing for arbitrary
leading-`FE` programs. The proof is static native control/data flow, without
a DS runtime replay. Details and REA references are in
[`nds-ai-prefix.md`](nds-ai-prefix.md).

## Discovery and persistence

All offsets below are relative to the owning state object or the serialized
slot payload. They are **not absolute offsets in a `.sav` file**.

| Collection | State offset | Serialized payload offset | Storage | Index |
| --- | --- | --- | ---: | --- |
| Item Encyclopedia | `0x24A4` | `0x20CA` | 44 bytes | Linear item/name index |
| Ending Log | `0x24D0` | `0x20F6` | 2 bytes | Zero-based ending index |
| Bestiary | `0x24D3` | `0x20F9` | 48 bytes | Battle enemy ID |

Each uses byte `index >> 3` and mask `1 << (index & 7)`; getters return
booleans. The separate byte at state `0x24D2` has other flags and is not
absorbed into the Ending Log bitset.

The Bestiary getter is `0x0202E4F8`; registration goes through wrapper
`0x0202E048`. The wrapper groups multipart/form aliases. Dragon Tank parts
register together, and higher Spekkio forms register lower forms. All forty
DS additions register their own battle-ID bit. The alias decoder follows
both actual ARM branch tables and rejects unexpected instructions; it does
not rely on Ghidra's incomplete recovered switch.

Bestiary registration is observed in battle roster preparation and AI opcode
`07` form changes. The exact outer encounter stage is not established as
victory-only. Item registration occurs in new-stack insertion paths and
specific character-availability/equipment paths.

The 125-byte collection block at state `0x2486` is copied fieldwise by
`0x0202CF40` to/from serialized payload `0x20AC`. Pack/unpack routines are
`0x0202CCA0` and `0x0202D7A0`. Fresh reset `0x020298D0` clears it; observed
startup mode 2 calls `0x02029C28` and preserves it. Attribution of that mode
to a particular menu label, physical save framing and any cross-save
aggregation remain unverified.

## Item-guide identity mapping

Packed IDs use a category in the high nibble and a local index in the low
twelve bits. The source converter at `0x02040204` uses these category bases:

| Category | Name/discovery base | Source slots | Acquisition-note base |
| --- | ---: | ---: | ---: |
| Weapons | 0 | 111 | 0 |
| Armor | 111 | 50 | 111 |
| Helms | 161 | 39 | 161 |
| Accessories | 200 | 59 | 200 |
| Consumables | 259 | 43 | 259 |
| Key items | 302 | 45 | 292 |

The distinct acquisition bases come from the Extras overlay and its native
consumer, rather than an ordinal join. Rusted Blade's name index 337 maps to
acquisition row 327 (Lost Sanctum); Lumicite Shard maps from 338 to 328
(Wonder Rock). Potion is packed `0x4001`, linear index 260, discovery mask
`0x10` at state `0x24C4`.

## Ending Log and the extra ending

The source Ending Log has **13 entries**, with each entry's title at
`ex_ending` row `26 + index`, Timing at `index`, and Notes at `13 + index`.
The native list wraps over thirteen entries. Undiscovered entries/details
use the source `???` label; completed entries reveal the title and guide text.

| No. | Ending |
| --- | --- |
| 1 | Beyond Time |
| 2 | Reunion |
| 3 | The Dream Project |
| 4 | The Successor of Guardia |
| 5 | Good Night |
| 6 | The Legendary Hero |
| 7 | The Unknown Past |
| 8 | People of the Times |
| 9 | The Oath |
| 10 | Dino Age |
| 11 | What the Prophet Seeks |
| 12 | Memory Lane |
| 13 | Dream's Epilogue — DS addition |

The added ending's Timing text names defeating the Dream Devourer beyond
Time's Eclipse; its Notes direct the player through the End of Time after
clearing the dimensional vortex. The JSON preserves the exact source rows
and byte offsets for every ending's conditions and notes.

The ending getter/setter are `0x0202DFC0` / `0x0202DF6C`. Presentation method
`0x02122AC4` subtracts one from its one-based ending number and calls the
setter at `0x02122B3C`. Dream's Epilogue therefore uses index 12: mask `0x10`
at state `0x24D1`, or serialized payload `0x20F7`.

Movie-viewing flags at state `0x2486` use separate accessors; they are not
the Ending Log's completion flags. All 27 Ending Log art payloads are
preserved, including the thirteen numbered image/palette pairs and shared
background. Image selection bindings have not been fully reconstructed.

## Evidence and limits

`build/re/nds/decoding-rea-evidence.json` retains the focused Rizin observations
for scene/map loading, event dispatch and key extents, inventory services,
item-guide mapping and Ending Log behavior. The AI and discovery passes have
separate `ai-rea-evidence.json` and `discovery-rea-evidence.json` bundles.
The original extraction bundle remains `rea-evidence.json`.
The additional service handler, exit-classifier, mode-dispatch and callback
observations are retained in `special-sections-rea-evidence.json`.
Deathcreeper's normal-entry dispatch and delimiter scan are retained in
`ai-prefix-rea-evidence.json`.

Supplemental Ghidra output is generated pseudocode, not original source and
not mislabeled as REA Evidence. The existing Windows Ghidra adapter in REA
does not admit raw ARM; the bundled headless Ghidra/JDK can analyze the same
images directly using `scripts/ghidra-nds.ps1`. That helper keeps its settings,
cache and projects inside `build/ghidra/nds/`; no installation or user
configuration change was required.

The checks cover source hashes and exact payload preservation, complete
decoded/opaque script partitioning, branch boundaries, native widened IDs,
all AI-slot byte roundtrips, multipart registration aliases, item category
conversion, acquisition offsets, ending indices and save-payload bounds.
Static decoding does not establish complete quest execution, every AI target
rule, actual ending playback, physical save-file offsets or GBA playability.

The combined suite passes **43 tests**. Repeating the decoding pipeline also
produces byte-identical output for the eleven principal datasets, including
the Ending Log. The cartridge's source SHA256 remains unchanged. The bounded
verification record is `build/re/nds/decoding-verification.json`.
