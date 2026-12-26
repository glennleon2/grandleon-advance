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
  ambush (140) and "THE END";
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
