# Camera panning

The SNES field scrolls in a 256 by 224 view. It blanks the last 13 lines.
The GBA shows a 240 by 160 crop of the 256 by 211 visible pixels. The crop
can start 0 to 16 pixels across and 0 to 51 pixels down from the source
origin. These limits do not change the original scroll geometry, object
positions, movement or event timing.

`src/field/camera_pan.c` controls the motion. `src/world/world_camera.inc`
chooses the field shot and `src/world/world_battle_view.inc` chooses the
battle shot. Both use `source_crop_bound`. The field applies it after all
scene and speaker adjustments, and again after interpolation. The one shot
that leaves these limits is the [Cursed Woods hold](#the-cursed-woods-hold). An E7 destination can be many tiles away while the
source is still moving one pixel at a time. Each frame uses the current
origin. Battles apply the same limits relative to the aligned arena, even
where the HUD normally covers the map.

World maps, DS bonus scenes and the separate Magus stage keep their own
framing. The fixed Ocean Palace beam shot already sits at offset (8, 32).

## What makes a pan uneven

One world tick is one displayed frame, and the display moves in whole pixels.

- **Fractional speed.** A pan at 1.6 pixels a frame is shown as 1 2 1 2 2: the
  picture shakes against its own motion although the speed is constant.
- **Following a scripted walk.** Script speeds are fractions of a pixel and
  differ by axis. A crop centred on a lead the script walks shakes the whole
  room by that walk. The SNES view stands still then: C0:99DE moves it for the
  lead's manual steps only.
- **Jumps.** A crop clamped to a moving limit, or a scene's own framing that
  starts or ends in one frame, moves the picture by many pixels at once.

## Motion

Every pan that an event script does not drive goes through `CtCameraPan`.
Speeds are whole pixels a frame. Each is held for `CT_PAN_HOLD` (4) frames and
the next differs by one, up to `CT_PAN_SPEED` (6), and falls the same way, so
two speeds never alternate. A target reached within a given time takes the
lowest top speed that arrives in it.

Used by:

- battle entry, reframes during a fight, and the return to the field;
- `E7` seeks, which the crop finishes with the source view (C0/91AC) or after it;
- a scene's own framing starting or ending: the Telepod exhibit (8), the
  arrival at Truce Canyon (113), the canyon hawk (112), the Cursed Woods
  ambush (140), Leene Square's strength game (5) and "THE END";
- the view returning to the player after a script, and a lead warped by one.

A glide is an offset on top of the wanted framing, so that framing may move
meanwhile. The view cuts instead when the screen is dark, on a new scene, on
world maps and over more than 256 pixels.

## Scripted walks

When a script moves the lead, the crop holds its place inside the source view
(`camera_hold_begin`). It moves only when the lead leaves rows 68 to 132 or
columns 24 to 216 of the crop, once, and far enough ahead for the rest of the
walk. A lead on the way back in needs only to stay within rows 40 to 152. The
player's next step hands the view back.

`E6` scrolls keep the source view's motion. While a glide runs, a scroll
slower than a pixel a frame is taken up in the glide's offset, since it would
show through as a beat.

## Speakers in scripted scenes

The original stages its scenes for 224 rows. The crop shows 160 of them, and the
message box covers 40 of those, so a speaker near the top or bottom of the source view
could be cut off or stand behind the box. `src/world/world_speaker_view.inc` keeps
them in sight in every room. It works only while a script holds the lead (`$011F`
is 0), on top of whatever framing the scene has:

- **While a message is open**, the crop moves the least that shows the speaker beside
  the box. Where the rows allow it, the lead and the previous speaker stay in it too.
  `dialogue_speaker` finds the speaker: the object that opened the message, or whoever
  in the room has the portrait the page shows.
- **Between lines**, it moves for actors that a called script function walks about, as
  long as the lead and the last speaker stay in it. `E6` scrolls and `E7` seeks are
  left to show what their script chose.
- **It holds that place** through a conversation. A second after the last line it
  returns to the lead if the lead is out of it. When control comes back, the held crop
  takes over from the same row, so nothing moves at the handoff.
- **It stays inside the source view** even when an actor leaves it. The departing
  guard in Guardia Forest (19) speaks with his head above row zero. The bottom box
  leaves his visible portion clear while the camera stops at the north edge.
- **The box changes edge** when only the other edge can leave the speaker in view
  (`world_box_hides_speaker`). It checks again while the box is open, because a scroll
  or a new speaker can make the first edge unsuitable. An L/R choice lasts for the box.
  Up to a fifth of the standing sprite may already be clipped at a source edge; that
  does not prevent choosing the edge that exposes the rest.

Scripts, positions, the source camera and timing are unchanged. Moves over three rows
use the ordinary glide.

Scene 423, the Ocean Palace after the fall, keeps its fixed crop because its beam is
drawn from it. The box moves to the bottom for the Queen and to the top for Janus;
the beam, field layers and actors retain their shared origin.

An earlier survey compared message pages in 331 rooms on two builds, one with
speaker tracking and one without. Of 2,616 pages reached on both, 197 showed
less than 80% of a speaker who stands in the source view and now show them. None got
worse, and none remain below that threshold. Targeted replays also cover the eight
previous residual pages: five in scene 423, two in 415 and one in 19, including the
North Cape flashback (428, story 210). The beam crop is unchanged.

On 60 survey pages the lead loses visibility while the speaker gains it: 39 in scene
333, 16 in 423, two each in 36 and 414, and one in 289. The speaker takes priority
where the box and the crop cannot show both. In the earlier framing measurements,
no scene gained a step of more than six rows in a frame. Over 12 scenes and about
25,000 frames, late frames went from 1 to 6, three of them in scene 120.

Both builds from that survey passed the cartridge size check. The release build
reached the title, file menu and new-game battle-mode selection.

## The Telepod investigation

Scene 8's apparatus shot starts at map row 8, leaving more of Marle and the
crowd in the handheld crop while the platform actors stay below the top
dialogue window. The original Marle function at `04EB` calls Lucca's
investigation after Taban has come down from the apparatus. The crop then
eases to rows 48..207 and holds Crono, Lucca and Taban through the dialogue.
It retains that crop when the script gives control back; taking the pendant
eases back to the apparatus shot. Original movement, dialogue and event
timing are unchanged.

The ordinary New Game/controller replay reaches the investigation pan at
frame 19017 and settles at frame 19038: 40 pixels in 22 displayed frames,
with steps of one to three pixels and speed changes of at most one pixel.
There is no camera movement at the control handoff. Lucca's Telepod line
shows her at map `(141,195)`, Crono at `(111,159)` and Taban at `(152,127)`,
all below the dialogue window and fully inside the crop. The pendant return
uses the same eased motion. `test_camera_handoff.py` checks both pans and
the unchanged crop at release and the first manual step.

## The strength game

Leene Square's bell (scene 5, object `$1A`) has its top at map row 494. The script
backs the lead away while A is held, 22 steps at most, which puts his feet at row 634.
The SNES view shows all of that. A crop that follows the walk drops 32 rows on the way
back and cuts off the bell while the marker climbs.

`strength_bell_framing` shows rows 484 to 643 instead, which hold both. The view eases
there when object `$1A`'s script takes the lead, stands still for the run and the marker,
and eases back to its usual place around the lead when the script gives him back. The
held crop is dropped then, so no displacement is left over for the walk that follows.
From the usual starting places it moves 4 to 7 rows each way, a pixel a frame.

## The Cursed Woods hold

The snakes of scene 140 rise about 105 rows behind the lead, below the last line of
the SNES view, so a crop inside that view cannot show them. While
`woods_ambush_framing` holds the shot (`camera_ambush` is set) the crop keeps its own
row. Letting go, or a fight that starts meanwhile, eases it back:
`source_crop_approach` allows the view to stay as far out as it was and never further.
A lead coming from the north is followed as usual down to the ambush row (624). From
four pixels before it the view eases down to the snakes ahead, also when the lead stops on that row.
A walking lead keeps both snakes in view for the 24 frames checked after they
appear. A running lead leaves them behind sooner, because the lead stays at least 40
rows from the top edge. The world tests check both speeds.

## Returning from a fight

The view returns to the lead from a standstill (`camera_pan_reset` in `world_tick`),
at two pixels a frame at most on top of the lead's own steps, and changes speed once
in ten frames. `camera_after_fight` keeps that pace for 36 frames, so a script or a
first step that changes the framing meanwhile does not bring back the faster general
glide. The results stop the battle view where it is, during a pan as well; the speed
it had then no longer carries over into the return.

A held crop takes its place from the source view it was made from
(`camera_source_x`, `camera_source_y`). An `E6` scroll moves that view before the crop
of the frame is chosen. Measured against the moved view, the crop lost one step of the
scroll: after the Guardian's fight (scene 219, seven rows a frame) the view went two
rows up between steps of five rows down.

A fight aligns its arena to a tile. The view slides to the new limits instead of
starting inside them.

An enemy under the battle panel is uncovered, past the SNES view if need be
([DIV-053](source-divergences.md#div-053-the-battle-view-uncovers-an-enemy-under-the-panel)).

## The hawk of lower Truce Canyon

`canyon_hawk_framing` shows scene 112 from the source view's top row while the hawk is
in it. After that the view stands still for a lead on the ledge or the stairs. It
follows a lead who walks below row 220, at the pace of a return from a fight. The
distance to the lead's own framing cannot decide this: the crop's limits move with the
lead, so the distance stays at 36 rows, and the lead would walk on near the lower edge.

## Drift that no longer counts

`E6` leaves layer 0 displaced. The view keeps that displacement until `E7` places it
again or the lead walks back to the middle of the view; after that
`view_scroll_spent` in `WorldState` cancels it, so a later fight does not frame the
room from the old position. The spiked hall (scene 131) raises the view this way before
its fight, and `spiked_hall_framing` brings the crop level with the hall's middle column
meanwhile.

## A lead outside the view

A script can park the lead where the source view does not show him. The crop
then takes the middle of the source view (8 columns and 36 rows into it, as
under an `E6` scroll) instead of following him.

Crono's trial (scene 27) is the example. The castle's script enters at tile
(8,8), so the source view opens at row 0 on the window, and object 2 puts Crono
at (136,383), below it. `E6 00 04` scrolls the view 112 rows down to its lower
bound, where the jury's heads reach the last drawn line.

- `world_resume` leaves the lead where the location's script puts him, as an
  ordinary entry does. Saves, checkpoints and sequence returns all use it.
- The scroll has no bound of its own, so an entry at a lower tile ends it past
  the map. The `trial` checkpoint uses the castle's arrival tile.
- SNES field code blanks lines 211 to 223 of the view. The courtroom keeps loose
  tiles in those rows. `source_crop_bound` constrains both the requested position
  and each step of a glide. The 240 by 160 crop starts 0 to 16 pixels across and
  0 to 51 pixels down from the current source origin. It can never extend beyond
  column 255 or line 210 of that view.

In the SNES ROM replay of `events-cronos-trial.ctm`, all 12,027 lit courtroom
frames ended at line 210. The source origin stayed at X = 0 and ranged from
Y = 0 to 112. On the GBA `trial` route, advancing with A every eight refreshes,
all 9,738 lit samples stayed inside the source rectangle. The four displayed
backgrounds started eight pixels across and 22 to 51 pixels down. The deepest
visible map row was 322. This comparison pairs the scroll registers with the
source view used for the displayed frame, including one repeated presentation.

The ordinary route already stayed inside the rectangle. The ARM camera handoff
test checks both corners at every source height from 0 to 112, then glides from
above and below at the lower end of the scroll. The old limit on the bottom of
the target alone allowed the interpolated crop to escape.

## Checking the other field shots

SNES controller movies establish the lower boundary. The last lit row was
210 in all 906 lit Leene Square frames of `events-fair-strength`, all 4,707
North Cape frames and 495 Truce Canyon frames of `events-magus-joins`, and
all 20,551 scene 423 frames of `events-ocean-palace-lavos`. The same line
ended all 7,200 scene 377 frames of `battle-dalton` and all 21,804 scene 135
frames of `battle-zombor`. The PPU can support overscan, but these recordings
output 224 lines. The bottom 13 are black.

The GBA checkpoint sweep advances with A every eight refreshes. It compares
the field crop to the live source camera and battle crops to the aligned
arena origin. The earlier build exceeded the source bounds in 59 of 89
field scenes and nine of 31 battle scenes sampled. Most field cases were
the 13 rows below the last visible line. Seeks could also escape horizontally.
King Dalton's battle could start two rows above the arena.

The corrected build stayed within the rectangle in 108,959 field samples
and 24,095 battle samples. One field read caught the transition from 467
to 423 after the new scene number was stored but before the camera was set.
Refreshes 1054 and 1055 had identical pixels and scroll registers. Both
displayed scene 467 at (8, 83) relative to the map and (8, 51) within the
source view. The screen blanked before scene 423 took over.

The ARM camera test also sweeps two directions of a seek across 18 field
locations, checks both edges during the trial scroll, and exercises speaker
and held shots. The world tests check Reunion's
ending against the last line drawn. These tests cover the common limit and
specific transitions, not every dialogue choice or route through the game.
See the [battle checks](boss-camera-framing.md#sustained-poses) for the
separate measurements of combatant clipping.

### Verification and cartridge sizes

The full verification passed with 2,612,452 ARM assertions, 804 checkpoint
checks and all six other replay programs. Six source test files reported
existing skips. Both cartridges reached the title, file menu and new-game
battle-mode selection. The debug build uses 33,433,116 ROM bytes, 1,528 more
than `6d145a5`, with EWRAM and IWRAM unchanged at 261,808 and 30,720 bytes.
The ordinary build uses 33,338,768 ROM bytes and 260,760 EWRAM bytes.

Of 138 replay images compared to `6d145a5`, 95 were identical. The changed
shots include 39 field and battle checkpoints and three race wins. The race
crop moved nine rows while the dialogue stayed in place. The remaining
difference was one pixel at (17, 46) in the DS Dream warning. A separate
200-frame comparison of that room found the camera fixed at (352, 283) in
both builds. Differences totalled 109 pixels across 28 frames, at most 11
pixels on one line in a frame. The [scroll wave timing check](performance.md#end-of-time-scroll-wave)
traced this variation to the horizontal scroll interrupt.
The local comparison reports and traces are in `build/camera-bounds/`.

## Motion kept from the original

- `F4` screen shakes (C0/91F8), alone or over a scroll (scenes 397, 415).
- The one-pixel circle of the opening demo's world 503. The SNES scroll
  shadows `$20`-`$2A` step one pixel every two frames there, one axis after
  the other.
- The player's own fractional steps: wall sliding, and the 1.5 pixels a frame
  of Death Peak.
- The Magus stage (scene 172) and the Dream Devourer's use a stage camera that
  settles every other frame; see [battle stage](battle-stage.md).

## Measurements

Every developer checkpoint and the opening demo, sampled each displayed frame.
"Uneven" counts frames where the view reverses, changes speed by three pixels
or more, or alternates between two speeds. The earlier build ran 113
checkpoints for 3,500 frames each, this one 123 for 2,000.

| View driven by | Uneven / moving frames before | After |
|---|---:|---:|
| A fight that follows an `E7` seek | 420 / 1,170 | 2 / 828 |
| Other fights, `E6` not running | 98 / 290 | 1 / 153 |
| Return to the player's view | 71 / 209 | 2 / 248 |

What remains uneven is listed under "Motion kept from the original", apart from
single frames where a glide turns round.

- Boss checkpoints, 2,000 frames each, 81,046 battle frames: no late or
  over-budget frame. Peak cost 261,577 cycles against 261,642 before.
- Avoidable clipping in those fights is 241 frames (0.3%), at most 12 in a
  row; the earlier immediate move had none.
- The checkpoint replay passes its 789 checks. 39 of its 127 captures differ
  from the earlier build: fights and ambushes caught at another point of a
  pan. The Magus fight's capture is identical.
- The ARM unit cartridge passes 1,249,625 assertions.
- Cost: 224 bytes of cartridge, no added RAM. No hot-path attribute changed.


### Consecutive battle actions

For an oversized formation, the last action view is held for at most 48 idle
frames before returning to the formation crop. This timer applies only when no
action is open. A new action selects its actor and targets immediately, including
when they differ from the preceding action. The ARM pose-camera fixture covers
both branches. The flag occupies existing WorldState padding.
