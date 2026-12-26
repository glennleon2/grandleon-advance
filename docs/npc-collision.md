# Field actor collision follow-up

The USA SNES image used for this investigation has SHA-256
`06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`.
The retained REA command evidence is in ignored `build/re/`.

## Player approach distance

The source manual player collision is different from the scripted actor mover.
C0:8AB5 and C0:8BC4 probe seven pixels ahead horizontally and four pixels
above the feet. C0:8BF9 probes seven pixels ahead for Up; C0:8D11 probes the
feet for Down. The selected probe is passed to C0:9923, whose two coordinate
comparisons are strictly less than `$00E0` in 12.4 coordinates (14 pixels).
With the ordinary one-member party and whole-pixel aligned starting anchors,
Up and Left stop 21 pixels from the NPC anchor, Right stops 22 pixels away,
and Down stops 15 pixels above the NPC anchor.
It is not a 14-pixel centre-to-centre box. The final party comparison at
C0:9954 supplies carry to the Y subtraction; after Y passes its threshold,
the X subtraction borrows one subpixel. This changes the stopped pixel at an
exact boundary, so the GBA routine now retains that arithmetic. Source-inactive
sprites (`$0F00 == 0`) are excluded as well as hidden and party objects.

The reference source does not justify shrinking the manual radius. Native
tests record all four approach directions and reversing away from contact.
`python tools/checks/snes_contact_test.py` independently replays ordinary controller
input from the recorded original `fair-entry.state`, without ROM or WRAM
writes. Its 24 checks observed stationary fair NPC15 at `(376,623.9375)`:
Up stops at `(376,644.9375)`, Left at `(397,623.9375)`, Right at
`(354,639.9375)`, and Down at `(376,608.9375)`. All four rejected attempts
select that actual NPC; reversing
walks away. The captures and recorded feelers are in ignored
`build/oracle/contact-audit/`. These observations cover that stationary NPC,
not every event mover or map.

`python tools/checks/gba_person_contact_test.py --base-save build/test-fixtures/three-files.fram`
repeats the same four approaches on the native ARM cartridge. It mounts a
checked scene-entry FRAM fixture before boot, then uses Continue and ordinary
controller input. Its40 checks require the exact original fixed-point stops,
the selected NPC15 contact latch, and reversing away without a fault. The
source coordinate mirrors also agree with the visible actor anchors. The Right
route skirts the tent's lower edge; its Y anchor is offset from the NPC while
remaining inside the source contact box. Final
ROM `b0c02174...` passes; evidence is in
`build/oracle/gba-person-contact/replay.json`. This is an isolated stationary
NPC fixture, rather than an uninterrupted story traversal.

Evidence: `rea-contact-and-collision-defaults-mcp.json` and
`rea-npc-movement-correction-mcp.json`, particularly
`ev_cee17283ec34a077813c4d5bdb750023099992d75cc2cf82c93c20868839d9d9`.
The independent carry audit is `contact-runtime-carry.json`,
`ev_7b457aa2965c88c3553de2d886761101715435848f35ca709e39dac56de86ee4`.

## NPC scenery and actor collision

Three concrete omissions were responsible for incorrect NPC motion:

- C0:5846..585A initializes each object's `$1C80` to `$03` and `$1C81` to
  zero before the startup functions. The GBA host previously zeroed both.
  In-party PC loader arms at C0:42A1,4315,43C8 then clear their own `$1C80`.
- C0:ACFD checks the separate mover-solid property (`$7E7040` bit7) when
  `$1C80` bit0 is enabled. A blocked tentative foot retries one heading from
  the original C0:FE00 table. A blocked second attempt publishes zero velocity.
  The port previously emitted the priority pair without applying this gate.
- Target moves call C0:5B95 when `$1C80` bit1 and activation latches permit.
  Its directional 16-pixel actor boxes deflect a blocked heading by `$30`
  once. The port previously skipped this test. PCs are solid candidates in
  the source even though their own scripted mover gate is cleared.

The terrain callback reads the live copied/edited property cache, rather than
Crono's slope and plane check. The two source terrain planes intentionally
differ, including some player-walkable stairs that NPCs should avoid.
Collision-off scripts retain their source behavior. A 7A jump uses the plain
AC69 velocity builder and can clear obstacles. The AA07 burst integrator
continues to apply the source tile-boundary clamp; it is not replaced by a
new per-frame terrain check.

C0:57FE..5812 also initializes speed to `$10`, while the GBA default had been
`$20`. The source default is restored; explicit 89/8A script speeds override it.

Evidence: `rea-npc-movement-correction-mcp.json`,
`ev_c8e9867abbdac0372b7c1afdf06b0903a7bbcb745dc8533233cbd75f1899dd5c`,
`ev_95b6cec9e0d6a2a47277cc06edd2b50195dc821b4680dbd9ff09defeb5cf10df`,
`ev_ba152dcb9bbdf17206dd48fec5a4c91edcdd1f8c4ab08575dae57582a1874a68`,
and `rea-npc-speed-mcp.json`,
`ev_636633c70a9a754e4285a34f833e0ee6cee992d2f06f19e2f69718c67deea256`.

These are static observations of the original executable. Regression tests
execute the native GBA implementation; they do not by themselves prove every
NPC patrol in every original location has been observed end to end.

## Actual patrol comparison, October 23 follow-up

The follow-up audited the current mover implementation without changing its
production collision policy. A direct ROM REA pass confirmed the distinct
dispatch paths at C0:A810, AA07/AAFD, ACFD, and 5B95. Retained evidence:
`build/re/rea-npc-mover-dispatch-audit.json`,
`ev_ca952099bc7b5dfb57329eed72e79e6dacb3ff613c48e418d4fc9e775e507537`.

Fair scene 5's object 20 is a real collision-enabled NPC: its script 27 uses
target moves at PCs `$0530`/`$0533`, retaining the initialized `0D03` gates.
The original SNES was restored at a previously controller-created Fair entry,
then Crono walked to the test positions with ordinary input. The GBA used a
prepared FRAM scene-entry fixture, Continue, and neutral input; actor positions,
event PCs, and game WRAM were read only. The different initialization phases
were aligned before comparing the steady patrol.

| Crono's position | Observed source behavior | GBA comparison |
| --- | --- | --- |
| `(91,480)` | Outside the mover's person probe; X words `1769..2070`, Y `7423`, 88-frame cycle | All 600 consecutive fixed-point samples match at a 21-frame phase offset. This tests terrain and cadence, not person deflection. |
| `(97,480)` | Person probe deflects the patrol up by 14 subpixels; settled X `1766..2074`, Y `7409`, 96-frame cycle | All 600 consecutive fixed-point samples match at a 59-frame phase offset. |

Coordinates in the bounds are source 12.4 words. Comparison reports and their
trace hashes are `build/re/npc-patrol-comparison.json` and
`build/re/npc-person-patrol-comparison.json`. The first captures baseline ROM
`fee575ae...`; the second captures updated ROM `8cf7e2a2...`. Native world tests
now run the actual extracted script and map for both cases, including the
88-word source cycle and the source person-deflection Y result.

Some crossings are explicit source script choices. Fair racers (scene 5,
objects 8..11) issue `0D01`, enabling scenery collision while disabling person
deflection. The Truce residence patrol (scene 114, object 8, PC `$002D`) issues
`0D00`. Gato instead issues `0D02`: his cleanup target move keeps person
deflection enabled and deliberately disables scenery checks. Vector moves `92/9C/9D` call the terrain
velocity builder without calling the target-move person deflector. Jumps use
their separate source path. These exceptions remain intact. This comparison
establishes the two tested patrol situations; it does not establish that every
NPC in every area has been replayed.

## Fair and Gato script audit, October 25 follow-up

The follow-up covers scenes 5, 439 and 6.
`python tools/checks/fair_collision_audit.py` checks these three programs directly
against the supplied ROM and confirms that their generated native bytecode is
identical. Its report is `build/re/fair-collision-audit-20261025.json`.

This corrects the earlier Gato collision-flag description. Scene 6 references
script 111. The ROM pointer-table record at file offset `$3CFB3D` is
`00 00 F8`, selecting compressed packet file offset `$380000`. Its decompressed
packet has a `$0121`-byte prefix. Object 8's startup at body PC `$00C8`
(decompressed packet offset `$01E9`) is exactly `0D 02`; the adjacent bytes are
`0E 01 0D 02 00`. Its cleanup at body PC `$00E4` is `96 08 08`, an ordinary
target move back to tile `(8,8)` with the source foot-center snap enabled.
The native `0D` handler stores that same `$02`, and target move `96` calls
`event_actor_mover_contact` before building velocity. That routine honors bit 1;
the independent scenery check in `velocity` honors bit 0. Thus Gato retains
person deflection on this return. His source script has no roaming field
patrol. Battle movement has its separate battle actor logic.

The lower-square racers (objects 8..11) and object 22 explicitly use `0D01`
and `84 00`, which enable scenery checks but disable person deflection and
actor solidity. Collision-enabled lower-square object 20 and bell-plaza object
11 retain the initialized `0D03`. The source Marle and cat choreography also
contains explicit collision-off paths. Those script choices are preserved;
adding a universal solid-body check would change the original events.

This follow-up establishes script provenance and the corresponding native
dispatch gates. The retained 600-sample object-20 comparisons and four-direction
stationary-person replays above remain the dynamic evidence; this static pass
does not prove every Fair actor's path or every possible party arrangement.
