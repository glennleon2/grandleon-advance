# Camera panning

The SNES view is 256x224 and the GBA shows 240x160 of it, so the port has to
choose where its crop sits and how it travels. This page covers the travel:
`src/field/camera_pan.c` (the motion) and `camera_frame`, `camera_glide` and
`battle_frame_camera` in `src/world/world_battle_view.inc` (where it goes).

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
  tiles in those rows, so its crop ends at line 210 (`courtroom_framing`).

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
