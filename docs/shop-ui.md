# Native shop interface

Settings, map labels, shops, the field menu, file menus, Battle Mode and
naming use the field dialogue window's cropped
borders and 12-step RGB5 gradient, from +8 to -3 over the height of each
panel. `$2991 & 7` selects the theme. The bitmap panels share the existing
window tiles with the dialogue and battle asset generators. The map fits
the gradient into palette entries 246–255, keeping its scene and text
palettes available. The file picker fits each bright or dim theme to a
32-colour palette sampled across all 12 shades. Individual colours map to
their closest entries across the full ramp, reducing hard horizontal bands.
Shop text uses the port font. Secondary bitmap menu text and subdued icon
details use a neutral grey, (21, 21, 21) in RGB5, on every window design.

The original arrangement is reflowed to 240x160: the item's description, or for a
moment the item types, across the top; Buy/Sell, gold, Owned and Equipped at left; eight
item/price rows at right; three active party members and equipment comparison
across the bottom. The menus' triangle marks the row
(DIV-025), before the item picture or, without one, the name.

| Button | List | Quantity |
| --- | --- | --- |
| L/R | previous/next item type, or every type | |
| Left/Right | a page of eight rows up/down, stopping at the ends | ten less/more |
| Up/Down | move the marker | one more/less |
| Select | Buy/Sell | |
| A | open the quantity | trade |
| B | leave | back to the list |

Both mode names stand around the Select button, the active one white and the
other in the menu grey.

### Item types

A shop opens on its whole stock in the original order (`SHOP_TYPE_ALL`), and so does
each change between Buy and Sell. L and R then narrow the list to one item type,
as the DS shop does: overlay 13:0213F600 and 0213F718 build a list per category.
The types and their order are the DS Item Encyclopedia's: consumables, weapons,
helms, armor, accessories, key items (`shop_item_type()`). L and R skip types
without stock, and the whole stock stands between the last type and the first.
Selling the last item of a type brings the whole stock back.

`tools/item_type_icons.py` takes the buttons and the lit and dimmed type pictures
from `menu/obj/exicon` and `menu/obj/icon`, which share one palette. They are
drawn unscaled. Select uses palette entries 113-127 and the bar of types 129-143,
which fade without it. The page overlay draws L and
R with the [menus' buttons](field-menus.md#buttons). Select lies flat between the mode names,
without a shadow, and only changes to its pressed picture.

### The top panel

One panel serves four purposes, in this order:

1. A transaction's message, until any button dismisses it. That press does
   nothing else.
2. The quantity, its limit and the total price.
3. The item types between L and R, for `SHOP_BAR_FRAMES` (42) after a turn.
4. The description of the marked item.

A description is up to 208 pixels wide and half of them are wider than the
list panel, so the top panel is the only place that holds one without giving up
list rows. It is what the panel normally shows. The bar appears only when L or R
turns the type, so an opened shop does not show it. The listed type is lit and
the others are dimmed; with the whole stock listed, every stocked type is lit.
Another turn starts the bar's time again. Over its last `SHOP_BAR_FADE_FRAMES`
(8) its colours fade into the panel (`shop_fade_bar()`), and L and R leave with
it. Up and Down wait until it is gone; a direction held through it then
moves the marker. A and Select put it away at once. Stock of a single type has no type
to choose, so there L and R do nothing and the bar never appears.

An arrow on the list's lower or upper rim shows that it goes on past the eight
rows.

### Quantities

`event_shop_limit()` follows the DS shop's 02144A10. Buying is limited by gold
over price and by 99 less the copies owned and worn; selling by the copies held
and by the room below 9,999,999 G over the sale price. The quantity starts at 1.
An item whose limit is 0 is refused at once with the reason; the DS only sounds
its error there.

### The Arena's shop

The shop of the Arena of the Ages has its own prices, supply stacks and sell list, and
two pages instead of item types. The top panel names them between L and R, which turn
from one to the other:

- **Shop** is the usual list. The lower panel, which has no party to show, holds the
  marked item's description, the quantity and the messages in the menu font. In Buy it
  leaves out the worn count.
- **Monster** shows the stable's monster over its class and element, and its name and nine
  stats in the menu font. It takes no button but L, R and B, and the list keeps its place.

`WorldState.shop_page` holds the page, `shop_monster_page()` draws the second one, and
`tests/test_shop.c` and `tools/checks/arena_shop_route_test.py` cover both. Holding Down
through the list drops no frame. Turning a page takes three frames.

`tools/extract_shop_assets.py` reads descriptions through CC:2EB1's local
pointers using the original dictionary. C2:F2F3 explicitly stages that table
at `$020D..$020F`; empty source descriptions remain empty (137 of 242).
The ten name characters follow the type picture in CC:0B5E's 11-byte records.
Only the equipment pictures use the original mapped font tiles:
FF:8C60 + type code *16, 2bpp; the text font is unchanged.

### Item descriptions

An item has one line, shared by Items, Equipment and the shops (`shop_item_line()`). An item without an effect text shows its Chrono Trigger DS
description (`msg/big/item_mes2.msg`). For the others `data/item-lines.json`
holds a line that joins the DS description and the SNES effect, so an amount or
a bonus is stated once: "Medicine that restores 50 HP." `item_line()` in
`tools/item_details.py` rejects an item with an effect but no written line, and
a line wider than the help window. Arena gear and supplies and the added items
go through the same function. Battle item help still shows only the effect, and
an Arena match shows a supply's DS effect. This is DIV-022.

Equipment preview follows C2:DD7C and C2:916E. It copies a character sheet,
substitutes the selected item only when the source equip mask allows it,
adds all gear bonuses before the capped stat pass, then applies the menu's
attack formula. These values deliberately use the menu arithmetic: Crono's
Wood Sword displays 8 and the Iron Blade preview 10; Marle with her initial
Ribbon and Bronze Bow displays 8. Mint green numbers indicate an increase,
and rose pink numbers indicate a decrease. Both use the same dark shadow as
white stats for legibility on the eight window designs. Equipped items have
an E marker. Moving the cursor leaves the character sheet and inventory intact.

The field uses native GBA OBJ tiles. The bitmap shop retains only the 24
down-facing menu poses as compact 8bpp ROM images (17,396 bytes), decoded
from the same original assemblies. Each crop retains its signed feet offset
and enough transparent padding to align four screen pixels to one word.
The overlay expands nonzero-pixel masks and copies four pixels per write;
it does not decode OBJ nibbles or call the general pixel writer for each
pixel. Equippable flags are cached with the panel, so idle video frames do
not recompute character equipment. Three per-member timestamps restart the
pose only when its requested animation changes (C2:F66A); moving between
two equippable items preserves the animation phase. The flags and timestamps
use 15 bytes of state, with no new IWRAM code or image buffer.

`tools/build.py` runs `tools/extract_shop_assets.py` to export the
shared rows alongside the shop data. Each row stores its two edges and a
32-pixel repeat of the centre. Settings, maps and shops share an interned
table of these strips. Extraction checks that repeating the centre recovers
every pixel of each dialogue-style window. The table, row references and map
palettes total 219,608 bytes across these menus. The earlier full-screen
shop and bitmap naming images occupied 307,200 bytes each. Native naming
keeps its deduplicated background tiles and discards the bitmap fallback.
The renderer writes into the existing menu cache. Full panels use ARM block
stores to repeat each row's centre. Selection changes restore a description,
count or stat region only when its displayed value changes. Paging or
selling can also refresh the item list.

The first shop VBlank can blank the field while the cache is being built.
The renderer waits for that commit before uploading the page to VRAM. The
mGBA replay measures three PPU frames on entry across all eight themes and
one PPU frame per Up/Down selection with either two or three party members.

The shared button and type pictures take 9,696 bytes. The overlay draws only
what moves by itself: L, R and the party. The marker and Select are part of the
cached picture, redrawn when they change. `shop_revision` counts the changes to
that picture; a VRAM page that already holds the current one gets back only the
banner and the party panel's rows (`shop_copy_page`), not all 160. Largest cycle
counts on window design 8 with three members, of the 280,896 in a frame:

| Update | All drawn by the overlay | Cached marker, Select and rows |
| --- | --- | --- |
| Nothing changes | 142,631 | 84,221 |
| Up/Down | 157,757 | 139,831 |
| Another item type | 164,800 | 146,868 |

The table was measured with the bar of types always up. With descriptions and
the whole stock, on the same design and party with three each of 237
items in the bag, holding Down through the Sell list has 50 late updates in 360,
none longer than two frames; one type at a time had 57 in 353. Turning the
type takes 143,000 cycles as before, and an idle page 88,000.

Written a pixel at a time, the pointing hand cost 28,000 cycles of every frame
and Select 34,000.

C2:DD7C sets animation 0 for the members who cannot equip the item and 0B for
the members who can, with the ordinary down-facing animation column. Frame
positions retain the source feet anchor; drawing does not re-center every
pose. The 56px bottom panel fits Marle's full jumping pose and Robo's poses
that extend below the feet anchor. The current weapon's D1:4B00 palette
colors 13..15 are included. The
source shop's one-SNES-upload-per-frame budget is unnecessary for the GBA's
bitmap overlay; the source animation delays and sequence are retained.

Evidence saved locally in `build/re/shop-ui-rea.json` and
`build/re/shop-stats-rea.json` binds the inspected routines/tables to the
verified USA cartridge SHA256
`06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`.
The C reference was used to locate routines, then ROM bytes were checked
through REA. No source-engine C implementation is carried into the shop.

Verification includes ARM assertions in `tests/test_shop.c`, independent
decoded-asset checks in `tools/checks/test_shop_assets.py`, and controller-driven
theme/trade captures in `tools/checks/shop_route_test.py`.
