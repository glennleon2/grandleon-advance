# Native field menus

Treasure notifications use the compact centered battle-message box. A
weapon or armour name is printed after its item-type glyph (the icon the
original name carries as its first byte, CC:2EB1): katana, crossbow, gun,
sword, arm, fist, scythe, helmet, armour or accessory. The message text holds
the glyph as one byte, 0x80 plus the shop icon index (`append_item_name`),
and the window draws it from `ct_shop_icons`. The glyph advances by its
drawn width and two blank columns (`ICON_NAME_GAP`), so the name follows
close by. Each icon is moved up or down so its drawn rows centre on the
capitals beside it (`icon_centre_dy`: rows 0..5 in the window font, 0..6 in
the menu font of the shop list). The DS has its own equipment icons
(`menu/obj/icon.NCGR`, cells 16..39), but they are 14x14 pixels, more than
twice the text's height, so the SNES 8x8 icons are kept. Arena gear takes the glyph
of its slot, and the added weapons that of their owner's weapons.
Consumables have no glyph. The blank item name slot is omitted to avoid an
extra gap after a quantity. `tools/checks/treasure_notification_test.py` checks the
Power Glove and a consumable through their actual source chests on the
native cartridge.

Start opens seven entries: Save, Settings, Items, Equipment, Status,
Techs and Party. Save is the initial entry where the SNES allows a save, on a
world map or a save point. Elsewhere it is dimmed, the menu opens on Settings
and Up and Down pass over it. B returns one level; Start closes the complete field menu. Select
from its root opens the area map. Config's Menu Cursor option retains the
root selection. The source event menu-disable flag still gates entry.

## Page layout

`src/render/render_field_menu.inc` draws the pages. Each has a title bar, one or two
windows, and a 24-pixel footer. Items, Equipment and a slot's candidates have a
30-pixel footer with the item's [description](shop-ui.md#item-descriptions) alone,
in the menu font on one line or two (`field_item_line`): the longest has 50
letters, and a line holds 35. The target pickers show their buttons, Party says
what to do next, and Status has no footer: its windows reach the bottom.

- **Equipment** keeps the member's portrait, element badge, attack and defence
  on a card at the left. The four slots at the right show the DS picture of the slot
  (`menu/obj/exicon`; the weapon is the member's own type), its name in
  the shops' mint and the piece worn, spread evenly over the window. A slot with nothing in it shows a grey "--" and, when
  marked, an empty footer.
  A piece can only be exchanged, as on the SNES: its candidate list has no empty
  entry and no button takes a piece off (all four slots checked on the oracle).
  With no other piece in the bag, A answers "Nothing else to equip."
- **Candidates** replace the card with attack, defence and the seven stats, as
  the SNES page does. `field_menu_preview` recalculates a copy of the sheet with
  the candidate in place, so each value is the one the member would have: mint
  for a rise, rose for a fall.
- **Techs** has the [element badge](#element-badges) under the portrait, as
  Equipment does. The DS's small element pictures (`menu/obj/atricon`, cells 7, 6,
  5 and 4) are the Arena's. The DS has none for Robo and Ayla: `tools/item_type_icons.py`
  draws a gear and a question mark in the same style. The DS's cream tile is
  cleared, so each shape stands directly on the window; cream enclosed by a shape
  is a highlight and stays. Left and Right change
  between single, double and triple techs. The cost column is sky blue (`MP_COST_COLOUR`), its MP grey
  over an empty tab, whose footer shows B instead of a description. A
  double or triple tech shows what the member pays in the list, and its partners
  with their costs on the card. A tech the caster's magic drives has the DS's
  star before its name, redrawn with the menu text's drop shadow because the
  SNES icon's outline shades unevenly on the menu windows. The footer is one line of the menu font with
  the tech's description. The two longest, 36 and 37 letters, keep inside it
  with four-pixel spaces.
- **Party** shows the active members as their field sprites with level, HP and
  MP, and the reserves as faces with their level. The marked member
  moves. Marle's leap is lowered by nine pixels to stay inside her card
  (`PARTY_LEAP_DROP`), and her shadow is not drawn. The first and last figures
  are centred on their text; the middle one stands halfway between them, so a
  short member such as Frog leaves equal gaps (`field_party_feet`). Level 99 shows
  its two stars without "Lv". Members the story locks are dimmed. Left and Right cross between the
  two columns.

### Buttons

`src/render/render_buttons.inc` draws the DS button pictures (A, B, L, R, Start and
Select) in the menus, the shops, both Select maps and the Extras; the Epoch's time gauge
shows the same pictures as OBJs. A round picture hovers one pixel either way about the
middle of its label. Start and Select are only as tall as their labels, so they stay
level with them and have no shadow. While a button is held, and for at least eight
frames after a tap, a round picture sits on its shadow and a wide one a pixel lower,
with the DS's dark pressed picture. A page places its buttons while it builds its cached
picture, and the page overlay draws them. While nothing else on the page changes, each
step restores the cached picture under the buttons of the hidden page and draws only
them there (`buttons_lift_off`). A opens or takes the marked entry: its label is
"Choose", since "Select" names a button.

### Redraw cost

Measured in cycles on the `sanctum-complete` checkpoint; a frame is 280,896.
"Before" is the menu without moving buttons.

| Page | A button step, at most | Moving the cursor, at most | Before, moving the cursor |
|---|---|---|---|
| Items | 42,045 | 180,275 | 263,990 |
| Equipment | 72,276 | 187,448 | 109,139 (it had no description) |
| Techs | 35,004 | 188,636 | 388,633 |
| Party | 154,239 (a figure's step) | 158,059 | 109,141 |

Between steps a page costs about 4,800 cycles. Letters and pictures on a page
in VRAM are written a halfword at a time (`vram_pixel`, `art_blit_vram`).
Through `pixel()` alone, moving the pointing hand on Equipment takes 385,855 cycles, more
than a frame, and the shop misses a frame in window design 8. The table was
measured with the pointing hand. The triangle that replaces it (DIV-025) saves
about 6,900 cycles a move: with three members on window design 8, Items goes from
158,355 to 151,490, Equipment from 174,842 to 167,980 and Settings from 132,990
to 126,129. [shop-ui.md](shop-ui.md) has the shop's figures.

## Page behaviour

Items lists the canonical bag with live quantities. Select sorts the saved stacks
by item ID, keeps the marked item selected and plays the equipment chime. The title window shows a stationary
Select button beside Sort. Up and Down move the nine-row view one row at a time
when the marker reaches either edge. Moving past the last or first item wraps.
A opens the active-party target picker. Tonics/Ethers use the field's fixed
restoration amounts, cap at the effective HP/MP maximum and consume one item
only when a pool changes. All-party items affect the active roster. Shelter
is available on the overworld or when the original save-point flag is set.
Power/Magic/Speed Tabs update the base stat and its permanent growth byte,
respecting the source cap. Battle-only Heal/Revive/Barrier/Shield remain
unavailable from the field.

Equipment uses the source character masks and four gear slots. L/R selects a
member; A selects a slot and opens eligible bag candidates. Weapons/armor/
helmets are ordered by power, while accessories retain bag order. A moves the chosen piece out of the
bag, returns the old piece and recomputes derived stats. A full bag can reuse
the consumed item's slot; an impossible transaction changes neither gear nor
inventory. Max-HP accessories apply their original25%/50% bonuses and removal
clamps current HP.

Status shows level, current/max HP and MP, derived stats, experience and the
remaining XP/TP for progression, in three windows: the member over the
progress, and the nine stats of the Equipment preview beside both. The stats'
rows, 14 pixels apart, set the lines of the page: the name, HP, MP, the number of
single techs and the critical rate share the first five, and Experience, Next
Level and Next Tech the last three. The critical rate is the one battle uses
(`battle_stats_pc`), at most 100%. The
largest values (9,999,999 experience, the `add24` cap; 51,250 XP to a level,
`CC:2632`; 1,000 TP to a tech, `CC:26FA`) keep clear of their labels. The stats
include the gear worn. A number is mint where the gear raises it and rose where
it lowers it (`field_menu_bare_stats`); no item of the game lowers one. A stat or level at its cap shows two stars in
place of its digits (`C2:F0D1`): the caps are `FF:CF33`, 16 for Speed and 99
for the rest. The Equipment preview, the party cards and the root page do the
same. The stars are the font's tile `2F`, eight pixels apart, with the second
ending where the last digit does. On the root page and Status, columns are sized
for a six-letter name, level 99, HP 999 and MP 99: "Lv" and each "/" share a
column (level 99 is its stars alone), and the level, the maximums and the current values are right-aligned.
The root page's info window shows the gold, right-aligned, on its last line.
Techs shows the learned techs and their MP
costs. A magic tech has the star of its record at `CC:15C4` before its name,
as in the battle list ([battle-runtime.md](battle-runtime.md#ds-style-hud)). L/R selects the caster. The original nine field-usable tech IDs are
9,12,15,26,29,33,36,39,41; A opens the same three-member target picker. Field
healing uses the caster's derived magic, original effect coefficient and
source random table, then pays the accessory-adjusted MP cost once. Only an active
member can cast; the reserves' techs are listed to read (DIV-044). An
unlearned tech, insufficient MP or a full target cannot spend resources.
Double and triple techs are battle commands, listed to read; the SNES marks no
combo as field usable. `battle_tech_charge` gives the accessory-adjusted cost in
battle and in this menu.

### Scroll bar

Items and the equipment choices show nine rows, and Techs eight
(`field_menu_rows`). A longer list has the
Extras lists' bar at its right (`list_scroll_bar`), whose grip shows the open
page and its share of the list. The values end five pixels left of it, whether
or not it is there, so that a column does not move between lists.

The shop's shelf has the same bar right of its prices when it holds more than
eight rows (DIV-029). It is drawn with the last rows of a page that turns, so a
shelf that is held or left alone costs nothing for it.

### Items and techs for the whole party

A Shelter, and a tech that heals everyone, marks and animates every active member.
Up and Down do nothing, because there is nobody to choose
(`field_menu_whole_party` in `src/menu/field_menu.c`).

### Sounds

`src/menu/menu_sound.c` holds the sounds of every menu: the field menu, saving, the
settings, the start menu, Battle Mode, naming, shops, Extras and the Arena.

| Event | Original |
| --- | --- |
| Moving the marker, confirming or going back | `$18 $00` |
| Equipping a piece | `$18 $B5` |
| Restoring HP, or a capsule | `$19 $06` |
| Restoring MP only | `$19 $07` |
| Anything refused | `$18 $01` |
| Buying or selling | `$18 $55` |
| Saving | `$19 $8A` |

As at `C2:EB06`, the first sound needs a change: a button that does nothing is silent.
A press makes one sound, so an equipped piece or a refusal replaces it. Opening and
closing the menu or the area map, and the answers of a dialogue, make the marker's sound
as well; the original is silent there (DIV-040).

In battle every button the menu accepts plays `$19 $00` (`C1:1B55`), and a member whose
turn comes up plays `$19 $42` (`C1:1B41`). Both go through the battle script's sound
queue. The attract demo's fights, which nobody plays, leave the second out.

### Held directions

Holding a direction repeats it after 20 updates and then every 6, ten rows a
second (`held_scroll` in `src/menu/held_scroll.c`). Each menu names the directions
that repeat on its open page: Up and Down in Items, the equipment choices,
Techs, Settings and the battle lists; Left and Right as well in the Extras,
the checkpoint menu and the shops, where they turn the list by a page. The root menu, the
party and the gear slots are short and do not repeat.

A press that moves nothing draws nothing: with the cursor already at the end of
a list, or in a list of one, the page and its picture stay as they are.

A bitmap list takes several frames to draw whole. While a list moves, only the
rows that change are drawn, two a frame, and the shown picture stays until the
last of them (`src/render/render_list_rows.inc`). What else changes, such as the
position, the scroll bar or a changed footer, has a frame of its own. The
Items and the equipment choices take three frames for a move: the entry and a
candidate's stats, the description, and the picture. The worn set's stats are
worked out once, when the list opens.

Pictures later than one frame while a direction is held (mGBA libretro, frame
costs from `g_frame_costs`):

| List | Before | After |
|---|---|---|
| Music Box, 120 frames | 15 late, longest 3 | 0 |
| Bestiary, 120 frames | 15 late, longest 4 | 0 |
| Bestiary by pages, 90 frames | 10 late, longest 4 | 0 |
| Equipment choices, 120 frames | 24 late, longest 4 | 0 |
| Shop, selling, 150 frames | 15 late, longest 5 | 0 |
| Checkpoints, 120 frames | 13 late, longest 3 | 0 |
| Items 240, shop buying 90, battle items 100 frames | 0 | 0 |

Two costs were outside the drawing. The added items are found through a
256-byte table (`ct_sanctum_item_places`) instead of a search, and the selling
list no longer redraws for the marker's own sound; together they take a move in
the selling list from 725,000 cycles to 241,000. Opening an entry in the Extras
still takes up to five frames, once.

### Element badges

The root page, Status, Equipment and Techs show each character's 48x16 element badge, as the
SNES status screen does from the start of the game. Here they appear once Spekkio has taught
magic ([DIV-047](source-divergences.md#div-047-the-menus-name-no-elements-before-spekkio-does)).
On the root page it sits
under the member's HP and MP beside the portrait (x 156, y 36 + 50 per
slot; the name, level, HP and MP lines start at y 6); on Status it sits
under the portrait at (16, 84), four pixels below it and as wide. On the root page the name,
HP and MP lines are 10 pixels apart and the badge one more line below, so
7-pixel text and the badge are separated by equal 3-pixel gaps, and the 46-pixel
block is centred on the 48-pixel portrait. `field_badge` (`src/render/render_field_menu.inc`)
draws it with `art_blit`; the three slots use palette entries 193-207,
208-222 and 223-237.

| Source | ROM |
| --- | --- |
| Badge tiles, 12 4bpp tiles each (top six, then bottom six) | `FF:D5E4 + 0x180 × k`, k = 0 Lightning, 1 Shadow, 2 Water, 3 Fire; `C2:96EB` copies the 0x600 bytes to `7E:4E00` |
| Palettes | `FF:CD64 + 0x20 × k` |
| Badge per character | `C2:A273` reads `C2:A2C6[pc]` = 0, 4, 6, 8, 4, 8, 2 (value / 2 = k, 8 = none), then the BG tile word `FF:CE88` and palette pointer `FF:CE92` |

`tools/element_badges.py` draws the port's badges and `extract_shop_assets.py`
writes `ct_element_badges` (8bpp index images), `ct_element_badge_palettes` and
`ct_character_badges`. They keep the SNES badges' size, place and character
table; the art is the port's own (DIV-003 in
[source-divergences.md](source-divergences.md)), each word over its raw element:

- Light: golden rays, lettered in the pale colours of the SNES Lightning
  palette with an outline lit from the upper left.
- Shadow: a violet vortex. Water: rolling waves. Fire: flames, with letters
  whose tips burn.
- "???", for Ayla: a cave wall painted with a dinosaur and a hand, under
  Fire's letters.
- Mecha, for Robo: rounded silver letters over a brushed teal plate and brass
  gears.

Each has a one-pixel bevelled frame, lit along the top and left,
with transparent corners. Letters, outlines and shadows keep inside it: Light's
outline ends on the row next to the frame, and the others leave at least one
row and column of background. A badge has at most fifteen colours, which the
tool checks. `python tools/element_badges.py --preview out.png` draws all six.
The six badges and their palettes take 4,807 bytes of
cartridge (`element_badge_bytes` in `build/generated/shop-assets-manifest.json`)
and no RAM; the pages draw them only when they rebuild.

Party selects two roster members to exchange. Its footer has no buttons: it
says "Select party member...", then "Replace with?" while one is picked, and after a
press its result until the next: "Party changed.", "Member is locked.",
"Already selected." for the picked member, who stays picked, or "Unavailable
here.". The original global1DF story
lock holds a locked member in the active party and does not keep a reserve
out (C2:CD55, C2:CD81). Early Form changes active order;
reserve exchanges retain the source storyline49 gate, in rooms (C0:1985) and
on the overworld (C2:2605), where the leader's miniature changes at once. A successful exchange in a room
rebinds initialized PC actors, palettes, leader and followers without rerunning
the scene or replacing event threads. It resets the movement trail at the
current leader's position. A reserve whose PC actor is absent from the current
scene cannot be activated by this implementation. Power Meal's random field
handler is also still unavailable. These are explicit boundaries outside the
early three-member maintenance cycle.

Original C8/40 save-point requests use the same three-file picker. B closes
the request and resumes its original object script. Ordinary combat defeat
offers A/Start to return to the real file menu once the defeat delay finishes;
source-scripted losses such as Gato retain their field continuation.

The start, load and save screens share one layout (`FILE_*` in
`src/render/render_menu_art.inc`). Each line of the 5x7 font, with its shadow, is
centred in the rows inside its window's frame: row 8 of the 24-pixel title
windows, four rows into each 16-pixel file row; each file number is centred
in its box. Top-window messages are centred horizontally. The left summary
spaces its era, TIME, gold and FILE lines evenly through the panel, labels on
the left margin and values ending on the right one. The party panel fills its
rows from the top, spaced so that a full party of three is centred, with HP,
Lv and MP each ending on a shared right edge.

## Source evidence

The native transactions in `src/menu/field_menu.c` follow the pinned local
BelthasarProject9dcdf626 reconstruction of C2:8791/87D5 inventory, C2:8E82/
8EAB restores, C2:8ECC amounts, C2:9137/916E derived stats, C2:9CC1 equipment
and C2:C70C formation. The original USA ROM is unchanged, SHA256
`06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`.

Fresh REA Rizin records retain these bounded static observations:

- `build/re/rea-field-tech-source.json`, Evidence
  `ev_4c4492a1385b077a7657fe988b2bb254a3c7f1341ec0266080cf89b2b1bd5973`:
  C2:B43F reads effect HP/MP bits from CC:2141; B448 reads its coefficient
  from CC:2140; B457 reads the all-party selector from CC:1ACB.
- `build/re/rea-field-restores-formation.json`, Evidence
  `ev_1d6ed7a89a21796be56cf80c8550b2baca68e4b2e0db01529688e17ac5856122`:
  C2:8E82 caps HP restoration at999 and sheet+3F, while C2:8EAB clamps MP
  against sheet+9. C2:8ECC uses flat item amounts and six reverse-ordered
  magic-based random draws for techs. C2:C70C swaps source roster bytes.

Both calls completed successfully and reported unchanged artifact digests.
The linear decoder loses width after some REP/SEP changes; those unrelated
lines are not used as behavioral authority. Static observations establish
table reads and arithmetic structure, not complete SNES menu equivalence or
the timing of effect animations. The240x160 menu arrangement is a GBA design.

## Verification

`tests/test_field_menu.c` exercises resource accounting, full-target refusal,
fixed restores, Shelter gating, equipment eligibility/return and stat updates,
HP accessory removal, Tab caps, learned field-tech gates, healing/MP costs,
source random-table wrap behavior, locked and successful actor rebinds, reserve
failure rollback and actual input API navigation. It reuses the existing
world test fixture rather than allocating another WorldState.

`python tools/checks/test_field_menu_rom.py` passes four independent original65816
leaf suites: six flat Tonic/Ether amounts, HP/effective-max and full-restore
caps, MP's distinct sheet+9 maximum, and all six reverse-ordered Slurp random
draws including the original unmasked reset-vector tail. These execute the
unchanged SNES opcodes in a bounded scratch CPU, with the native fixtures
pinned separately in the ARM tests. The shared scratch interpreter adds
direct-page-X/absolute-Y operands, memory BIT flags and NOP for these leaves;
the existing original battle-arithmetic suites still pass.

`python tools/checks/field_menu_route_test.py` passes32 actual mGBA controller checks
on ROM SHA256
`401d5079377f38f3efd27c2160abf7d4442858d4ca7e1e63d20ba17dbd3bca2f`.
One explicit prepared FRAM fixture supplies Crono/Lucca/Frog, two injuries,
2000G, three Tonics and two Ethers at the600AD market. After ordinary Continue,
the test buys an Iron Blade from the real shop, equips it, uses Tonics (including
full-target refusal), casts Frog's learned Slurp on Lucca, checks Crono's story
lock, exchanges Lucca/Frog, saves through overwrite confirmation and cold-boots
Continue. Gear, all three sheets, bag, gold and party order match after reload.
The test never writes live RAM, event PCs, graphics memory or the cartridge.
It is isolated menu coverage, not an uninterrupted rescue route.

The report is `build/field-menu-test-report.json`. Actual video captures are
`build/previews/emulator-field-menu-*.png`; root, equipment preview/equipped,
Frog's tech list, Slurp targets, status and reordered party were visually
inspected for the240x160 layout. The state adds16bytes of static EWRAM, uses
temporary256-byte lists and reuses the existing menu bitmap. Initial page
rendering and every later build require their own performance measurements;
this report does not establish physical GBA behavior.

The final menu replay's cold-boot stack watermark, including nested audio IRQ
work, reaches992 of1536 reserved bytes and retains544 bytes below the watermark
in both the transaction route and cold Continue/menu case. The canary at the
reserved stack base remains present. This is an observed bound for these menus;
bosses and the uninterrupted rescue route retain separate measurements.

`python tools/checks/cathedral_lifecycle_route_test.py` passes16 controller checks
on that same ROM. A prepared scene131 entry starts atY656, above the original
save-circle object's collision body, then walks Down into the source tile.
After the background object's cadence updates the original save flag, held A
reaches its unchanged C8/40 instruction. Ordinary file/overwrite controls
commit a new journal generation, B resumes the source object, and cold
Continue restores scene131, the three-member order and position(280,658).
The compiled checkpoint uses the same validY656 approach. Op31 checks held A at the object's
cadence, so the test holds A for eight updates instead of a one-update pulse.

The loss fixture serializes1HP for all three members before boot at the Yakra
altar. Original dialogue and enemy AI produce an ordinary defeat. Start opens
the real file menu, preserving FRAM, and Continue reloads the saved field entry
with no pending battle request. `g_battle_debug` retains the last published
combat vector outside combat; the test checks live field mode and the source
request latch after Continue. No live state is injected. Save-point rendering,
the fallen-party prompt, file selection and the reloaded dungeon were visually
inspected. The lifecycle report and screenshots are
`build/cathedral-lifecycle-test-report.json` and
`build/previews/cathedral-lifecycle-*.png`.

Observed stack high water is972 bytes for the save-point path,1036 bytes for
its cold reload (500 bytes remaining), and992 bytes for the Yakra loss/file
menu/Continue path. The base canary remains present in all three cases. These
measurements include nested audio IRQ work and remain bounded to the exercised
fixtures.

The final cartridge differs from the preceding verified9ada build only in the
immutable `cathedral-save` coordinate: one byte changesY672 toY656 in both
the ELF and GBA. `build/re/cathedral-checkpoint-refresh.json` binds both old/new
hashes and exact offsets. No game instructions or later shared-source work
were included in this data refresh. All32 menu and16 lifecycle controller
checks above were rerun against the final401d cartridge.

## Shop transition

The shop is a C2 menu-engine page, and on the SNES it opens and closes the
way the X menu does. Measured on the snes9x oracle at Melchior's stall
(Leene Square, scene 5, from `fair-entry`): the field fades out over 15
frames, one brightness step a frame; the screen stays black for 24 frames;
the shop fades in over 7 frames, two steps a frame. Closing reverses it:
the shop fades out over 7 frames, stays black for 39, and the field fades
back in over 15. The X menu from `world-house-exit` gives the same steps.

The port shares the Select map's page fade (`page_fade_begin` and its
helpers in `src/world/world.c`, `map_page = PAGE_FADE_SHOP`): the field dims one
step a frame, the shop page brightens and dims two steps a frame, and the
field brightens back one step a frame. Input waits during each fade, and B
starts the closing fade; the script resumes once the page is dark. The
black holds are the SNES's menu load time, not programmed waits, so the
port keeps only the one black frame on which the page is built.

## Area map

Select opens a map page. On the overworld it draws the era from the live maps,
as C2:63DF-653C does, so a bridge, castle, ruin or forest that the era's script
has placed or removed shows as it stands. `ct_world_map_pixels` holds the 25
pixels of each metatile that the picture samples (102,400 bytes for eight eras);
`world_map_picture` looks them up by map cell. The party's position is the SNES's
six-pixel grey dot, blinking 16 frames on and 16 off (SNES oracle, 600 A.D. era
map). The picture honours the tiles' priority bits, which put 12000 B.C.'s
islands over its clouds. The SNES leaves those clouds out of its map
(C2:648F); the port keeps them.
Select, Start, L or B closes the page; its title shows no button. The page
overlay draws the dot on each shown VRAM page, so the cached picture never
holds it.

Both map pages keep the scene's palette below index 240 (the world pictures
use indices up to 83, the area map 1..14), so their title bar and text
panel cannot use the menu ramp. They draw through the Load/Save windows'
fitted 32-colour theme (`ct_file_window_themes`), loaded into palette slots
200..231, so their gradients match those windows. The dot's three greys sit
in 232..234.
In the field it shows the area map, which the SNES does not have (its field
engine ignores Select; see [source-divergences.md](source-divergences.md)).
Select from the field menu's root page opens the same page.

Opening and closing fade: Select dims the field two brightness steps a
frame, the page then brightens from black at the same rate, and closing
reverses both, returning the field to the brightness it had
(`world_map_open`, `WorldState.map_light`). Input waits during each fade.
From the field menu the page only fades in, since the menu page is already
up. A location entered from the overworld brightens a step a frame, as a
field exit's destination does (C0:2829).

The field area map follows the CT DS bottom-screen map: the DS map paper
with the outline of the room's floor and a narrow blue pin, point down, at
the party's position. `src/render/render_area_map.inc` draws it when the page opens:

- **Paper.** The DS background, `menu/bg/minimap_000` (one 256x192 4bpp tile
  screen under every DS location map): olive paper, burnt brown towards its
  rounded edges, 26x18 tiles inside a black frame. It fills the 240x144 map
  rows at 1:1: `tools/area_map_paper.py` repeats five tile columns (7, 11,
  15, 19, 23) and one tile row (11) of the DS screen once each, giving 31x19
  tiles, and trims 4 pixels from every side (the frame's 2 black pixels and
  2 of the rim), so no pixel is scaled and only the rounded corners' 4 black
  pixels remain. The DS files are read from `build/generated/nds/nitrofs`
  and checked against `filesystem.json`. The tool runs at build time (a
  `tools/build.py` step) and writes `build/generated/area_map_paper.c`
  and `.h`: the 240x144 indices as one word-LZ4 `storage_packet.h` packet,
  the 15 DS colours, and the paper's bounds. The page expands the packet into
  the map rows of `menu_cache`, the buffer it draws into anyway. The paper's
  15 colours and the 7 mark colours (floor, ink, the pin's three blues, the
  chest red and opened black) borrow palette entries 1..22 while the page is shown.
- **Room.** Every 16x16 tile of the scene's camera box whose collision word
  is floor (`world_floor_row`: not shape 1, the full wall, and not plane 0,
  the wall on every plane, or a tile the party could stand on at its centre
  on its current plane, `collision_probe`; the 600 AD Truce interiors are
  shape 1 throughout and walkable on plane 1 by their flags) becomes a cell, scaled to fit the paper 6 pixels in
  from its edge and at most 8 pixels: pale paper, inked on each side that meets a wall. Floor the party cannot reach, such as the gap beside Crono's bed,
  still shows, but before drawing `area_map_tidy` drops floor pieces of one or
  two tiles (walkable collision on rock tops and ledges) and fills non-floor
  pieces of one or two tiles enclosed by floor (a ladder foot), so the plan has
  no floating squares or pinholes. Of a room taller than 64 rows, such as the Ocean
  Palace stairs, the map shows the 64 rows the party is in.
- **Exploration.** The camera box is split into quarters. `world_tick` marks
  every quarter within 32 pixels (two tiles, `AREA_MAP_REACH`) of the party's
  feet each field frame (`area_map_explore`), so a quarter is seen as the
  party nears it, and the map draws only the floor in seen quarters, plus
  those near the party.
  Four bits per catalogue scene, 240 bytes for the 479 scenes, live in
  `WorldState.area_explored` and in the save (`CT_SAVE_EXPLORED_BYTES`,
  save version 4). Version 3 files load with nothing seen. New Game+ starts
  with nothing seen.
- **Chests.** Each treasure record in a seen quarter is shown.
  Its tile stays hollow: it is never floor and never filled as a pinhole, and
  an ink square one pixel outside its cell, the same line the floor cells
  around it draw, outlines it. The square's inside is filled red while
  unopened and black once its treasure flag is set (`world_treasure_opened`). The squares and opened chests are
  drawn into the cached picture and stay. Unopened chests blink, 16 frames
  shown and 16 hidden like the era map's dot: the page overlay
  (`area_map_overlay`) draws them on each shown VRAM page, then the party's
  pin, so the pin stays on top of a neighbouring chest.
- **Stairs and ladders.** Ruled with ink steps across the way they are
  walked, as the DS location maps draw them (`menu/bg/minimap_NNN`).
  Collision has no flag for a staircase, so `data/area-map-stairs.json`
  lists the tiles by room; it was read from the room art and checked against
  the DS maps' step marks. `tools/area_map_stairs.py` packs it into
  `build/generated/area_map_stairs.c`. An up-and-down flight keeps the
  outline of its floor. A side flight's floor is a zigzag of tiles whose
  diagonal the party walks, so it is drawn as a slanted band one and a half
  tiles deep along that diagonal. A flight ends where its tiles lie open to
  the floor beside them. A side stair one tile long is too short to show
  steps and stays plain floor. One row of slats joining two platforms at one height,
  as in the domes, is a bridge and is not listed.
- **Hidden floor.** The same list names walkable scraps of empty map that no
  exit, arrival, chest or scripted position reaches: the corner of forest
  beside Leene Square, tile storage in the corners of Guardia Castle's map,
  spare art beside the Cathedral's rooms, and stair tiles past a side exit. They
  are left off the plan. Rooms reached only by a script stay on it, as do gaps
  beside beds and counters, balconies, and specks joined to a room by a thin line.
- **Exits.** The line the party crosses to leave the room is green
  (`area_map_exits`). A path runs off the room's edge in its exit's facing
  direction, so its far edge is green. A door sits inside the room, so only
  the bottom edge of its hole is green, or for a door tile that is wall, the
  top edge of the floor tile under it; the rest of its outline stays ink.
  A door walked up to over open ground, such as the tent in Leene Square, is
  the wall's line above its tile. A tall door in a side wall is green down
  the side it is walked through. An exit on stairs is the far end of the
  flight, as wide as the flight. An exit that fits none of these shapes is marked on the
  edge of its own floor, or of the floor beside it, in its facing direction first
  (`area_map_exit_any_floor`). As in the game, an exit also counts in the repeats of the
  room's map (`area_map_exit_works_at`). `tools/checks/area_map_exits_test.py` opens the
  map of every room and looks for the green of each exit.
  Every other run of green stops one pixel short at both ends, so the ink
  corners where it meets the outline stay unbroken.
  Exits in unseen quarters stay hidden.
- **Pin.** The pin's tip is the party's feet (x, and the foot word at y-1)
  scaled onto the map, not the centre of their tile. It blinks with the
  unopened chests, on and off together.

The previous field map sampled every pixel of the room through the tile maps
and matched it to the nearest palette colour (`map_build`). That code is gone;

### Measured cost

Measured with `tools/checks/select_map_test.py`-style runs on the libretro mGBA core
from prepared checkpoints. "Draw" is `g_area_map_cycles` (280,896 cycles per
frame); "on screen" counts frames from Select until the picture stops
changing. The era maps' two figures were measured together, counting the page's
opening as well.

| Checkpoint | Previous map: draw | Previous map: on screen | Area map: draw | Area map: on screen |
| --- | ---: | ---: | ---: | ---: |
| `bedroom` | 38,512,748 (137.1 frames) | 140 frames | 389,742 (1.4 frames) | 5 frames |
| `cathedral-dungeon` | 72,764,868 (259.0 frames) | 263 frames | 1,212,893 (4.3 frames) | 8 frames |
| `magus-lair` | 37,342,545 (132.9 frames) | 136 frames | 378,814 (1.3 frames) | 4 frames |
| `600ad-world`, `1000ad-world` (era map) | stored picture | 26 frames | drawn from the live maps | 28 frames |

The steps, side flights and hidden floor add to the draw. Measured with every
quarter seen, before and after:

| Scene | Without stairs | With stairs |
| --- | ---: | ---: |
| 178, Ozzie's Fort | 793,834 (2.8 frames) | 858,782 (3.1 frames) |
| 1, Crono's house | 999,878 (3.6 frames) | 1,539,999 (5.5 frames) |
| 5, Leene Square | 2,546,660 (9.1 frames) | 2,379,541 (8.5 frames) |
| 72, Guardia Prison | 3,114,225 (11.1 frames) | 3,972,531 (14.1 frames) |
| 410, Ocean Palace stairs (the most added) | 1,426,134 (5.1 frames) | 3,218,689 (11.5 frames) |

Computing the paper on the cartridge took about 8.2 million cycles (29
frames) for every room, even with running-sum blending; storing it removed
that. The rest of the draw grows with the room: the cathedral entrance hall
is 64x64 tiles.

| Resource | Cost |
| --- | --- |
| Cartridge data | 11,308 bytes: the DS paper packet (34,560 bytes expanded) and its 15 colours; the generated tan paper it replaced was 5,716 bytes |
| Stairs and hidden floor | 5,054 bytes: 299 scene records and 652 marks |
| Cartridge code | 1,596 bytes: `area_map_draw` 948, `area_map_floor_row` 144, `world_floor_row` 156, `map_marker` 74, the marker rows 72, `area_map.c` 202; the removed `map_build` path is no longer linked |
| EWRAM | +232 bytes (250,932 to 251,164): `area_explored` and the era-map dot state, less the removed sampling caches |
| IWRAM | unchanged at 30,704 bytes; the draw is kept out of `render_frame` (`noinline`) |
| Save | +240 bytes per record (version 4, 4,988 of 5,120 bank bytes) |
| Scene entry | none |
| Field frame | one `area_map_explore` call per tick: a scene index, two halvings and an OR |
| Map opening | expands the paper packet into `menu_cache`, which the page already draws into; no new buffer |
