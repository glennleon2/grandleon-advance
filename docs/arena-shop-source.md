# Arena shop source bindings

The DS field shop opens at Atel667 file offset `0956` with `C8 0A`.
The overlay 13 initializer is `0213D6A0`. Its stock loader `0213F600`
reads the zero-terminated halfword list at `0214A4B0`: packed items
`4014` through `401B`, then `0000`. These are the eight Arena supplies.

ARM9 `0204038C` returns a six-byte consumable record from `02060110`
using the category-local item index. Overlay 13 `02144924` reads the price
halfword at record offset 2. The source prices are 100, 200, 200, 200,
200, 400, 400 and 500 G. Record flag bytes are all zero.

Buy mode calls `02144CB8`: it reads the global halfword at `1CD`, uses
`0100` when that multiplier is zero, multiplies the price, rounds up to
the next integer after dividing by 256, and caps an overflowing product
at 65,000 G. This affects buying only. Sell mode shifts the unmodified
base price right by one at `02141E8C` and again when limiting the selected
quantity at `02144AF4`. An odd base price therefore sells for its floor
half. The shop gold ceiling at `02144B58` is 9,999,999.

The sell list builder `0213F718` walks native categories 4, 0, 2 and 1:
consumables, weapons, helms and armor. It excludes accessories and key
items. `02144D3C` rejects source records with flag mask 4. The getters for
weapons, armor and helms are `02040348`, `02040358` and `02040368`;
they return eight-byte records and have the same flags and price offsets.
The Angel's Tiara record has flag mask 4, and the six other Arena equipment
prizes are accessories, so all seven prizes are excluded from this shop's
sell list.

`tools/nds_arena.py` records these stock and sale bindings in
`build/generated/nds/arena-decoding.json`. It uses the existing native-item
to DS guide mapping for sale records, retains the original record hex and
addresses, and emits `ct_arena_supply_prices` and
`ct_arena_shop_sell_prices` through the existing route asset build. The
sale table uses `FFFF` for unmapped or excluded items. A zero sale price
is valid: native weapons 73 and 74 have source base price 1.

The source assertions verify exact stock, record-byte provenance, every
mapped price and flag, and rejection of changed stock. The input ARM9
and overlay identities are checked by the existing Arena extraction.
These are static source bindings; they do not establish an executed shop
route, save persistence or display behavior.

Focused REA observations are retained in
`build/re/nds/arena-shop-rea-evidence.json`. The stock, category, price
and flag instruction observation is
`ev_681d4287d43981e0e26020a79dd291392f8fb101037a7f125e8309d9b89f211e`.
Generated Ghidra pseudocode
and disassembly are in `arena-shop-field-thumb.txt`,
`arena-shop-overlay.txt`, `arena-shop-item-rules.txt` and
`arena-shop-prices.txt` in the same directory. Their recovered jump-table
body ranges can be incomplete; the complete overlay disassembly and
focused REA instructions establish the category cases above.

## GBA integration

Atel667's shop call uses the ordinary field shop host, renderer, framed panels,
party previews, item types, quantities, messages and transaction sounds
([shop-ui.md](shop-ui.md)). The supplies are consumables. Source supply IDs
remain halfwords throughout the shared list, so `4014` cannot alias native item
`14`. Names, descriptions and owned counts resolve the stable's supply stacks.
The source category/flag filters apply only to this Arena catalog. Original
shops retain their SNES catalog, prices and sale rounding.

Purchases register Item Encyclopedia discovery. Supply counts remain in the
existing stable record. Successful Arena trades mark gold, inventory and guide
changes for the existing title journal merge. Entering through the title keeps
the committed story location, clock and flags. No additional persistent record,
expanded asset buffer or scene format is introduced.

The renderer includes the existing transaction serial in its shop cache key.
This refreshes the sale list when an item is removed for zero gold. The shared
stack-local item list grows from 256 to 512 bytes; no static RAM array is added.
The eight base prices and 256 native sale entries occupy 528 directly readable
cartridge bytes. They use the existing Arena generator in `dream_routes.py`;
there is no additional build step.

`tools/checks/arena_shop_route_test.py` enters through the title with the adopted Arena
fixture, opens the merchant with controller input, buys Slops, rejects an
unaffordable supply, switches to Sell, sells one Slops, leaves with B and saves
through the normal journal. Cold Continue restores 350 G and all eight settled
supply counts. The replay verifies that the saved story metadata and every
story flag match the original committed record. Its additional isolated save
fixture tests zero-price sales and excluded sale items; it changes serialized
bag/supply bytes and recomputes the checksum before boot, without live-state
patches.

The merchant replay passes 12 checks. A 120-update idle shop sample measures
122,608 median and 122,628 peak render cycles. Its source-price tables match
all 264 linked halfwords byte for byte (`shop-linked-data-verification.json`).
The ordinary shop controller and source-payload Python checks pass as well.

The full ARM cartridge passes 494,114 assertions, including stack capacity,
insufficient funds, gold ceiling, unavailable stock, source sale rounding,
discovery registration and a title-origin save/Continue round trip. The
playable cartridge passes all 663 checkpoint checks; all 106 captured frames
match a control with the earlier shop and text catalog and the same other
source files. The linked increase is 8,896 bytes, with unchanged static EWRAM
and IWRAM.
