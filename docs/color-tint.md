# Colour tints and battle pans

Two shared systems, used by every fight, enemy and effect. A new effect or map
needs no new code to get them. To check one, use the tools at the end.

## Why a tint needs more than BLDY

The SNES adds or subtracts a fixed colour, COLDATA, per channel. CGADSUB picks
the layers, CGWSEL picks when, and the two PPU windows can clip it. The GBA has
one blend unit per frame and its fade (BLDY) only moves toward white or black.
That loses every hue, so an earlier version reduced a yellow tint to white.

Formula from the [GBATEK-style register notes](https://docs.rs/gba-hal/latest/gba_hal/data/struct.BlendAlpha.html):
alpha blending computes `min(31, A*EVA/16 + B*EVB/16)` per channel. At EVA = EVB =
16 this is a saturating add, which is exactly SNES addition when A is a solid
colour. The [Butano docs](https://gvaliente.github.io/butano/namespacebn_1_1blending.html)
confirm that hardware fades are limited to black or white. Windows gate each
layer and the colour effect per region
([window and blending notes](https://raddad772.github.io/2025/01/02/notes-on-GBA-PPU-windows-and-blending.html)).

## The three paths

`color_tint_plan()` in `src/field/color_tint.c` reads the registers and picks one.

| Path | When | How | Accuracy |
| --- | --- | --- | --- |
| Palette | The colour applies everywhere (CGWSEL bits 4-5 = 0) | Each channel's 32-entry curve bakes into the targeted palettes. HUD and face rows are never touched. | Exact, add, subtract and half |
| Layer | Clipped by a window, adding | A GBA layer filled with one tile, colour = COLDATA, blended 16/16 (8/8 for half) and enabled only inside the window's region | Exact, per channel |
| Layer, fitted | Clipped by a window, subtracting | The same layer, its colour and EVB fitted to the SNES result (below) | Hue kept, contrast approximate |
| BLDY | Subtracting inside a window on the Magus stage | Darkens by the strongest channel inside the window | Hue lost |

### Subtraction as a fitted blend

The GBA blend cannot subtract: with the solid layer as first target it gives
`min(31, (EVA*T + EVB*x) >> 4)` per channel, an offset that is never negative
([GBATEK, colour special effects](https://problemkaputt.de/gbatek.htm#lcdiocolorspecialeffects);
[Tonc, graphic effects](https://www.coranac.com/tonc/text/gfx.htm)). `color_tint_layer()`
keeps EVA at 16, so T is a whole 0-31 offset, and fits one EVB and a T per channel to
the SNES curve `max(0, x - c)` by least squares over the colours the field's layers
show (their ring palette rows). The channel that loses most falls furthest, so the hue
survives where BLDY, which darkens every channel by the strongest one, greys it.
Addition and half addition need no fit: 16/16 and 8/8 are exact.

Over the Giga Mutant room's 120 field colours (rows 0-6 and 15 at the boss checkpoint),
RMS error per channel in 5-bit units:

| FE colour | Fitted EVB, T (R, G, B) | Fitted | BLDY |
| --- | --- | --- | --- |
| -R31 | 9, (0, 4, 4) | 5.09 | 10.52 |
| -G31 | 9, (4, 0, 4) | 5.12 | 10.33 |
| -B31 | 7, (5, 5, 0) | 5.24 | 10.17 |
| -RG31 | 3, (0, 0, 8) | 4.63 | 7.55 |
| -B15 | 11, (3, 3, 0) | 4.06 | 5.13 |
| -RGB8 | 10, (0, 0, 0) | 2.24 | 3.54 |

The fit runs once per colour and room (`fx_tint_blend_fit()`), with about 300 bytes of
stack. The stage's backdrop stand-in can only add, so a subtraction there keeps BLDY.
No battle effect in the census subtracts inside a window today; the field uses the fit
only as the fallback described under Field events.

The subscreen rule follows the SNES: with CGWSEL asking for the subscreen but TS
empty, COLDATA is still what gets added, and half does not apply.

The layer path needs a BG. A map with three or fewer GBA layers has GBA layer 3 free for
the tint. An effect's BG3 graphics take the highest layer that neither the field nor the
tint uses (`fx_bg_free_layer()`), so a one- or two-layer room shows a tint and BG3
graphics together (Lightning II) without lending anything. A
four-layer map (381 of 479 maps) lends a field layer, both for the tint layer and for
a battle BG3 effect that finds no spare layer.

### Room lights beside an effect

86 rooms with fights keep a light or fog on SNES BG3, which is a GBA layer of its own.
`src/render/render_effect_lights.inc` keeps it on:

- With no picture on screen, the light stays with the room's own blend, whatever the effect.
- While a picture shows, two field layers of one depth merge, as below, and the picture takes
  the layer that frees. The light keeps its own. Both add at 16/16 to what is under them.
  The hardware blends only the two topmost layers, so where a picture crosses the light it
  adds to the light, and the room behind that spot is not seen.
- A tint alone can use the same loan. Inside the tint window the GBA blends the tint
  with the scene. Outside, the window hides the tint and leaves colour math on for the
  room. Masking the foreground light inside prevents a light plus a solid tint tile
  from hiding the scenery. This requires matching blend coefficients and a spare or
  mergeable layer.
- `fx_lights_keep()` leaves the layer free for programs needing both a picture and a
  tint, pictures that usually blend at half strength or inverted, and foreground fog
  that uses 8/8 instead of 16/16.
- When the picture is opaque, the room keeps all its original blend targets except
  the borrowed plane. An additive picture needs every plane as a second target.
  Only the lowest floor can safely add water in that case (`fx_layer_over_light()`).
  Otherwise the upper bank could add the rock underneath it.
- The light hides no sprite, so the test for scenery in front of a sprite
  (`fx_obj_behind_field()`) leaves its layer out. That scan had cost 23,000 cycles a frame.

#### Heckran Cave riverbed

The SNES room data for 48 and 49 enables BG1 and BG2 on the main screen, BG3 on
the sub screen and addition on BG2 (TM 03, TS 04, CGADSUB 02). The boss room
47 uses 42 instead, with half addition. The battle presentation follows DIV-035.

Lightning II needs a picture and a tint together. In rooms 48 and 49 the field
and the battle pair tables leave BG palette row 14 free. At effect setup
`fx_river_palette()` adds the mean of two cycling water colours (CGRAM 17 and 18)
to a copy of rock row 2. The original wet and dry rocks share 13 colour indices.
The water map distinguishes them. In scene 48 only 28 of the 1,249 overlapping
floor cells have a metatile quadrant used exclusively under water.

While building or extending the merged floor, `fx_river_cells()` selects row 14
where the water ring has a tile and the merged cell uses rock row 2. The original
maps stay intact. A tint that outlasts the picture keeps the merged floor to avoid
a flash at either end. The stand-in has no shimmer and follows 8-pixel cell edges
at the banks. It needs no new tile graphics, map buffer or raster interrupt.

The native-allocation battle lab in scene 48 used camera (112, 768) and the
usual formation translated by that offset. The five actions below ran in order.
Cycles include interrupts. The additional work fits the 280,896-cycle frame.

| Player action | Median before | Median after | Peak before | Peak after |
| --- | ---: | ---: | ---: | ---: |
| Fire Whirl (3C) | 111,832.5 | 116,018.5 | 209,616 | 188,447 |
| 37 | 119,429 | 123,053 | 183,538 | 173,039 |
| 2F | 118,481 | 118,167 | 195,852 | 196,129 |
| Lightning (03) | 110,401.5 | 110,447.5 | 193,178 | 193,431 |
| Lightning II (05) | 100,399 | 101,135.5 | 198,043 | 202,593 |

A wider 30-action sample in the same view completed 14,938 commits with no
late or over-budget frame. Its peak was 246,731 cycles. These measurements
cover a synthetic formation, so other encounters can have different peaks.

The debug cartridge grows by 584 bytes to 33,542,060 bytes. Linked EWRAM
(0x3FE30) and IWRAM (0x77C0) are unchanged. The checkpoint route passes 804
checks and all 130 captures match the control byte for byte.

#### Moving a merged map

A pan does not merge the whole view again: `fx_loan_pan()` copies the finished map and merges
the columns and rows that came into view. The bounds include the cells that a shake shows.

A shake swings the view over the same edge strips again and again. `shake_cells` records
which cells each map ring already holds, so a strip is drawn and merged once and stays while
it fits the 32-cell ring, also when the arena moves during the shake (Falcon Strike). Drawing
the strips had cost 44,000 cycles on every swing, and merging them about 20,000 more.

The inverted domes (effects 21, 38 and 81) need the arena's mean colour on every frame.
`fx_scene_read()` keeps the palette entry of its 64 points while no map, scroll or tile
changes, and `fx_half_difference()` works on three channels at once. This took the
frame's drawing from 132,000 to 111,000 cycles in Omega Flare, with the same colours.

The following measurements predate the windowed tint and riverbed changes.

| Battle lab, all 372 effects | Light on | Late pictures |
| --- | --- | --- |
| Cathedral hall (131) | 96% of effect time | 0 |
| Cathedral hall (129) | 96% | 0 |
| Prison (71) | 96% | 0 |
| Yakra's room (198) | 96% | 0 |
| Golem's room (332) | 96% | 0 |
| Heckran's room (47) | 96% | 0 |

Eight heavy effects in each of the 86 rooms: 56 rooms keep the light for 89-98% of the time.
The 28 rooms of half-strength fog keep it for 58%, outside pictures. The Magus stage and the
cutscene room 467 are apart. 85 rooms show no late picture; room
151, near the frame's limit whatever the lights do, has one. Of 115,000 merged cells checked in 57 rooms with
Falcon Strike, 630 took the nearest colours of a palette row and the rest were exact.

### Lending a field layer without losing it

On the SNES these effects leave BG1 and BG2 alone, so every field cell keeps its
place, in front of or behind the actors. `fx_field_loans()` keeps that: the lent
layer's cells are merged into a receiving field layer through a spare screen block,
while the field's own map rings stay intact for when the effect ends. A receiver must
draw at the lent layer's GBA priority, scroll with it, and have no other layer of that
priority between the two, so a merged cell stands exactly where it stood against the
actors. (Merging across priorities would move a cell past the actors: at Mystic Mts,
Fire Whirl's tint lent the SNES BG2 high rocks to BG2 low, and Crono, an OBJ of
priority 2, drew over rocks that cover him on the SNES.) Where both layers fill a visible cell,
`fx_composite()` writes a tile with the front cell's pixels over the back's, in a
palette row that holds every colour it shows (the front cell's, the back's, or any
other, matched by value). Both loans share one pool (`fx_pool`) of up to 128 composites,
in the spare tiles between the map's last tile and the lowest screen block in use. When
there are fewer tiles than pairs, or no row holds all the colours, see
[Prepared tile pairs](#prepared-tile-pairs).

`fx_loan_pick()` lends a layer that has such a receiver, then the one that shares
fewest visible cells with its receiver, then the one with fewest cells. Of the 381
four-layer maps, 369 have a layer pair of one priority with no other between. The
other 12 merge into a receiver at another priority that scrolls with the lent layer:
the cells stay on screen, but move in front of or behind the actors while the effect
runs. At Mystic Mts Fire Whirl lends BG2 high (20 visible cells) to BG1 high;
the 14 cells both fill become composites.

The tint layer's own map takes screen block 15. Each merged map takes the next free
block below it (15, 14, 13, ...), a block being free when the map's tiles end below
it. Original fields use at most 893 tiles, leaving blocks 15 and 14 free.
The DS Mount Emerald fields use 910 and 912 tiles, so block 14 overlaps field
graphics. Dense battle loans borrow physical field-map rings instead, keeping
the source maps in existing scratch and leaving spare tile slots for composites
([dense-field effects](battle-pressure.md)).
`tools/checks/test_battle_layer_preservation.py` checks every merge cell by cell and every
composite pixel by pixel. The Magus stage lends no field layer, so `field_registers()` does
not call the loans there: measured with `tools/checks/stage_pacing.py` over 4,000 frames, its
late frames, lost VBlanks and stack depth equal those without the loans.

Each screen block a loan takes lies over 64 field tiles, so tile pressure removes
the blocks in a fixed order: above 832 tiles there is no tint loan (screen 13), above
896 no BG3 loan (screen 14), and above 960 no tint map on screen 15. The battle lab's
BG tiles field reserves 1024, 960, 896 or 832 tiles to exercise each step
(`docs/battle-lab.md`). Above 960, the tint map moves to the effect BG3's screen 24 on
a layer the fight already hides, while the program shows no BG3 sheets
(`ct_battle_fx_bg3_sheets`) and queues no map blocks; `battle_script_bg3` clears that
screen when a new effect starts, so the map is refilled under each new effect key.
A program that also uses BG3 sheets keeps screens 24-27. Its tint instead borrows
its host layer's physical map ring in screens 28-31. `field_screen()` redirects
reads and streaming writes for a borrowed ring to the existing, unused battle-time
field-wave scratch. A merged layer loan can similarly reuse a physical field ring.
The original tile graphics, palette choices, scroll and layer priorities stay in
place; no field tile is allocated or overwritten for these maps.

The scratch holds at most four original 2 KiB rings and one constant 2 KiB tint
map, within the field raster's existing allocation. The tint map and merged maps
are queued for VBlank: writing a borrowed map immediately would expose tint-map
entries to the previous frame's field graphics for one frame. When a ring is
released, its current source map is restored at VBlank. Field-wave/RGB caches are
invalidated when their scratch is taken. No new expanded-data buffer is allocated.

No original room passes 960 tiles, but the exhausted lab fixture does. All 15
player actions and eight enemy techs that use a windowed tint match native
allocation on every pixel, including programs with BG3 sheets. All 116 player
actions and 256 enemy tech IDs now pass the same exact comparison for 126,576
updates, including eight idle updates per action to cover map restoration.

The eleven remaining picture-only differences were delayed HBlank writes during
foreground DMA. Ordinary battles extend the existing DMA3 scroll stream to
scroll-only effects and keep foreground copies interruptible while a scroll or
palette IRQ runs. Window DMA0, palette choices, source wave values and animation
programs are unchanged. The all-enemy/boss attack comparison also passes. See
`docs/battle-lab.md` for the allocation, layer and sprite checks; this is parity
between GBA allocations, not an additional SNES timing claim.

Against the matched partial-fix control, this extension adds 592 cartridge bytes;
EWRAM and allocated IWRAM are unchanged. The render work overlay grows from 1,640
to 1,656 bytes, below the existing 1,760-byte maximum work bank. Full-pressure
Electrocute's median update cost changes from 95,437 to 95,569 cycles and its peak
from 226,216 to 226,327. Fire Whirl's median changes from 113,988.5 to 114,127.5
and its peak from 218,668 to 218,767. These are native ARM measurements against
the same three-case control route, not a SNES timing comparison. The checkpoint
replay's 106 captures remain pixel-identical to the matched control.

The colour lives in CGRAM 23. Actors the math excludes (CGADSUB bit 4 clear) step in
front of the layer, except an actor that a field layer drawn in front of it covers
(`fx_obj_behind_field()`): that one keeps its priority, staying behind the cell as on
the SNES, and takes the tint.

A composite is made only where the back cell shows through: a front tile with no
transparent pixel (an 8-word zero-nibble test) or no back pixel under its transparent
ones keeps the front entry and takes no slot. At the
Cathedral (Yakra checkpoint) X Strike lends BG2 to BG2 low with 294 visible shared
cells and 136 distinct pairs: before, the 48 slots filled with fully covered pairs and
10 wall-corner cells lost their back tile (black notches); now 4 composites are made
and no cell is lost. The screen blocks and composites start above the field's tiles
and above any private slot its tile animations write (`fx_field_tiles()`).

### Prepared tile pairs

Two layers that can merge scroll together, so the pairs of map entries that overlap in
a room are fixed. `tools/effect_pair_tables.py` finds them at build time for the 128
fight rooms of three or four layers that have any, and writes `build/generated/effect_pair_assets.c`
(`src/field/effect_pairs.h`). For each pair it stores:

- the palette row: one that holds every colour, or else the row with the smallest total
  squared colour error over the pixels shown. Row 8's upper half and row 1 from colour 7 on
  change during effects, so a cell from another row is never matched to them. A colour
  the room cycles equals only the entries that follow it, whatever value it starts from,
  and no other colour is matched to one that cycles;
- where each source row's colours lie in that row;
- the pair's rank by how much its back cell shows. Dark cells and cells with few
  visible pixels rank lowest.

The table also lists colours to add. CGRAM's 128 background colours fill rows 0 to 7, and
most fight rooms leave entries of rows 8 to 15 that no tile draws with. The tool fills
those with the colours that leave the least squared colour error over all pairs (`ColourPlan`):
it fills each row greedily, then trades single colours while that helps. A pair counts
once for each cell it fills in the room and eight times more for each it fills in the
opening view of a fight, found from where the event program places its enemies. Rooms of
one map pool their fights, so they share a table. Each colour is stored as a
(palette entry, field colour) pair. `fx_pair_colours_show()` sets them when a fight or a
field tint layer starts, and `fx_pair_colours_follow()` copies them again when their field
colour changes, so they follow cycled and scripted colours. Of the 9,774 stored pairs,
6,974 have an exact row.

A model of 738 fight views, with both layers borrowed wherever the room needs it, finds
no cell lost or dropped. Seeking the most exact pairs, equally over the whole map, left
2,120 pixels in those views with a channel at least 4 of 31 off, and 529 at least 6 off.
Seeking the least squared error, weighted to them, leaves 805 and 158. The most in one
view is 155 pixels at least 4 off, under half a percent of the screen.

`fx_composite()` looks the pair up and writes the tile in one pass. When a view needs
more composites than there are spare tiles, `fx_loan_rank()` keeps the highest-ranked
pairs, and the cells that lose their back tile are the least visible ones. The choice is
made once, when the loan starts, so cells do not come and go as the camera moves. A pair
that only a script's map edit creates has no prepared value; `fx_composite_search()`
finds its row at run time, in the front cell's row when none is exact.

A model of the 192 fight rooms compares this with taking pairs in map order and always
approximating in the front cell's row. Where an effect needs both layers, the summed
colour error falls from 862,074 to 500,215 (42 percent) and dropped cells go from 609 to
598: the same tiles are spent on more visible cells. Where it needs one, no cell is
dropped either way and the error falls from 43,508 to 24,721.

Lightning II, highest cycles in one update, before and after:

| Encounter | Field layers | No tables | Tables | Tables and early loans |
| --- | ---: | ---: | ---: | ---: |
| Queen Zeal | 1 | 192,257 | 176,552 | 177,296 |
| Lavos Core | 1 | 166,328 | 153,926 | 155,327 |
| Lavos, inner | 2 | 1,730,794 | 155,890 | 156,027 |
| Zombor | 3 | 1,661,575 | 1,175,239 | 232,376 |
| Dalton | 4 | 1,443,640 | 887,041 | 190,388 |
| Giga Mutant | 4 | 613,732 | 584,946 | 161,831 |
| Terra Mutant | 4 | 246,556 | 247,814 | 167,906 |

Without the tables, the one-layer rooms lent their only layer and showed a black
background. `tools/checks/test_effect_pair_tables.py` checks the tables against the room maps
and palettes.

### Loans prepared ahead

Every effect loads for at least 50 frames before it shows BG3 graphics or a tint layer.
`fx_prepare_loans()` uses the spare scanlines of those frames to choose the coming loans
and build their maps and composites, a few cells at a time while 104 scanlines remain. The
frame that starts the loan then only queues a finished map. `fx_effect_layers()` holds
which layers an effect borrows, whether both show at once and which comes first. Nothing on
screen changes meanwhile: new composites are in no visible map. A map edit
starts the map again. A pan only marks the finished rows it uncovers cells in
(`FxLoan.again`, `again_in`) for another merge of those cells, so a camera that moves up to
the hit does not undo the work, and earlier views' composites go only once the pool is full. A loan that is not ready
when its effect shows is finished on that frame: with every pan starting over, that had
taken up to 603,000 cycles in Golem's room (332). With 48 composites a loan, Zombor's sea dropped out behind the bridge; the shared
pool holds the 98 its view needs.

A new composite had cost about 5,300 cycles to draw from the cartridge, so a wall row of 30
that a pan uncovers while the picture shows took 200,000 cycles in one frame.
`fx_composite_pixels()`, `fx_entry_row()`, `fx_tile_opaque()` and the pair search now run from
the `.work_render` bank, and `fx_composite()` from `.fast_field`. `fx_loan_pick()` and
`fx_loan_receiver()`, which run seldom, went to the cartridge for it, and a pan merges its
strips into the page in place. The worst frame of enemy tech 109 in Golem's room fell from
351,000 to 259,000 cycles.

`fx_layer_cells()` counts the occupied cells of each layer. A full count packs a map word in
four operations, and a pan reads only the cells it uncovers. A picture that starts while the
camera moves had spent 44,000 cycles on these counts; its heaviest frame in room 291 fell from
380,000 to 278,000.

When an animation replaces field tiles, `fx_pool_refresh()` draws the composites made from
them again in spare scanlines, starting the frame after the upload. Composites that are
not on screen yet wait until the coming map is merged.

Lightning II at the eleven boss checkpoints, Fire Whirl at Mystic Mts, the 372 player
and enemy actions of the battle lab and sixteen recorded tech fixtures have no more late
updates than a build of the same sources without the early loans. Both builds miss the
first update of Delta Force at Lavos Core and Lavos, and three updates of Luminaire at
Son of Sun: its first, and two that a long audio interrupt lands on.

**Known limits.** Layers that scroll apart are not merged; a lent layer with no
receiver loses its cells for the effect. On the 12 maps without a receiver of the same
priority, actors can pass in front of or behind the moved cells. An animated tile in a
composite changes at least a frame after the same tile elsewhere. A pair with no exact
row still shows its nearest colours: 2,800 of the 9,774.
An excluded actor behind a field cell is tinted, in battle and under the field tint
layer. A BG3 layer
that CGWSEL adds to the screen (CGADSUB bit 2 with bit 1 of CGWSEL) holds the one
blend unit, so a fixed colour in that state goes unshown. A map with a tint that
targets only some layers tints all of them inside the window, since the layer sits
over everything but the HUD; the field tint layer is not used for such a window, and
the palette-copy and 8bpp paths keep it exact. Under a brightness below 15 the field
tint layer's colour fades with the palettes, so a sum that saturates on the SNES before
the fade can come out brighter on the GBA during the fade.

## BG3 added through the sub screen

Some effects put BG3 on the sub screen and add it to lit BG1/BG2 (TS bit 2, CGWSEL
bit 1, CGADSUB bits 0-1, BG3 itself not a math target). X Strike (effect 46: TS 04,
CGWSEL 02, CGADSUB 03, TM 17) is one of 16 such effects in D1:6240. BG3 on the main
screen sits behind the arena there, so the SNES shows arena + BG3: a translucent red
cross that vanishes as its colour record fades it to black. `fx_bg_added()` sends
this form down the same path as CGADSUB bit 2: BG3's layer as first target, 16/16
alpha over the rest (8/8 for half). Before, BG3 drew solid in front. Where the sub
screen is transparent the SNES adds COLDATA instead (X Strike's 16-frame white flash
from program 41); TS has no BG1/BG2/OBJ, so `color_tint_plan()` already folds that into
the field palettes, and the flash and the translucent cross show together. Inside the
cross the flash frames add the fixed colour as well as BG3, which the SNES does not.

## Hit flashes

Script op 69 (C1/5DDC) picks a row of D1:4D90: colours 1-12 from the row, 13-15
white. Row 0 is the white hit flash. The others include tinted and black flashes,
which the port used to draw white. `color_tint_flash()` reads the ROM's row.

A body drawn on the arena has no OBJ palette. For the fights of arena kind `$99D2` and a
target flagged in its E4:F600 record (byte 4, bit 2), C1/5DDC also repeats the row's
twelve colours over background colours `$99D3`-127, op 6B turns each palette row by one
colour a step (CF/E602), and op 6A restores them (C1/5E8B). The port does this for
the Guardian, the Black and Rust Tyrannos, Giga Gaia and Lavos's inner body:
`battle_body_flash()` finds the flash and its first colour, `color_tint_body_flash()` makes
the colours and `battle_body_flash_show()` puts them in place. While they show,
`background_palette()` leaves those colours alone; Giga Gaia's and Lavos's are owned by
their scripts and would come back at once. Fire Whirl's red circle stays in front of the
body ([DIV-041](source-divergences.md#div-041-fire-whirls-circle-over-a-boss-on-the-arena)).

The row follows the tech: white for blows and most others, pale yellow for Lightning, gold
for fire, blue for ice and water, violet for Dark Bomb.

## Program fades across a re-arm

Battle effect programs darken or lighten palette pages with the FD/E39C colour
records. Op 80 stages two new records that CD/0C69 copies over records 8 and 9.
Arming writes no colour: the SNES page keeps the colours the old record last
wrote until the new record's first step. The port used to drop the old factor at
the copy, so Fire Whirl at Yakra showed the field at full brightness for two
frames (564 and 565 of the action) between its dark phase and its fade back.
`CtBattleProgram.page` keeps the writes themselves, apart from the records that
made them, so arming changes nothing on screen; a colour shows the newest write
over it (`battle_program_fades`). Test: `tests/test_battle_script.c`, CD/0C69.

## Field events

FE polygons and FF97/98 circles share the field colour-window renderer. A
fixed-only window can use spare GBA BG layers and palette rows. Each copy shares
the original layer's tiles, animation and scroll, and the aperture selects which
palette is visible. Add and subtract use the same saturating per-channel curve.
Whole-screen apertures can update unshared rows in place.

The original PPU applies OBJ colour math only to palettes 4–7. Native fixed
colour windows use the source palette slot for explicit assignments and active
party members. A covered piece switches to a tinted palette row. A crossing
piece uses an 8bpp tile copy so its opaque pixels can select either palette row
while keeping its OAM entry and priority. The fixed-colour sprite path needs
full field brightness, one spare palette row per tinted source, and room in
the 64-tile OBJ scratch area for each crossing piece. It keeps the original
art if those resources are unavailable. Ordinary NPC palettes use virtual rows,
so the original allocator's dynamic use of slot 4 is outside this path.

The per-pixel field path keeps separate main and sub stacks. An opaque
subscreen index uses its CGRAM color, even when that color is black. A
transparent index uses the fixed RGB at full strength. With a real subscreen
pixel, half-add shifts the sum before saturation. A plane on both screens can
contribute its own pixel as the second operand.

The renderer expands affected background tiles to 8bpp, preserving their
original hardware priorities. When the original palette rows can stay
resident, HBlank DMA selects the expanded maps only on aperture scanlines.
Unchanged tile and window variants can be reused between field visits. Mixed
sprite pieces use the same operand selection and their existing OAM slots.
If the scene exceeds the temporary tile or palette budget, the renderer can
still use native alpha or brightness where those represent part of the effect.

**A sub screen that repeats the main screen.** When the sub screen holds no plane
the main screen lacks, the OBJs it holds are also on the main screen, and every
main-only plane is empty under the window, each visible pixel's sub-screen
operand is the pixel itself (both screens use the same layer priorities). Scene
367's Epoch lift-off is the case: main BG1-3 and OBJ, sub BG1-2 and OBJ, add.
`field_rgb_self_operand` detects it. The mixed colour is then a function of the
palette entry alone, kept per entry in `translated` like a fixed-colour tint, and
the OBJ pieces mix with their own colours. No per-pixel OBJ operand search runs,
so the maps stay cacheable while the OBJs move.

**A scroll keeps the atlas.** The 8bpp tiles are keyed by content (whole cells by
map entry, edge cells by their pixels), not by screen position. When only the
scroll changed since the last build, the atlas, its variants and its colours are
kept and only the maps are rebuilt; window-edge cells are recomputed because the
aperture moved across them.

Measured in the lift-off (the cell save, rom built from this tree): before, 81
updates took 23-42 million cycles each (about 100 video frames an update, about
four minutes that looked frozen). With both changes the worst update is 22 video
frames; 59 updates still take 10-22 frames (1.5-3.6 million cycles), all in
`field_rgb_maps` rebuilding a window about 240x100 pixels each update as it
grows and then fades. See `bug-ledger.md`.

### Field colour windows as a tint layer

FE quads (253 encoded uses) and FF97/98 circles with no sub screen add COLDATA to
every targeted pixel inside the window. The earlier paths either copy the targeted
layers with tinted palette rows (a spare GBA layer per copy, which a four-layer room
lacks) or rebuild the targeted layers as 8bpp tiles with every edge cell expanded per
pixel (`field_rgb.inc`). The 8bpp path is exact, but the window moves every frame, so
its edge cells were rebuilt every frame from ROM: 0.7-2.0M cycles, up to seven frames'
work for one frame.

`field_tint_layer_wanted()` now sends such a window to the battle tint layer: the solid
one-tile layer in CGRAM 23, on top at priority 0, blended 16/16 over everything
beneath, shown only inside the window by WIN0, whose per-line spans HBlank DMA already
streams ([Tonc, DMA](https://www.coranac.com/tonc/text/dma.htm);
[Tonc, windows](https://www.coranac.com/tonc/text/gfx.htm)). A four-layer room lends a
layer through `fx_field_loans()` as a fight does. The layer is taken only where it is
exact:

- every field layer (both planes of a merged one) is a CGADSUB target;
- no field layer draws at GBA priority 0, so the tint is in front of all of them;
- the backdrop is a target, or no screen cell leaves it showing
  (`field_backdrop_shows()`, checked again only when the room, a ring or a scroll
  changes; transparent pixels inside tiles are not counted);
- in a four-layer room, the lent layer has a receiver of the same priority and scroll.

Otherwise the earlier paths run as before.

OBJs. The layer would colour every OBJ under it; the SNES colours only OBJ palettes
4-7, and only when CGADSUB and TM name OBJs. `field_tint_layer_objects()` lifts the
others in the window to priority 0, in front of the layer, unless a field cell drawn in
front covers them (they keep their place and take the colour, as in battle). A tinted
OBJ stays under the layer, except where it overlaps a lifted OBJ later in OAM, which
the SNES draws behind it: then it is lifted too and coloured through its palette row by
`field_tint_objects()`, the pass the palette-copy path already used. At Terra Mutant's
entrance the boss's pieces are lifted, and Crono, earlier in OAM, is lifted with them
where he overlaps its legs.

A subtracting window still goes to the exact palette-copy and 8bpp paths. Only when
neither takes a lit window does it fall to the layer with the fitted blend, from the
next frame until the colour changes or the window ends (`field_tint_fallback_key`).

Measured on the boss checkpoints (`render_frame` cycles while the window is lit; a
frame is 280,896):

| Checkpoint (FE colour) | Before: median, frames over 250k | After: median, frames over 250k |
| --- | --- | --- |
| Terra Mutant (+RG16) | 736k, most; peak 1.79M | 130k, none; peak 249k |
| Mother Brain (+RG8) | 285k, 1,561 of 1,967 | 178k, 1 (the window's first frame) |
| Lavos Spawn (+RB16) | 189k, 67 | 78k, none |
| Queen Zeal (+B) | 162k, none | 92k, none |
| Giga Mutant (-R31 and others) | 225k, 157 | unchanged: subtraction keeps the exact paths |

At Terra Mutant 490 game loops took 2,147 VBlanks before and 714 after. Before the
window opens the room takes 44k cycles a frame; the window adds the FE polygon walk
(`field_quad_build`, about 30k, unchanged; `optimize("O2")` on it saved about 1k, so
it was not added) and the OBJ pass. The new code is about 2 KiB of ROM and 20 bytes of
RAM; nothing new runs from IWRAM.

Every captured frame of the four additive checkpoints equals the 8bpp path's pixel for
pixel, except the window's first frame, where the 8bpp path had not yet tinted BG3
(Mother Brain frame 233) and now matches the frames after it. Against the SNES oracle
(`late-omen-terramutant.ctm`: FE lit from frame 3679 to 4335 in scene 325, COLDATA
$70, CGADSUB $17), 93.7% of the GBA's window pixels (R and G at least 16) have a colour
the SNES shows inside its window, the same share as the 8bpp path; the rest are other
phases of the room's palette cycle.

Techniques considered and not used:

- A semi-transparent OBJ (OBJ mode 1) as the solid layer needs no BG, but a window
  enables or hides the whole OBJ layer: hiding it outside the window hides the actors
  there, and with colour effects off a semi-transparent OBJ draws opaque
  ([GBATEK, OBJ attributes](https://problemkaputt.de/gbatek.htm#lcdobjoamattributes)).
- Per-scanline palette or BLDALPHA changes through HBlank DMA cannot clip a polygon's
  left and right edges, which change within a line.
- Copies of each layer with tinted palette rows, swapped in by the window, remain the
  first choice where spare layers exist (`field_tint_backgrounds()`).

## The room's BG3 in fights

A fight gives SNES BG3 to the battle windows' text and to the effect programs'
BG3 (CD/0F8F). With snes9x's BG3 turned off in the Heckran movie
(`battle-heckran.ctm`), the battle text vanishes, so in a fight none of the
room's own BG3 is on screen. The port kept it: Krawlie's room (scene 341) shows
two candle glows on BG3 in CGRAM 25-27, the colours CD/1004 overwrites for each
effect. About 200 rooms have a GBA layer that holds only the room's BG3: candle
glows, altar light, fog. The GBA draws its battle windows elsewhere, so the layer
stays on in a fight ([DIV-035](source-divergences.md#div-035-room-lights-and-fogs-stay-on-in-fights)).
`room_bg3_shown()` takes it off the screen and out of BLDCNT only while an effect
needs BG3 or the tint, and only such an effect loads those colours.
`fx_loan_choose()` lends the layer first to an effect's BG3 or tint, with no cells to
merge. A GBA layer that merges BG3 with BG1 or BG2 cannot be split and stays. The
Magus stage keeps its own layers.

## Effect COLDATA bands

Aura Whirl's rings are filled with blue, green and red bands on the SNES:
CD/2D4A's per-line COLDATA table added to BG3, whose colours there are black.
The port drew this table only for Frog Squash, so the rings were black. The
table is now drawn for every program that starts it on a fixed-colour BG3
(docs/battle-scripts.md lists them). Three details follow the ROM:

- BG3's colours move with the effect to the private bank at
  `VIDEO_TINT_FIRST`, seeded from CGRAM 24-31 (Aura Whirl loads no palette ids,
  so the room's colours show) and restored when the effect ends.
- A colour record fades that bank word by word, only where its CGRAM range
  covers 24-31. Aura Whirl's purple record covers 16-24, so the bands stay pure.
- BG3 with bands is not alpha-blended (`fx_bg_registers` clears it before the
  window raster takes BLDCNT).

Cost. DMA0 streams either a register raster or a palette raster. With both (Aura
Whirl's rings are a window raster), the HBlank interrupt writes the palette rows:
`src/core/irq.s` tests the HBlank and VCount bits and calls `platform_hblank` in ROM
(about 32 bytes of IWRAM; 24 remain). The VCount interrupt at line 0 arms the
HBlank one, which disarms itself after line 159, so the 68 VBlank lines cost
nothing; both may preempt the VBlank work. In that mode the interrupt reads the
rows as a ring of the 96 band rows, expanded once for BG3's colours
(`fx_band_ring`); each frame only names line 0's band. The ring and the page below
share one builder: `fx_band_colours` expands the 48 different colours once and
`fx_band_rows` lays them out, where the page used to expand 161 rows. Without a register raster
(Frog Squash), DMA0 needs a page of 161 rows: `fx_band_page()` copies the previous
page's rows, shifted by the bands the table turned, and expands only the rows that
come into view (re-expanding all 161 cost about 194,000 cycles a frame).

Measured: over Aura Whirl at the Gato checkpoint, 420 game loops take 424 VBlanks,
as before the bands, with the same render peak (105,000 cycles); the one long loop
where the effect starts (about 1.47M cycles) was there before. Flea's Prism Beam
(enemy script $68, boss-ozzie-the-great, party mashing A) drops 3 presents more
than before the bands (11 against 8 over 9,700 frames; 88 more before the ring and
the VCount arming); its render median rises from 67,000 to 77,000 cycles, the
interrupt's preemption included. A cheaper interrupt needs its row copy in IWRAM
(about 60 bytes more).

## Effect scroll waves

Op 8F (CD/253B) bends an effect's layers sideways line by line. It fills $0A00 with
CE:F48E's sine at the phase $CC90 plus a step per entry, times the amplitude b1 (the
product's high byte, negated where the angle has bit 7 set). b0 bits 5-7 name the
layers ($CC91 BG1, $CC93 BG2, $CC95 BG3) and bits 0-4 mask the frame counter $7C,
so the phase steps only on frames the masked count is 0. b2 below $80 steps the phase
of a 32-entry table, 8 apart ($CA92 = 2); b2 & $7F steps a 64-entry one, 4 apart
($CA92 = 3). At VBlank CD/0800 adds each entry to the layer's scroll, and the HDMA of
7E:C8EE reads the entries in runs of 32 or 64 lines, so SNES line y shows entry
y % 32 (or y % 64). CD/1609 sets $CA92 back to 1 on every frame the programs run,
so a frame shows the wave only if an 8F ran in it.

About 30 effects use 8F, all on BG3 except effect 0, which waves BG1 and BG2.
Rainbow Storm (enemy tech $64, effect $3A) runs `8F 80 08 04`: amplitude 8 (±7 px),
phase +4 a frame, 32 lines a cycle. Its BG3 discs drift right 2 px a frame (op 82)
and the wave turns them into the irregular blobs the SNES shows. The port drew them
as perfect circles.

The port follows the ROM: `wave_command()` and `battle_program_wave()` in
`src/battle/battle_program.c` keep the four values and compute an entry, and `fx_bg_wave()`
in `src/render/render.c` builds the table for the BG3 host layer from the SNES line at the top
of the view, as the windows do. The HBlank interrupt writes the layer's horizontal
scroll for the next line. DMA0 already streams the window raster (one word per line at
WIN0H), and BG3HOFS is not next to it: widening that raster to reach it would take
about 13 KB of EWRAM. So the interrupt that writes the band rows writes the scroll too.
`platform_hblank_wave` handles frames with a wave, and `platform_hblank` stays
instruction for instruction what it was. VBlank chooses between them by rewriting
`platform_hblank_handler`, the word irq.s already loaded its target from, so neither
the IRQ code nor IWRAM grew. The table is a frame's 32 or 64 signed bytes, latched at
the VBlank that presents the frame.

Not drawn: BG1/BG2 waves (effect 0), since a field GBA layer can hold cells of both
planes.

### Splits

Op E7 (CD/187E) cuts BG3 into slices that slide apart, as Ice Sword II (effect $69) does to
its iceberg. $CD37 is the distance: the first half of the table's cycle takes it to one side
and the second half to the other. An operand of 00-7F adds that much to it, 80-FE set it
back to zero, and FF holds it. The program runs `E7 FF` on the frames between two
widening steps, so $CD37 rises 0 to 26 without ever falling. Taking FF for a narrowing step
draws the slices back together after each one parts.

### Boss stages

A stage writes its own registers down the screen, so the table reaches BG3's host layer
another way on each:

| Stage | The layer's horizontal scroll |
| --- | --- |
| Magus, Lavos Shell, inner Lavos | The stage's line rows already restate BG0's scroll; `stage_effect_motion` adds the table to that word |
| Dream Devourer, Lavos Core | The window line stream (DMA3) writes BG0's scroll instead of WIN0H, `window_lines_word` naming the register |
| The same two while the effect opens windows | The windows keep the stream and the HBlank interrupt writes the scroll, as in a room |

HDMA mode 0A (op 87), whose table holds a scroll for each line, takes the same routes.
The party techs that move BG3 by the line are 1D, 24, 26, 2E, 2F, 36, 3B, 49, 4D, 50, 58,
5C, 66, 67 and 6E; about 30 enemy techs do too. `tools/checks/stage_effect_motion_test.py`
casts one tech of each kind on every stage and reads the scrolls that reach the screen.

On the Lavos rooms the rows page leaves BG0's words to this pass while the effect moves, and
keeps its old ones while BG0 is off. The line pass then costs what the page's own scroll pass
did: the frames of tech 66 in the inner room (the tightest, about 165,000 cycles beside a
music page) stay within 300 cycles of those drawn without the motion. Building the sine table
once a frame, half of it from the other half, is what keeps that frame on time. Techs 26, 2E,
2F, 36, 3B, 49, 58, 66 and 6E have no late picture on the Devourer's stage and in the shell
and core rooms, nor have those cast in the inner room (all but 2E and 6E) or 26 at Magus. An
idle shell fight's median goes from 120,069 to 120,299 cycles with the stack margin unchanged
at 440 bytes. IWRAM does not grow.

Cost, over 6,000 frames of the `boss-ozzie-the-great` fight with no input
(`trio_probe`): 7 dropped presents before and after, all in Prism Beam (frames 2700-2712),
with frame costs within 0.5k cycles of the build without the change. Rainbow Storm
drops none with the wave. ROM: 888 bytes. EWRAM: 160 bytes (the two table pages,
the latch and the program's four bytes), leaving 172 free. IWRAM: unchanged at
30,696 bytes. The checkpoint replay passes 663 checks with and without the change;
105 of its 106 captures are identical, and the boss-magus capture differs by an
animation phase from load timing (300 frames from a fresh boot into that checkpoint
are identical).

## Lavos field colour-wave timing

The wavy subscreen samples the corrected source tile, palette, window
and OBJ priority at the same coordinates.

The Ocean Palace beam (scenes 467 and 423, FE quad, fixed colour ramping to `$FF`)
adds the drifting water (BG3, the sub screen) to the floor and to the party's OBJs
inside its window. `field_window_subscreen` gives the floor its sum in hardware: the
floor layers are first targets over the water layer as second target. The OBJs are
the costly part.

**The GBA blend (`field_wave_blend_objects`, render.c).** The floor layers step back
one priority and the water layer takes their old place, in front of them and behind
the OBJs. It is the first target over the floor and a second target under the OBJs,
so floor + water is unchanged (addition is the same either way round). The OBJs the
SNES adds to (palettes 4-7, `field_obj_tint_eligible`) become semi-transparent and
each takes the water pixel beneath it; any other OBJ (Schala, Zeal, the text box)
stays opaque in front of the water, unblended, even where it stands behind Crono.
Outside the window the water is hidden and colour effects are off, but a
semi-transparent OBJ blends whatever the window says. So a piece across the window's
edge gets a semi-transparent copy of only its pixels inside the window, in 4bpp mask
tiles, just in front of it in OAM: the GBA shows only the front OBJ's pixel and blends
that with the layer beneath, so the copy blends inside the window and the piece shows
plain outside it. A copy whose piece, place, mask slot and window lines are unchanged
since the previous update is still in VRAM and is not built or uploaded again.

It applies only when no order changes: one sub-screen layer; every other shown layer
a first target at priority 2 or less; no OBJ at a priority a floor layer steps onto;
every OBJ in the window in front of the water; mask tiles and OAM entries for every
copy. Otherwise nothing changes and the per-pixel mix below runs. In the Ocean
Palace it declines only while Crono's reflection (priority 3, behind the floor) is in
the window, about 45 of 120 updates after he walks up. Where the water layer is
transparent under an OBJ the SNES adds the fixed colour and the GBA blends with the
floor instead; no sampled frame showed such a pixel.

**The per-pixel mix (`field_rgb_wave_objects`).** Each mixed row samples the water,
which changes every frame (it drifts and waves, and its map does not repeat), so
sample caches were measured and dropped. Kept between updates in
`FieldRgbWaveCache` (menu_cache after the wave raster's pages): the mixed index of
each OBJ colour and water colour, dropped only when a colour it read changes (the
water's colours 17 and 18 cycle every 32 frames) or, for a transparent water pixel,
the fixed colour does; and each piece's unmixed rows in its mask staging. The rows run
as ARM code from the fifth work bank, `.work_wave` (`PLATFORM_WORK_WAVE`, 1,520 bytes,
inside the 1,760-byte window); a row holding a pair never mixed is mixed by the
cartridge loop, which then hands the rest of the piece back to the bank. Over the
whole beam (285,871 pixels) this mix matched the uncached computation exactly.

**Checks.** At 63 sampled updates across the cutscene the GBA blend's frames are
pixel-identical to the per-pixel mix, which equals the uncached computation.

Measured with update-driven input on the `boss-lavos-ocean-palace` checkpoint (A
through every tenth update, UP through updates 4,600-4,749), so every cartridge plays
the same 6,400 updates:

| Cartridge | Video frames | Late updates | Render median, beam before the walk | After the walk |
| --- | ---: | ---: | ---: | ---: |
| Start of this work | 10,158 | 2,573 | 557,895 | 410,093 |
| Ripple and window | 9,476 | 2,446 | 481,255 | 271,429 |
| Per-pixel mix, kept pairs and pieces | 8,149 | 1,417 | 363,808 | 196,633 |
| ARM wave bank | 7,356 | 919 | 204,404 | 156,821 |
| GBA blend with window copies | 6,500 | 97 | 97,444 | 86,883 |
| Music mixed ahead in the field too | 6,435 | 33 | | |
| Palette fades as spans in IWRAM | 6,409 | 7 | | |
| Opacity rows kept in the field, cache aligned, blend checks ordered | 6,404 | 2 | | |
| Colour rehash as one optimised loop | 6,403 | 1 | | |

The last five rows came from a profile of the slow updates: timer 1 interrupting every
3,001-12,007 cycles in a measurement cartridge and recording the interrupted PC (and
LR), mapped to functions through the symbol file. In the static room during Magus's
spells the music mixer took about 37% of the time and the palette effects 12-21%
(about 35,000-60,000 cycles an update), more than those updates were over by.

- **Music.** The foreground mixes the next audio page in the frame's spare time (the
  three-page mixer, `audio.md`) in every play frame, not only in battles.
- **Palette effects.** A field battle-program fade mapped each colour through its
  curves in a cartridge loop (`fx_fade_apply`), and an event palette effect
  (`event_palette_tick`) computed `palette_effect_color` per colour every tick. Both now
  map runs of colours through `palette_map_span` (ARM, IWRAM) with the curves from
  `palette_effect_curves`, the same arithmetic; the event effect's kinds 1 and 4 also
  take bits of the live colour and keep the per-colour path. `flush_palette` uses the
  same span mapper for the battle's composed tables.
- **Reflection updates.** `oam_add` cuts the later actor pieces by the priority-3
  ripple rings' pixels (the SNES's OAM order) every update; their row opacities now
  come from the opacity cache in the field as in battles (only a dissolving piece's
  RAM rows stay uncached). `FieldRgbWaveCache` kept two byte fields ahead of its
  arrays, so `mixed` sat two bytes off a word and both 512-byte copies an update ran a
  byte at a time. `field_wave_blend_objects` checks the order rules (a floor layer's
  step, an OBJ behind the water in the window) before the piece lookups.

The first update in which Crono's reflection (the ripple rings, which the SNES does
not add the water to) sends the beam to the per-pixel mix starts with its caches empty
(update 5,676). There `field_rgb_shade_objects` rehashed every colour of the OBJ rows in
use, a cartridge call per colour that tested all 256 indices: 24,400 cycles.
`field_rgb_remember_rows` does the same inserts in the same order as one `-O2` loop over
the rows in use, about 9,700 cycles, and the update now takes 273,012 of the frame's
280,896. Clearing the 4 KiB `animated` table on that update costs 10,600 cycles; the mix
reads it for every row, and EWRAM's 6 cycles a word put a floor of about 6,000 under it.

One update is still late: the load from the battle into the cutscene (754,081 cycles),
which holds Lavos's white flash one more video frame before the new location's black.
The SNES spends about 35 frames on the same load (`bug-ledger.md`).

Measured and not kept: keeping cut copies between updates (no gain), copying the cut
pieces by DMA or a tile at a time (1,700 of the cut's 36,500 cycles), looking each cut
tile's pointer up once per tile row (1,800 slower), and letting the GBA blend take the
ripple by raising a copy of its uncovered pixels in front of the water (exact, but
finding the covered pixels cost more than the per-pixel mix). The cut copies 52 tiles of
three pieces an update; without the covers its loop still takes 21,800 cycles, so the
copy is at the speed its ROM and EWRAM accesses allow. The frames of every change matched
the cartridge before it at 98 sampled updates apart from single water lines, where a DMA
or interrupt delays the HBlank scroll write; those vary with timing between any two builds.
In the checkpoint replay 103 of 106 captures match the cartridge before these changes.
`boss-magus` differs as before by timing. `boss-lavos-spawn` shows a palette from a
different point of its fade, and the build with only the music change differs from the
one before it in the same way (505 of 1,437 presented updates). `telepod` differs in
a four-line strip at the top while its palette stays the same in every frame. The unit
cartridge checks `palette_map_span` with `palette_effect_curves` against
`palette_effect_color` on the ARM for every kind the curves are exact for.

## Sub-screen add under master brightness

The SNES adds the sub screen to the main screen, clamps each channel at 31, and
only then scales the result by master brightness (INIDISP, `$0119`). The port
scales the palettes by brightness first (`flush_palette`) and lets the GBA blend
add and clamp. The two agree at full brightness and whenever the sum stays below
31. They disagree when a sub screen is added over a bright main screen while
the screen dims. Scene 423's beam is BG3 added inside the quad window over a
room the palette fade has lifted to 30-31. On the SNES the sum is already
saturated, so the beam fades with the room. In the port the dimmed room and
dimmed beam still summed to 31, so the beam stayed white almost to black.

`field_sub_headroom` (render.c) runs only while brightness is below 15 and
`field_window_subscreen` has chosen the hardware add. It reads the palette rows
the main and sub layers show inside the window's box from their tilemaps. It
then caps each sub colour channel at the scaled headroom above the darkest main
colour there. This is exact for that colour, and never brighter than the
uncapped blend. The next `flush_palette` rebuilds the uncapped palette.

Against the SNES fade (`events-ocean-palace-lavos.ctm`, driven past its end with
Up for 150 frames, then A, palace at frame 22,676): room and beam match at the
sampled frames. The beam is one level above the room at frames 22,604 and 22,628
(updates 7,356 and 7,380) and equal to it from 22,652 (update 7,404) on. Before
the cap, the beam stayed 17-33 levels brighter and bluish until black.

## Ozzie, Flea and Slash against the SNES

The SNES oracle has no save at this fight, so its techs were captured by putting
their configs into the Blue Imp fight. In the canyon state (`canyon-entry-31394`) the
imps cast enemy tech 7. An in-memory ROM patch of CD:5526 + 7 × 7 with tech $68's or
$64's seven bytes makes that cast run Prism Beam's or Rainbow Storm's script and effect
program. A state was saved on every frame of the action, and `tools/snes_ppu.py`
decoded each line's registers, COLDATA, windows, scroll and CGRAM. The room differs,
so the port's fight was compared by register and palette rule, not by pixel.

- **Prism Beam** (tech $68, effect 3, Aura Whirl's program). The SNES fades the blue
  channel of the field's rows halfway to 31 (record 8E 44: (16,24,5) becomes
  (16,24,18)), and the port computes the same values. Ozzie's room is nearly black, so
  the field turns an almost flat blue on the SNES too. The rings are BG3 tiles in black
  colours plus CD/2D4A's per-line COLDATA, the same red, green, blue and black bands the
  port draws. Effect 3 has one program slot (bytes 2-3 of D1:6240 are palette ids), and
  it runs no 8F: $CC95 stays 0 and BG3 is not waved.
- **The green square at the caster's feet.** It is the first frame of Prism Beam's
  ring: a small window over a green band. The SNES draws it too, on the frame before
  the ring opens into a disc. (The two recordings count the action from different
  points, $A013 on the SNES and the script's start on the port, so it is frame 112 of
  one and frame 100 of the other.)
- **Rainbow Storm** (tech $64, effect $3A). The black blobs and the banded ones (`80 0E`)
  were missing the scroll wave above. The thin red and blue slivers near the end are
  the blobs leaving through the window shape (W34SEL $0F, WBGLOG $30), as on the SNES.

## The battle pan

`src/field/camera_pan.c` moves the camera with bounded speed and acceleration:

- Velocity never jumps, even when the target changes mid-pan.
- Both axes finish together, so a diagonal pan runs straight.
- One limit for entering, reframing and returning: 6 px per frame, always ramped.

`battle_frame_camera()` in `src/world/world_battle_view.inc` pans once to one place. A scripted seek (E7)
names the SNES view's corner, so the port aims it at the middle columns and the 134
rows starting 30 down from it, which keeps the scene above the party in view. A fight set up by that
seek keeps the spot if everyone fits, or moves only as far as it takes. Any other fight places the formation against
the HUD, as on the SNES, so the rows the smaller HUD frees show more arena beyond the
party. `battle_hud_clearance()` then adds room only for a reason: 8 px for an enemy on
the party's row or beyond, and up to 24 px if that enemy can also walk (its E4 mover record)
as far as the open arena cells let it. A walker above the party, like Yakra, needs none. Available slack and the map's edge cap this. After entry the view moves only when someone leaves it,
with 8 px of room, and targets stop at the map's edge. If an action spreads the formation past
the field, the view follows that action's actor, partners and targets until it ends, and where
even they do not fit it cuts the fewest pixels off them (docs/battle-runtime.md).

Leaving a battle or a seek turns the pan into an offset from the live field camera.
It keeps its velocity, the player can walk, and a jump of the field camera is
absorbed instead of cutting.

| Blue Imps | Before | After |
| --- | --- | --- |
| Largest step, px per frame | 9 | 1 |
| Largest change of step | 9 | 1 |
| Return step, with an 11 px field camera change | 11 | 1 |

## Menu timing

A Start menu cursor move costs no rebuild and drops no frames. A page change rebuilds the page in about 1.5M cycles (9 to 10 frames) with the field or old page still shown. `python tools/checks/field_menu_timing.py --check` reports this.

## Checking it

```bash
python tools/build.py
```

```bash
python tools/checks/battle_pan_report.py --check
```

```bash
python tools/checks/battle_presentation_check.py
```

```bash
python tools/checks/tint_census.py
```

```bash
python tools/checks/dev_tech_probe.py --checkpoint blue-imps --every 1000 --techs 0:4
```

- `battle_pan_report.py` scores the round trip per checkpoint.
- `battle_presentation_check.py` fails if a running frame has no HUD panels in OAM.
- `tint_census.py` lists each effect's fixed colours and path. It walks programs in
  linear order, so use it to choose what to test, not as a frame record.
- `dev_tech_probe.py` prints live colour registers and saves a frame per tint change.
- `tests/test_camera_tint.c` covers the pan, the plan, the curves, the flash rows, the
  tint layer's exact and fitted blends, and the gauge.
