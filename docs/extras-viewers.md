# Native guide viewers

The Extras guides are the Bestiary (247 records), the Item Encyclopedia (264
items), the Ending Log (13 endings), the Dojo (116 techs) and the Treasure
Atlas (219 rooms). They only read the collection; no battle or inventory value
changes. Undiscovered rows show `???`, and A does nothing on them.

## Layout and controls

Every page has a header, a body and a one-line footer with button pictures
centred on the screen (`src/render/render_extras.inc`).

| Page | Header | L / R | Up / Down | A |
| --- | --- | --- | --- | --- |
| List | title, position | turn a page | move the marker | open, or play and stop music |
| Dojo list | Single, Dual and Triple tabs | change tab | move the marker | open |
| Detail with tabs | the tabs, with L and R at the ends | change tab | scroll a long page, then the entry before or after | - |
| Dojo tech | title, position | - | the tech before or after | - |
| Atlas map | room, treasure number | change treasure | change treasure | - |

Only L and R change a tab. Left and Right turn a list's page, in the Dojo inside the
open tab, and do nothing on a detail page. On the map they do the same as L and R. An entry opened with Up or Down keeps the tab. Undiscovered entries are
passed over. A scroll bar appears only when there is
more to show. The footer names only actions that work on the open page.

A held direction repeats: the rows and pages of a list, and the lines of a long
detail page. It stops at the end of a page and never passes to the next entry.
[field-menus.md](field-menus.md#held-directions) gives the rate and how the rows
are redrawn.

- **Bestiary** tabs: Stats, Places, Techs. The enemy stands in a 104 x 88 box
  at the left on all three.
  The items under Drop and Charm are set in by one letter; the longest name still
  ends inside every window design.
  A tech with an effect ends in a hyphen, and the effect is on the next line in
  rose, set in by one letter. The headings of the Techs tab, Counters among them,
  are lavender, so that no heading shares a colour with an effect.
  An enemy that drops nothing, or gives nothing to Charm, shows a grey `--`.
- **Names.** Entries that share a DS name say which they are (`ENEMY_MOMENTS` in
  `tools/extras_viewer_assets.py`): by the place of the fight (Vynega, Magus,
  the Ocean Palace's Lavos), by the phase (the two of 1999's Lavos), by the form
  (Spekkio), or by the company (Super Soizo and Diva Mayoné, alone or in the
  trio). All 247 names differ.
- **1999 A.D.** The guides read the rooms themselves (`tools/visit_guide.py`, from
  `data/rooms-1999.json`), so what a room sells, holds or gives, and whom one
  meets there, is always listed. An enemy's 1999 rooms follow its DS places. An
  item names the first room and adds "etc." when there are more. The Tree Frog of Medina Woods has the
  look, values and drop of enemy 77 but its own record, 380, because the DS never lists
  that enemy and the Hunting Range fights it under its DS name.
- **Item Encyclopedia** tabs: Info, Location.
- **Ending Log** tabs: Timing, Notes.
- **Dojo** list: the DS sections, single techs from row 0, dual from 56 and
  triple from 101 (overlay 9, `0x0212CFD0` to `0x0212D088`). The line above the
  rows names the members who use the tech under the hand, since several members
  have a tech of the same name. The DS shows them on its other screen. Three
  names of the longest length fit on that line. Members are in party order, as
  on the DS (`0x02044B28`). Each member has eight single techs, so a page of the
  first tab is one member.
  A magic tech has the DS star in front of its name in the list and on its page.

Colours: gold for the entry's name and for the members above the Dojo's list, white for the name of a value, lavender
for the heading of a group, mint for what the player gains (experience, gold, items, effects),
the item in the chest chosen on the Treasure Atlas and the playing song, rose for what an enemy does or gives up,
and on a tech's page mint for its kind (Single, Dual or Triple Tech), lavender for a user's name
and light blue for the MP it costs. The
element symbols are yellow, orange-red, blue and lavender.

## Enemy pictures

An enemy is drawn from its cartridge sprite at its own size, in the idle loop
it has while a fight waits (`battle_anim_idle_tick`). The box is redrawn in the
cached page only when the pose changes. The whole loop is centred, so the enemy
does not shift.

The backdrop is the Arena of the Ages floor (`ct_arena_bridge`), read in place:
the tiles beside its left carpet, mirrored about the centre of the box. The red
carpet is put together from its corners and plain middle, in steps of 16 pixels
from 32 x 32 to 96 x 80, to suit the size of the enemy.

Ten enemies are backgrounds in the original, or only one part of them is a
sprite: Panel, Mammon Machine, the Tyrannos, Mother Brain, Lavos and its body,
Giga Gaia, Guardian and the Dream Devourer. These use the DS picture
`menu/obj/mon_<263 + enemy ID>`, cropped to the box and never scaled.

## Text

`tools/extras_text.py` turns the DS strings into pages that are already wrapped.
The DS font's picture letters (magic, the four elements, heart, note) are taller
than the menu font's capitals, so they are drawn again on the capitals' seven
rows with the text's drop shadow (`SYMBOL_ART`). Its name tokens become the file's character names. The DS spacing
glyphs become spaces, and an unknown glyph stops the build. A `???` that remains
is the text of the DS release.

## Items and places

`data/item-guide.json` holds the rows that differ from the DS guide:

- `omitted`: the four foods of the DS Lost Sanctum quests, which the port
  replaces with other items ([lost-sanctum.md](lost-sanctum.md)).
- `found`: the places of items whose shops, chests or events the port changes.

Effects of the Lost Sanctum gear come from `data/lost-sanctum.json`, and the
five [restored items](restored-items.md) from their own file. Placeholder names
in the DS item table are left out.

## Collection

The collection is 94 bytes at system offset `0x2F00`: 48 enemy bytes, 44 item
bytes at `0x2F30`, and two ending bytes at `0x2F5C`. `extras_begin` clears a
viewer's private state; its caller supplies the selected save's collection or
the live one through `extras_set_collection_flags`, and the character names
through `extras_set_names`. Enemy registration uses all multipart and form
aliases; item registration uses the SNES-item-to-DS-name table. The DS enemy
slots 252-254 are not discovered by their unrelated SNES counterparts.

## Checks

- `tests/test_extras.c`: pages, tabs, scrolling, names and music on the ARM CPU.
- `tools/checks/test_nds_extras_viewers.py`: every line fits its column and holds only
  known letters; the guide follows the port's shops, chests and events.
- `tools/checks/extras_menu_test.py`: the title menu through controller input.
