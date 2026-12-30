# Battle, dialogue and rest presentation

## Lavos shell detail

Scene 467's stage uses palette row 7 from the original room. Entries 4, 6 and 8
form the red highlight, muted red and dark outline of its flesh. Classifying the
palette by a brightness and red/green threshold turned the muted red and its dark
outline green. Averaging red pixels with nearby green pixels during reduction
removed more of the fine lines.

`tools/lavos_stage_assets.py` keeps that source ramp out of the green conversion
and averages it separately where it covers at least a quarter of an output pixel.
The shell's closed and open mouth pictures use the same rule. The shell palette,
positions and sampler remain shared; there is no per-frame work or new RAM buffer.

The upper spines are painted into the sky in its own shades, and that part of the sky keeps
to the shell layer's scroll. Drifting mist is a separate strip on the scanlines above the
shell's edge; see [battle-stage.md](battle-stage.md#lavos-in-1999-ad). The shell's
shadow is darkened water.

The shared character block holds 171 4bpp tiles for the shell and the mist and 170 8bpp sky
tiles, inside its 16 KiB. Over 1,500 frames of the fight no picture is late; the median
work-plus-IRQ cost is 120,019 cycles against 106,749 before, and the largest 234,626 against
227,856.

## Camera ownership

Party framing measures the pose saved at battle entry while following the actor's
current feet. Marle's jumping cells therefore do not change the camera's bounds.
Actual movement across the arena still reframes it. Victory and defeat retain the
last battle view while result poses play.

A field camera seek or scripted scroll can leave a held crop different from the
ordinary following crop. On handing control back, the held crop is anchored to the
final scripted view. A scroll whose middle crop cuts off the lead can keep its
fully visible held crop until the script releases it. The first manual step no
longer replaces that view with a centered crop and then raises it again. Battle
seeks keep their formation framing, and DS-centered views keep their own crop.

The Dorino fixture starts at the innkeeper's interaction point, chooses to stay,
waits through the original rest script and walks to the front door as soon as
control returns. It observes 661 rest updates and 346 departure updates. The
camera never moves upward during departure. ARM fixtures also exercise the same
handoff in Truce and Porre room bounds. Ordinary front-door traces in scenes 138,
116 and 156 stay steady until the destination takes the display.

## Dialogue windows

The VM finishes a message before the renderer finishes its four closing frames.
Clearing the L/R side flag at that first boundary moved the remaining closing
frames back to the original edge. The flag now lasts until the renderer opens the
next window. Both L and R retain the selected edge through all four closing frames.

Arena of the Ages binary choices use two columns on one line beneath their
question. Its longer tier lists retain the small vertical answer window. The
layout is shared with the existing answer renderer and controller navigation.

## Reward music and rest tails

[DIV-049](source-divergences.md#div-049-reward-fanfares-return-to-the-saved-bgm-when-they-end)
describes the shared saved-song handoff for reward banners and the dialogue between
them. It is independent of room IDs and gift IDs. The three tracking bytes occupy
existing `WorldState` padding.

The inn sleeping tune is song `2B`; scene 138's original script 183 starts it at
`05E0`. Its fading reverb eventually falls below a whole step of the GBA's byte
output. The SNES mixer's quiet, unvoiced tail now carries fractional output error
between samples, keeping the average signal instead of dropping it into isolated
rounded steps. Exact zero clears the residual and remains silent. The byte converter
retains ordinary rounding for voiced sound, full-volume output and the DS mixer.
Voice gain precision is covered separately below. Source samples, sequences and
envelopes are unchanged.

The byte converter retains its rounding and soft-clip arithmetic. Its compact loop
is verified against that arithmetic for every slice size from 1 to 71, both output
shifts, both channels and clipped samples. A quarter-step test signal retains its
average, while exact silence and voiced output stay unchanged. The correction
runs from cartridge code; the converter remains resident ARM assembly.

## Budget and verification

The cartridge grows from 33,422,296 to 33,423,400 bytes, leaving 131,032 bytes under
32 MiB. `WorldState` remains 90,064 bytes. Total EWRAM remains 260,776 bytes; IWRAM
is 30,720 bytes instead of 30,672. The shared mixer and actor paths retain their
existing hot-path attributes. No additional expansion or map buffer is allocated.

The combined Lavos scene-entry trace changes from 255,093 to 255,000 cycles. Its
900-frame battle replay records 900 commits, no late commits or over-budget
frames, no avoidable clipping, and a maximum of 214,841 work-plus-IRQ cycles.
The complete Dorino rest fixture measures at most 257,898 main-frame-plus-audio cycles,
against the 280,896-cycle frame budget.

The shell packet read back from the linked cartridge expands byte for byte to the
extractor's 15,744-byte graphics block. The map's extra two tile rows use the same
existing 2 KiB screen block; its additional copy is covered by the lower measured
combined scene-entry cost.

Reproducible focused checks:

- `python tools/checks/test_lavos_shell_details.py`
- `python tools/checks/lavos_shell_stage_test.py`
- `python tools/checks/test_battle_pose_camera.py`
- `python tools/checks/test_camera_handoff.py`
- `python tools/checks/test_reward_music.py`
- `python tools/checks/test_audio_tail_precision.py`
- `python tools/checks/dialogue_swap_close_test.py`
- `python tools/checks/inn_rest_route_test.py`
- `python tools/checks/dialogue_video_test.py`

Build and full verification use `python tools/build.py`, `python tools/build.py
--tests` and `python tools/verify.py`. The additional strict warning pass is clean
for audio and world code. The renderer still has existing shadow warnings in
unrelated field-layer, ambient and RGB helpers; its regular warning-as-error build
passes.

## Equipment comparisons and activity controls

The equipment page refreshes the current character's status calculation even when
its item list is reused. A cached list no longer retains another character's
comparison baseline. Marle's Magic Scarf to Sight Scope comparison reduces Magic
from 22 to 20 in the prepared sheet; every other displayed stat is unchanged.
The same status calculation supplies both pages.

Ioka's feast maps the original five dances to L, R, Select, Start and B, with A
stopping. Its prompt names those GBA controls. The Fair's dance retains its
separate A/B/L/R mapping and the distinction between dancing and running with B.
Both mappings execute in the ARM activity-control check.

## Battle sprites, formations and portraits

CF:EAAD retains the battle OAM attribute in $A5E3 after an action closes. The native
renderer now chooses that priority before OBJ overlap masks are made and retains
it through victory, instead of returning to the field's upper/lower priorities.
This prevents a previous Ice action from leaving pieces of Crono's victory sprite
hidden behind foreground tiles. Ice's blue-violet crystal palette itself agrees
with the original cartridge; its palette words and source tile data are unchanged.

C0:0617 accepts twelve eligible objects, including hidden replacement forms. The
native scan had stopped after six. The corrected scan retains formation seats and
hidden forwarding, and follows the original twelve-object limit. Ogan's original
AI reaction tests the Fire element and transforms to Goblin 113. Both Fire and
Flamethrower carry that element; neither is deliberately exempted.

Gran and Leon use the boy portrait while their source sprite is 53. Their creature
forms retain the other portraits. Scene 119's young Glenn and Cyrus use the boy
and Fritz portraits belonging to sprites 53 and 48. Scene 206's first plural
Knights line uses the same soldier portrait as the following singular line.

## Cutscene framing and colour math

The Cyrus memories reframe inside the original 224-row source view to include the
visible protagonists' opaque bounds. This includes E7's held camera: in scene 205,
the Magus dialogue crop moves from y=110 to y=84, showing his head; scene 135's
bridge crop moves from y=96 to y=76, showing Cyrus. Source movements, E6/E7 targets
and event waits are unchanged.

F1 selects CGADSUB 17, which omits source BG3's dialogue. Its native window and
portrait palettes now retain ordinary screen brightness without F1's fixed-colour
addition or subtraction. The window gradient uses the same brightness-only curve.
This applies to the Grandleon's repair, Cyrus's memories and the Frog King scene.
The F0/F1 timing clocks still match their source-executed signatures; programmed
screen flashes and full-screen fades are retained.

The Gate aperture masks the wardrobe's background art, leaving both Gate OBJ
pieces (source sprites 94 and 95) intact. An additional OBJ cutout had removed
parts of the swirl. Scene 36's imageless room object also uploads the final three
Gate palette colors through C0:49F8; these writes now reach the shared source-180
palette instead of being discarded. The tail is `4CE4, 4084, 3043`, completing the
15-color rotation without black wedges. The source circle, scroll origin and
BG3 window ownership retain their source comparisons. Nine Gate scenes cover
Medina, both forests, Truce Canyon, Bangor and Proto Domes, Tyranno Lair's ruins,
the small cave and the Telepod exhibit. The cartridge occupies 33,422,976 bytes,
424 fewer than before this correction, with no added RAM buffers.

## Maps and audio precision

The Forest Maze's four-cell north passage is marked across its full width; the
unreachable row above it is hidden on Select. The exit record itself is unchanged.
A 24-frame comparison of left-side shadow pixels in scene 282 agrees with the
original tile and palette animation: 13,302 checks across scenes 112, 166, 169 and
282 pass.

Select now samples live scenery OBJ pieces as well as live background maps.
Fiendlord's Keep and Vynega's Fort are scenery sprites rather than map
cells. The scenery's source palette rows 0-3 occupy bitmap indices 128-191, below
the existing title colours; party miniatures and moving wildlife are excluded.
The same source pieces, flips and 5/32 scale apply across eras, without new assets
or RAM buffers.

Voice gain multiplies the level, DSP envelope and volume before rounding, instead
of discarding fractional precision between the two volume factors. This restores
quiet decay steps in the sleeping tune and low-level instrumental passages,
including Wind Scene, without changing samples, sequences, tuning or soundfonts.
The product fits unsigned 32-bit arithmetic. The pendulum's end-of-sound and echo
tail handling is unchanged.

A sealed-box controller fixture in scene 12 holds its sound-polled notice through
song 2E despite repeated A presses, then permits the event to restore its BGM.
Its source EE wait is preserved and stays outside the automatic reward-BGM handoff.

Final verification passes all source checks, 12 ARM unit parts with 2,610,442
assertions, and the 804-check checkpoint replay. Of 130 replay screenshots, 129
are byte-identical to the baseline; only the intended Lavos shell image differs.
The focused inn route and 900-frame Lavos runtime checks pass on cartridge SHA256
`29142db828db1ed5489c911373b6c91865855d6455a2fd610eb3ba542e3d74df`.

## Fiendlord's Keep reveal and optional boss stages

Scene 165's tower reveal uses the original E6 half-pixel upward scrolls at
body029F, 02A6, 02AD and 02B4. The party stays below the view. Its handheld crop
now stays at the offset it had when the reveal began, rather than shifting from
middle framing to a lead-preserving hold during the pan. The prepared entrance
trace starts the pan at frame 452, y=414, crop=14. It remains monotonic upward
through the reveal, retaining the original scroll and wait commands. The ARM
camera-handoff fixture covers the same full source-y range from 400 to 48.

Settings offers Enable 3D Bosses; see [settings.md](settings.md). Turning it off
prevents stage preparation, perspective rendering and Magus's closing/opening
curtain, and restores his regular effect and palette paths. The DS Eclipse and
SNES Lavos rooms use their existing flat assets. No duplicate graphics or RAM
buffers are added. Prepared saved settings exercise both modes through the start
of all five fights: Magus, Dream Devourer, Lavos shell, inner body and core.


## Activity controls, shared effect storage and subsequent reports

Ioka's feast remaps A to the source dance key and B to the source stop key only
while Crono's function at body00D7..0103 is active. Select/Start represent X/Y in
that function and return to the field menus afterward. Dialogue retains ordinary
A acknowledgement. The Fair dance keeps its separate mapping.

Settings uses the existing list scrollbar. Ayla and Kino's 32x32 eye shades are
native palette overrides: no indexed pixels, pupil glints or non-eye colors change.
Scene 151 messages 23-26 explicitly keep Gran and Leon's revealed portraits after
fusion, when the original sprites return to the boys' sprite 53.

The Keep's entrance hall has disconnected three-cell collision shelves under the
statues beside its middle staircase. Select hides columns 8/14, rows 13-15 in all
seven copies of the shared map. Collision and the staircase are unchanged. These
six additional hidden rectangles occupy 30 source-table bytes before linking.

Converted battle BG3 blocks borrow raster scratch. Title initialization and Extras
picture decoding now release that ownership before writing it, as the time-tunnel
overlay already did. Release also discards queued/prefetched bookkeeping. Cache
validity includes the GBA palette bank and Magus-stage mask context, since those
are embedded in converted screen words. The ARM ownership fixture checks reuse,
bank changes, stage changes and release. No new buffer or hot-path attribute is
introduced.

The real Flea fixture first defeats the decoy, then runs twenty ordinary queued
techs with eleven Ice casts. HP/MP and status are refreshed only in this synthetic
graphics stress fixture. Ice's frame-240 map, tiles and palette agree after the
preceding Fire, Flamethrower, Lightning, Napalm, Lightning II, Fire II, Luminaire
and Flare actions. This does not reproduce the reported disappearance; earlier
battle/scene state remains part of that investigation. Frog's fresh Magic Cave
ready assemblies were also compared with the original OAM and uploaded tiles.
The original selected stance includes its raised hand unit. A separate stale
fragment across later poses remains unconfirmed.

Scene 474 enters the inner Lavos room with DF at body062C, preserving darkness.
A direct reload lacks that transient flag. Scene 475 now retains the same dark
entry and lets its own F0/FF reveal the room: the native capture stays at brightness
0 until frame 24, then rises to 15 at frame 248. It does not run an automatic
fifteen-frame arrival fade first. The doorway route runs separately through the
source transition.

An oversized battle formation retains its last action view during up to 48 idle
frames. This prevents an immediate neutral-return/next-hit reversal without
holding a new action: its first camera update computes the new actor/target view.
The additional byte uses existing WorldState padding; sizeof(WorldState) remains
90,064 bytes. ARM checks cover a held idle gap and an immediately different actor.
The Cursed Woods lower encounter runs 2,789 battle frames on both cartridges;
idle target changes fall from 26 to 18 with the same input and synthetic HP upkeep.
Peak work rises from 158,507 to 158,553 cycles, with no over-budget frame. Mean
work rises from 87,553 to 87,599 cycles. The normal inner-room doorway brightness
trace is identical before and after this change; direct reload now matches it.

The full verification run passes all twelve unit parts (2,610,658 assertions) and
804 checkpoint checks. Its one source-audit failure was a stale menu-gate evidence
reference after moving the condition into field_menu_keys_allowed; the reference
was corrected and its fifteen-test suite passes. Of 130 replay captures, 125 are
identical to the pre-change baseline. The differences are the Lavos shell/inner
stages, Guardian's held battle framing, and the captured arrival-fade phases in
Dream Warning and Ioka Chief. No capture is missing.
