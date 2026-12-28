# Field control, fades and camera audit

This audit covers the current `grandleon-advance` catalogue: 489 SNES field
programs and 126 generated DS programs, including their relinked Sanctum and
Vortex edits. `tools/checks/field_control_audit.py` records each encoded movement,
control, position, display and camera instruction with its scene and PC in
`build/field-control-audit/inventory.json`. Admission is not proof that every
branch executes correctly or can be reached through earned play.

## Corrections

| Fault | Source rule | Correction |
| --- | --- | --- |
| A room inherited a party-return or pushing latch. DA could wait for a completion counter erased by the load, or a new push could be refused. | C0:0BF2 clears `$0154`; bit 0 owns party return and bit 1 owns pushing. The loader also clears `$0117/$0138/$0153/$0162`, initializes `$0163=80`, and clears the contact record at C0:0C46. | Reset these before the new room's actors and functions are initialized. |
| The previous contact object could receive an immediate A press in another room. | C0:0C46 initializes `$01EB=80`, meaning no object. | Clear the contact and distance on entry. |
| Literal writes changed the facing/action mirror without changing the live actor. | C0:67D7 writes directly to the addressed actor byte, without restarting its animation timer. There are 22 writes in scenes 226, 273, 275, 280 and 289. | Propagate 4A–4E writes to facing or retained action, respecting held and finite animation ownership and retaining timers. |
| DS E2 discarded destination bit 9 when reading locals. | Overlay 4:0212E9CE–D2 applies the 3FF mask at 0212EA38. | Retain ten scene bits for DS and nine for SNES. No current imported DS program uses E2; this is a latent defect. |
| DS 85 was treated as an E7 corner seek and its third operand as speed. The village meeting consequently placed its participants above the screen. | Overlay 4:02126FE0 centers a 256×192 view using 02136B40. Bit 7 reads coordinates from locals; bits 0–2 select background reloads. | Center the source view, retain its upload-state barrier, and cut the GBA crop to that view without changing `$011F` or taking E7's seek latch. |

`tests/event_control_tests.inc` checks room entry followed by an actual DA and
built-in follower return, and literal instructions from the five affected
source programs. `tools/checks/test_field_control_rom.py` independently executes
the original loader and write handlers in scratch RAM. The stale-latch cases
are prepared regressions; an uninterrupted route carrying one across a named
doorway has not been established.

The only current DS 85 commands are `85 1A 18 03`, scene 583 PCs 0D94 and 0E81.
The source corner is (288,272), with the GBA crop at (296,292). The flags select
two backgrounds and the command completes after ten visits. Native tests
exercise both actual commands, dark and bright, and assert corner, crop,
completion and unchanged control ownership. The same camera centering helper
retains the original fourteen-row SNES entry behavior. No battle camera code
was changed.

## Visual comparison

`tools/checks/sanctum_camera_route_test.py` mounts a prepared battery save before
boot and uses Continue and ordinary A presses to execute the original village
controller and meeting functions. It does not patch live event PCs, actors,
WRAM or video memory. Two saved quest states exercise both camera commands.
The original DS map and palette provide a static reference at the corner
verified in the original camera routine; this is not a live DS screenshot and
has no actors. Grandleon's intentional room recolouring remains in effect.

The pre-fix GBA images show empty ground with the meeting cut above the top.
The corrected images show the group around the table; the table and cave
landmarks occupy the source crop positions. Both meeting traces have zero
isolated positive luminance-spike candidates through the camera cut and fade-in.

The captures of both meetings and the static crop are written to
`build/field-control-audit/` when the test runs.

## Fades and flashing

The inventory records 507 SNES brightness commands, 335 brightness waits, 583
fixed-color commands, 53 fixed-color waits and 253 color-window commands. DS has
215, 117, 33, 4 and 3 respectively. Palette programs, actor palette operations,
save-point cues and screen-service handoffs are inventoried separately.

`tools/checks/test_field_fade_rom.py` executes the original brightness and
fixed-color handlers and clocks, producing signatures checked by the ARM tests
in `tests/event_fade_tests.inc`. Coverage is 4,096 brightness start/command
combinations (187,215 clock visits, signature 1BD0117D), and 2,572 fixed-color
cases (80,685 visits, signature BCEE0801). Fixed-color starts are E0 and FF;
rates are 00,01,02,80,81,7F,FF. All 256 commands use the first five rates; the
longest two use commands E0,E1,FF. This is not every possible interrupted fade
or script interleaving.

The current checkpoint replay passes 804 checks while recording 68,375 displayed
frames. Five luminance candidates occur in scenes 439, 8, 244, 424 and 428.
The repeated trace records Start+Select (`keys=12`) on every candidate's dark
following frame: these are requested developer-menu handoffs interrupting an
entry fade. They are not a full-bright frame preceding a scripted fade.
Their captures remain available for review. The detector compares neighboring
video frames, not the next prepared brightness shadow; it is a bounded check,
not a proof that every possible flash is absent.

## Movement, triggers and remaining gaps

The encoded inventory covers 7,900 SNES movement instructions, 7,401 control
instructions and 452 position checks/publications; DS has 2,407, 2,553 and 202.
The camera inventory contains 581 SNES E6 scrolls, 558 E7 seeks and 213 F4
operations; DS has 17 E6, 309 E7, 94 F4, two centered reloads and one local seek.
Some scripts are unused; these are encoded counts, not observed event counts.

The existing source-derived running-trigger list covers the 30 shared-local
ambush rooms. ARM tests enter Cursed Woods at 24 script phases and check that
running springs the ambush and that pausing the publisher stops its refresh.
Contact tests preserve directional feelers, including blocked steps and
coordinate-only objects, independently of A presses. Scripted vectors and
jumps intentionally cross people; generic person collision would block their
choreography. Existing camera tests cover seeks, completion, holds, release,
E6 replacing a seek, single-axis scrolls, scripted walking and world wrapping.

These tests do not establish every story branch or every approach direction.
Source scripts sometimes intentionally require a direction, coordinate, item,
story bit or contact rather than any crossing of a region.

* Eighteen DS A3 display commands, six in each Shade scene 645–647, still advance
  without their display consumer. They are reported as omitted. No native
  control wait is attached to these no-ops.
* Seven DS A2 lower-screen map copies are adapted to the native area map.
* Scene 604 retains an unactivated exit at tile (39,63), destination zero,
  flag 1, raw `273F000100000000`. Its source consumer remains unresolved. This
  is not evidence of a softlock, and no destination is invented.
* The SNES catalogue includes 786 partial display-service instructions and 38
  explicit host requests, mostly palette/composite and color-window adaptations.
  These remain visible rather than being counted as complete port equivalence.

## Verification and cost

`python tools/build.py`, `python tools/build.py --tests`, and
`python tools/verify.py` pass. The latter completes the source comparisons,
12 unit-cartridge parts with 2,604,653 assertions and zero failed parts, the
checkpoint replay and area-map exit replay. The touched C translation units
also pass `-Wshadow -Wmissing-prototypes`; the existing duplicate FACING_DOWN
constant was removed in favor of its identical enclosing definition.

The playable cartridge is 31,830,544 bytes, 544 bytes above the same-revision
pre-fix build. EWRAM remains 259,944 bytes and IWRAM remains 30,680 bytes; no
persistent buffer or field was added. The prepared village's measured entry
profile falls from 329,241 to 329,063 cycles. Its camera step rises from 9,314
to 9,371, while the total falls 178 cycles. Both meeting fixtures reproduce
those values. This measures that prepared entry, not every room.
