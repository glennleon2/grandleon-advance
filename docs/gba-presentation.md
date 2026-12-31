# GBA presentation reference and decisions

This note distinguishes primary-source observations from
the Chrono Trigger port's own presentation decisions.

## FFVI Advance: verified observations

The primary reference is Nintendo's official US [Final Fantasy VI Advance
instruction booklet](https://csassets.nintendo.com/noaext/image/private/t_KA_PDF/AGB_Final_Fantasy_VI?_a=BATCtdAA0),
product AGB-BZ6E-USA. The local reference PDF is ignored build material at
`build/references/ffvi-advance-manual.pdf`, SHA256
`c108cf88f8e6898afe5614a81731d8f8267795b90eb23d952b92659636c7b9ff`.

The screenshots on printed pages 14-17, 20-21 and 30-31 were rendered and visually
inspected. They show distinct exploration, menu and battle layouts; a dialogue
window over the top of a town scene; a full-screen party menu with portraits and
a command column; and battle commands/status arranged across the bottom.
The manual documents A for interaction, B for cancel/dash, Start for the main
menu and battle pause, Select for the world map, and L+R for escape. Its menus
also use shoulder buttons for character/page selection. These support a GBA
interface designed for the available screen and controls. [Official booklet,
printed pp. 10-11, 14-17, 20-21, 30-31](https://csassets.nintendo.com/noaext/image/private/t_KA_PDF/AGB_Final_Fantasy_VI?_a=BATCtdAA0).

## What the evidence does not establish

The booklet does not document a conversion algorithm or an asset resize ratio.
Its embedded screenshots are JPEGs resized for print, for example 192x130,
197x134 and 306x207. Counting pixels in those images cannot establish whether
an underlying SNES sprite or tile was reused, resized, redrawn or repositioned.
No claim that FFVI Advance uniformly shrinks its SNES assets is supported by
this evidence. An exact asset comparison would require matched, unscaled SNES
and GBA captures or decoded assets from both user-supplied games.

## Chrono Trigger Advance: current design choices

These are implementation decisions, not attributed to FFVI Advance:

- Keep original field graphics and original actor frames at one source pixel per
  GBA pixel. Scroll the camera over complete original maps. Avoid anisotropic
  scaling and preserve collision/event positions in original coordinates.
- Keep the original miniature overworld Crono as its own asset. Its original
  16x16 pieces and walking descriptors are extracted from the ROM; the field
  sprite is not reduced to create it.
- Reflow original dialogue into a compact 192x40 window, centred at the
  bottom, built from the original window tiles of the selected Window Color
  with the SNES field ramp compressed for the shorter box: +8 RGB5 on the
  first line down to -3 on the last (the original falls one step every 5
  lines to -8 over 80 lines; see [settings](settings.md)). The SNES rate alone
  left too faint a fade, and the earlier full 13-step squeeze went too dark. Text uses the
  message font ([below](#the-message-font)). A smaller box holds the same text: with the earlier 4x6 font every
  dialogue line that fitted the earlier 240x46 window's 224-pixel text area
  measures at most 164 pixels in it. The text is white with a drop shadow,
  three lines, and keeps the original indented line breaks (codes 06/08/0A).
  With Portraits on the box is 240 pixels wide
  ([dialogue-portraits](dialogue-portraits.md)).
- Window timing follows the SNES (mom-after-name oracle replay): the window
  opens empty from its centre line, 4 lines above and below per frame, then
  types one character a frame (a line break takes a frame); A is ignored
  until the page is complete. It closes the same way, cropping rather than
  scaling, and a different message closes the window before the next one
  opens. Each animation frame copies or clears 8 rows of tiles in the
  visible buffer, and a typed character is one glyph, so no frame redraws
  the window. Text speed is a GBA option ([settings](settings.md)); Normal
  is the SNES rate. Preserve every dialogue page and
  choice; paginate overflow without discarding a sentence. Do not put button
  instructions in dialogue windows. The original 8x12 font is retained in
  the local extracted source assets.
- The window's edge follows the SNES choice, then the crop. C0:1FCD picks
  the side once, as a message opens (`$26`: 1 top, 2 bottom): the text
  opcodes C1/C3 ask for the top and C2/C4 for the bottom; BB/C0 leave it to
  the speaker, and C0:1FDD puts the box at the top when the low byte of the
  speaker's screen Y (`$0A80,x`, its feet less the view's top row, kept by
  C0:AB9C) is 128 or more. The port applies that test to the speaker's
  position in the SNES view (`dialogue_source_top` in
  `src/render/render_window.inc`; on the overworld, which has no source view, the
  GBA row is scaled from 160 to 224 lines). Because the GBA shows only 160
  of the 224 rows, the SNES side can cover an actor that the SNES box left in
  view, so the box opens on the other edge when that edge would hide fewer
  drawn actors (`dialogue_opens_at_top`). An actor counts as hidden when the
  box covers at least half of the opaque rows of its standing frame, so a
  box that clips only feet already behind a floor ledge does not count;
  ties keep the SNES side. The 600 A.D. castle hall (scene 120) is the case
  that needed it: the soldiers' lines use C1 (top) and the Queen's BB with
  her feet in the lower half of the SNES view, and the 40-row box at the top
  of the crop hid her on the stairs. From her entrance on the box opens at
  the bottom; the earlier lines, with no actor under the top edge, stay at
  the top. In the checkpoint replay this changes one capture, `telepod`:
  its opening message box moved from the bottom, where it hid Crono, to the
  top over the Telepods; the other 105 captures are unchanged.
- L or R moves the open field or overworld message window to the other
  edge (a GBA addition, `dialogue_side_swap` in `WorldState`). It lasts for
  that window only: the next message opens on its own side again. One-line
  item and gold pop-ups and battle messages ignore it. Norstein Bekkler's stage (scene 434)
  has no swap: L and R are the arms of his mimic game there. The game ends by leaving the
  room, so the fair outside has the swap again.
- Use camera framing or explicit event-camera targets when a scene's important
  actors cannot fit in one view. Review the wake-up, Mom's conversation, Marle's
  collision/pendant, the candy stall and the Telepod separately. A scene-specific
  camera adjustment is preferable to changing the underlying event coordinates.
  Lower Truce Canyon (scene 112) is one: on one entry in eight from the east, an
  Imp Hawk (object 12) perches at (392,143) and flies off the top. The crop
  centred on the lead (top row 115) cut it at the top edge; while it is shown, the
  crop starts at the SNES view's top row (80), which still holds the lead, and
  stays there until the lead climbs to its middle or walks below row 220
  (`canyon_hawk_framing` in `src/world/world_camera.inc`). Gliding back at once would carry a
  lead who is on the stairs down the screen.
- The Queen's descendants (scene 108): everyone stands on row 175 of the source view. The
  crop puts that row just above a dialogue box at the bottom, and rises with the kidnapper
  who carries the Queen away (`descendants_framing`).
- Cursed Woods entrance (scene 140): the two snakes rise from bushes about 95 rows
  behind a lead walking north, sit there for some 50 frames, then crawl out. The
  SNES view reaches 89 rows below the lead's feet, the crop 60. While the trigger
  (object $19) still waits, and until the snakes have come to rest or less than
  half of one can be shown, `woods_ambush_framing` in `src/world/world_camera.inc` keeps the crop
  on the bushes instead of following the lead, although they stand below the last
  line the SNES draws ([limits](camera-panning.md#the-cursed-woods-hold)). A lead from
  the north is held only from that row on. The lead walks on up to 40 rows
  from the top edge, which then takes the crop along. 24 frames later the view
  returns to the lead at two rows a frame on top of the lead's own steps, and one
  for the first and last ten frames, some 40 frames for the full 60 rows; the
  general glide, three to four rows faster than the lead, looked abrupt after so
  still a view. With the trigger gone, or once sprung and left behind, nothing
  holds the view.
- An `E7` seek completes when the SNES view arrives, as C0/91AC has it,
  even where the smaller crop has farther to go: the crop glides there at the
  lowest whole-pixel speed that arrives with the SNES view, and finishes after
  E7 when that view was already there (`camera_seek_step`, `camera_glide`; see
  [camera panning](camera-panning.md) and
  [room timing before FF23](rom-size.md#room-timing-before-ff23)).
- Lab 16 east (scene 213): an `E7` seek before an ambush aimed at the SNES
  view's top + 30 rows, which cut the sleeping Mutant at the top right; the
  battle entry then panned a second time. A seek that a battle follows now
  rises until each visible enemy in that view shows from its E4 cursor row
  with the battle's comfort margin (`battle_seek_aim_y`), so the battle keeps
  the seek's spot: one pan (512 → 539) instead of two (512 → 558 → 542).
- A companion's naming page no longer cuts the field to black: the field dims
  a step a frame, the page brightens over 8 frames, and on accepting the name
  the page dims and the field brightens back (`world_name_tick`, the
  `PAGE_FADE_NAME` page fade).
- Adapt menus and battle information to native GBA space and follow the
  control table in the README. L and R stay free in the field, where some scripts
  read them as the SNES pad's; the inspected FFVI manual verifies Start-to-menu.

The GBA viewport is 240x160. The original normal SNES view is 256x224. A camera
showing native pixels therefore displays 93.75% of the original view's width
and about 71.43% of its height. Fitting the complete SNES view by independently
scaling X and Y would distort the art. This is the reason for native scrolling
and reflow in the current port, rather than evidence about how FFVI was built.

## Display hardware use

Fields are drawn with GBA tile-mode BGs and hardware OBJs ([rendering and
performance](performance.md)). BG palettes keep the original CGRAM layout, and
each actor set has its own OBJ palette, so actor colors are exact and the
earlier shared-Mode4-palette merge is gone. Where BG1 and BG2 high-priority
chips share a GBA layer, composite tiles with more than 15 colors lose a few
shades: 29 pixels in Leene Square and 524 in Leene's Bell. The Tent of Horrors
differs by 384 pixels where GBA blending sees only the layer directly below.
`opening-assets-manifest.json` records these per scene
(`gba.background_mismatch_pixels`). The name-entry and Battle Mode screens
follow the original layout: the portrait window over the 8x10 keyboard with
the hand and name triangles, and the "Enter a name, then push the Start
Button." prompt that the first button dismisses. They use the original menu
art and window ramp, compressed vertically to 160 lines, with the compact UI
font. The field menu, area map and shops still use the Mode4 palette with UI
indices 240-255.

## Original sprite overlap and curtain states

The field renderer preserves the original Mode1 background depth and the two
OBJ priorities selected by opcode `8E`, including automatic priorities from the
foot tile. It also applies the original OAM groups when ordering sprites.
A sprite hidden behind a background can still mask sprites behind it in OAM
order. This matters for the dark cover used while Crono sleeps: it masks his
lower body, while the original bedsheet remains visible over it. The GBA
resolves OBJ overlaps by priority instead. Where an earlier, lower-priority
actor's opaque pixels overlap a piece, the renderer draws that piece from a
copy of its tiles with exactly those pixels cleared, so the earlier OBJ and the
BGs decide them as on the SNES (see [performance](performance.md)).

The two bedroom curtain states are rasterized at extraction time using the
original `E4`/`E5` copies and color math. Their signatures cover all three complete
mutable tile maps, including the offscreen buffer that saves the closed room.
These prepared images verify the extraction. The tile-mode renderer simply
redraws the visible cells from the mutable maps after any copy. The scene-entry object0/function1
runner initializes that save buffer before the opening continues. Closed and
open maps have been compared tile for tile with original SNES snapshots.

## Verification

`python tools/checks/test_opening_assets.py` verifies original bounds and exits, palette
ranges and exact actor palettes, pose dimensions, miniature Crono, curtain map
signatures, and agreement with original-core field/world memory snapshots. A
576-pixel bedsheet sample also matches the original sleeping-room screenshot
exactly in native RGB5. The screenshots in
`build/previews/opening-scene-*.png` show full source regions, not proposed
240x160 screen layouts. Native mGBA captures remain the authority for the final
framing, dialogue legibility and event staging.

## The menu font

The bitmap menus and the naming screen use X11's Misc Fixed 6x10
(`src/render/ui_font.c`, `third_party/x11-misc-fixed/README.md`). Letters are up to five
pixels wide and advance six, as the 5x8 font before it did, so no column moved. Capitals
have seven rows and small letters five; g, j, p, q and y reach two rows below the line.
A glyph is ten rows, and its first is the row above the text's y (`CT_UI_FONT_ABOVE`),
which only `é` and the grave use. A list clears that row above its first entry and the
descenders' shadow under its last (`list_row_band`). The settings page has windows of its
own so that its twelve rows are nine lines apart.

Every name on a menu page is set in this font at this size. One too long for its column
(`art_text_fit`) gives up at most three columns at each space and apostrophe, by as much
as it needs. That covers every case: Carpenter's Tools in the equipment slot, and in its
list when ten or more are owned, four sixteen-letter names in the slots, Antipode Bomb III
among the
techs, and Headman's Scythe, Moonfall Scythe and Prismatic Dress beside five-digit prices
in a shop.

The stars before a magic tech and those of a mastered value are gold, in the menus, the
Extras and the battle's Tech list; the SNES draws them white. In battle a star dims with
a tech that cannot be used.

Damage numbers, place captions and the staff's names keep the 5x7 letters of
`third_party/adafruit-gfx/caption_font.c`, which `tools/port_font.py` reads when the assets are
built.

## The message font

Messages and their answers use a proportional font of their own, drawn in
`tools/make_message_font.py`: capitals are eight rows tall, lower case six, and tails two, on
an eleven-row pitch, so the box holds three lines. The accent of `é` ends level with
the capitals' tops, so the first line stays inside the border. The eight playable names take
10 % more width in capitals than in lower case.

## The message window's colours

The window is the original art with a brightness ramp of twelve steps, darker towards the
bottom. A whole window holds 50 to 73 colours, more than its two OBJ palettes, but one line
needs seven at most. `tools/window_shades.py` plans, for each of the eight styles and each
height (32, 40 and 48 lines), which colour is in which palette entry on every line, and
`src/core/window_shades.c` writes the new ones into entries that the current line does not
use. A window takes 5 to 14 interrupts a frame and 25 to 53 colour writes, and none while no
window is open.

- The writes share the VCount interrupt with the palette rasters and scroll waves
  (`platform_vcount`), which is set to whichever line comes first. Writes are planned two
  lines ahead where the palette has room, so an interrupt that comes late is still in time.
- The colours follow the frame's fade and flash (`src/render/render_window_shades.inc`).
- Every pixel has its exact colour, but for the fourth style, brick: some of its lines need
  more colours at once than there are entries, and 29 to 41 pixels of a window are one step
  of 31 off in each channel.

The plans, the small window's tiles and the code add no work to drawing the window. RAM grows
by the faded colours of two windows (344 bytes) and the list of shown windows.
The developer cartridge with the three-line window is 33,420,992 bytes, 43,272 more than
before it, and leaves 1,368 bytes of EWRAM. The Magus fight still has no late picture in 4,000.

## The window font

Battle messages, notices, the battle HUD and the menus' small text share one proportional font,
`msg/big/msgcmn.fnt` of the DS release, read by `tools/make_small_font.py`. Capitals
and digits are six rows tall and lower case five, on the eight-row line pitch of the
4x6 font it replaces, so no window changed.

The drop shadow belongs to the glyphs: it falls right, below and between, and leaves some
inner corners open. `ct_ui_font_small` keeps it in rows of its own. Differences from
the DS file:

- the digit 1 takes the other digits' five-pixel advance, so HP and MP stay in place;
- brackets, quotes and other marks taller than the capitals stand one row lower;
- `é`, `@` and the heart are drawn in the tool: the first is two rows too tall, the
  second too wide, and the DS font has no heart.

Names have 74 pixels in the battle lists. Antipode Bomb III (76),
Headman's Scythe and Carpenter's Tools (75) use part of the space before the number.
Every description and battle message fits its line. The Pontic Mirror's line says "hits"
for "attacks", as two other mirrors' lines do.
