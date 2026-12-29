# Leene Square: original event inventory

The supplied USA SNES ROM is the authority. `tools/checks/leene_event_inventory.py`
decompresses the six original scripts and preserves every distinct function
entry and conditional path in `build/re/leene-events/inventory.json` and
`functions.txt`. The source is SHA256
`06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`.
This inventory describes original content. It does not by itself establish
that every branch has been played successfully on the GBA.

| Original scene | Script | Objects | Bytecode bytes | Features |
|---|---:|---:|---:|---|
| 5, lower square | 27 | 29 | 1641 | Race, betting, strength bell, three shops, fair conversations |
| 439, Leene's Bell | 74 | 32 | 1756 | Marle, pendant, cat, lunch, candy, drinking, point exchange |
| 6, Gato | 111 | 9 | 240 | Challenge, battle, victory/defeat, points |
| 7, dance | 112 | 16 | 234 | Four dance inputs, performers and spectators |
| 434, Tent of Horrors | 71 | 24 | 2140 | 10/40/80 point games, prizes, later Clone quest |
| 8, Telepod | 28 | 29 | 2216 | Demonstration, Marle's pendant, gate, Crono's pursuit |

All six programs and their sprite IDs are already present in generated
cartridge data. Every opcode number used in these programs has a native VM
handler. Every source static `AC` assembly used by the initialized objects
is among the extracted sprite animation assemblies. No new event language,
desktop engine or screenshot-derived map is necessary.

## Activities and state

Object IDs below are hexadecimal; positions are original map pixels at the
sprite's feet. “Activate” means face the object and press A. Coordinates for a
test entry should be a few pixels away from the object, facing toward it.
The packed `global` bytes are original `$7F0000` addresses. Points are byte
`global[0x52]`, capped at 200 by the scripts. Cat food is `global[0x5F]`.

| Scene / object / original PC | Interaction and source behavior |
|---|---|
| 5 / 08–0B / 0271,02B5,02F9,033E | Steel Runner, Green Ambler, Catalack and G.I. Jogger traverse the original eight destinations. Controller object 00 changes their speed from RNG. They do not accept conversations while racing. |
| 5 / 0C / 03BD | Race announcer at (512,500). Choose to guess, then one of four racers. The following result awards 20 points for the correct guess. Locals 16=chosen racer, 06=winner, 19=payout pending; 0E marks race underway. No entry fee. |
| 5 / 0D / 0438 | Spectator at (616,592) supplies a hint based on the current RNG-selected favorite. |
| 5 / 0E / 046C | Melchior at (440,464). Opens original shop 0. With Marle present, the pendant request has its own choice and trial flags. Accepting the request sets `global[0x55]` bits 4 and 0. |
| 5 / 10 / 04C4 | Merchant at (304,500), original shop 16. Early conversation with Marle can unlock the Telepod entrance through `global[0x55]` bit 7. |
| 5 / 18 / 05BF | Merchant at (240,596), original shop 17; same setup hint. |
| 5 / 11,16 / 04E2,0579 | Rumor/happy-life conversations and Marle's reaction; early setup hints can unlock the Telepod entrance. |
| 5 / 12 / 050B | Tent guide at (664,496) reads the current points into the displayed number. |
| 5 / 19 / 05D6 | Strength game instructions at (56,576). |
| 5 / 1A / 05EA | Strength bell at (88,560). Requires facing up. Moves the player backward while polling held A, then forward while polling held A; the two measured durations determine success. Awards one point. The moving marker uses actual vector motion. |
| 5 / 0F,13,14,15,17 | Welcome, runners, kingdom history, rare goods and war conversations. Most have later Princess-recognition alternatives. |
| 5 / 1B,1C | Later Princess-recognition/return-to-castle events. Their guards are source story/disguise flags, not unconditional early events. |
| 439 / 03 touch / 0210 | Bump into Marle: collision poses, dropped pendant, bell/sound, dialogue and story 6. |
| 439 / 0F / 0473 | Pendant at (488,144). Original item D6 and pickup/trial flags; taking it before checking on Marle is distinct from checking on her first. |
| 439 / 03 activate / 019A | Return pendant, agree/refuse, ask to accompany, name Marle, join party and story 8. Refusal loops stay in the original bytecode. Her jumps use action 0B (crouch 15, up 5, up 10 frames). A one-shot `AB 0B` skips step 0 as every new field action does (C0:C98D), so after "Now, lead on!" she is in the air for 15 frames and then stands (SNES oracle, `route-pendant` with the route's inputs). |
| 439 / 0C / 0316 | Girl at (616,224). Reports missing cat until the cat's sampled X exceeds tile 0x25, then thanks the player and sets returned-cat flag `global[0x54]` bit 0. Talking before helping sets bit 1. Marle reacts when applicable. |
| 439 / 0D / 0394 | Cat at (184,192), initially tile (0B,0B). One activation toggles follow; another activation frightens it away. Follow uses source target movement. Girl recognition uses the actual cat position, not a synthetic quest completion. |
| 439 / 0B / 0302 | Lunch owner patrols (152,224)–(152,288) and warns that he is eating. |
| 439 / 1C / 0648 | Lunch at (120,272). Original full-party recovery, food hides, `global[0x54]` bit 2 records theft, and Marle reacts. |
| 439 / 0E controller / 03F9 | Candy trip triggers near the northern passage after joining. Marle stops the player, approaches the counter, asks for candy, waits and rejoins. Impatience clears `global[0x55]` bit 3. The original priority changes let the counter cover the appropriate part of Marle. |
| 439 / 10,11 / 049F,04B4 | Setup guards block passage until `global[0x55]` bit 7 is set by a setup conversation. |
| 439 / 1B / 0551 | Drinking vendor at (680,240). Crono or Ayla may participate. The original cadence becomes 1, local 1D starts at 80 and decreases once per polling visit, and edge A counts toward eight cans (64 taps). Success gives five points; failure reports floor(taps/8). Cadence restores to 3. No separate host timer. |
| 439 / 1E / 0694 | Exchange at (320,148). Ten points buys 50 G; insufficient points leaves both totals unchanged. The source choice is on the second page. |
| 439 / 0A,1D,1F / 02E5,067E,06C0 | Gato directions, closed merchants at later story, and yes/no gossip. Most have later Princess-recognition alternatives. |
| 6 / 08 / 00D0 | Gato at (136,144). Opens challenge song and battle 0x92; party scatter/regroup stays in source events. Defeat reads original loss flag `global[0x1EC]&1`; victory grants 15 points and the original cap message. Repeatable. |
| 7 / 00 continuation / 0001 | Four source edge buttons choose four party dance routines. Each uses the original action/count/delay. The GBA maps A/B to the two unavailable SNES face buttons, with physical L/R retained. |
| 7 / 08–0F | Musicians, dancers and spectators use original looping actions and conversations; source tutorial text gets button-name adaptation only. |
| 434 / 0B / 0546 | Norstein Bekkler starts at (136,128). Menu offers 10,40,80 points or Cancel. All point checks and debits stay in original scripts. |
| 434 / 0A function 3 / 029C | 10-point guessing game. Three soldiers introduce themselves, change positions, then a named target is requested. Correct activation awards the current leader's Poyozo Doll via `global[0x5D]` bits 0–6, or two cat food on repeat. Wrong choice ejects the player. |
| 434 / 00 function 3 / 0028 | 40-point mimic. 22 randomly selected prompts; R/L/A/Y input distinguishes four original poses. Correct full sequence awards a leader Clone (`global[0x5E]` bits 0–6), or ten cat food on repeat. Select supplies SNES Y. |
| 434 / 0B / 0595 | 80-point monster game requires a second party member. One player alone gets the original refusal without point debit. Three front markers (0C–0E) throw party members at three advancing monsters (0F–11); the blue light object 08 raises the hostage. A monster reaching the flame threshold causes failure. All three returned to cages gives a cat on first win (`global[0x5D]&0x80`), then 25 cat food. |
| 434 / 0A function 7 / 049B | Later missing-Crono Clone challenge uses the same mimic sequence, and shorter survival raises the purchase price. The original script's story trigger and gold checks remain; it is not an early fair unlock. |
| 8 / 00,0A,0D–1C | Original Taban/Lucca setup, Crono's optional demonstration, Marle's demonstration, pendant reaction, machine adjustments and crowd choreography. Gate effect requests are FF90/91; FF80/81 enter the tunnel. Original scripts transition to the canyon, where the next story continues. |

In the monster game, the blue light is **object08**, at source foot position
(40,148), not the object09 Clone used by the mimic game. The hostage function
shows object08 when its 16-bit local12 counter reaches178 (`0xB2`). Activating
the light invokes party slot1/function8: an upward112-frame vector completes,
then subtracts112 from that counter. Its source hide command prevents another
activation until the light is shown again. The source threshold288 (`0x120`)
ends the hostage sequence. Source locals are indexed in words; local12 occupies
bytes24–25 of the local page.

## Input evidence and adaptation

`build/re/leene-events/rea-input.json` retains direct REA bytes for the original
input family C0:66E5–6787. The opcode jump table is at C0:5D6E. Source held
buttons 34,35,36,37,38,39 are A,B,X,Y,L,R; edge buttons 3F–44 have the same
order. Edge handlers read the latched `$0151` bits and consume the taken bit
with TRB. The native host must keep an edge pending across VM opcode-budget
visits, rather than regenerate it from the current physical keys each visit.

Only two instruction strings require a handheld button-name adaptation:
scene7 table1EE300/index3F (dance) and scene434 table3CBB96/index4C (mimic).
The original event bytecode remains unchanged. Tent scripts do not test SNES
B, X or Select, so mapping Select to Y loses no Tent action. Dance scripts only
test X,Y,L,R, so mapping A/B to X/Y loses no dance action. Strength/drinking
continue to use ordinary A.

The field host applies that mapping only outside dialogue. A still activates
nearby people and confirms their pages; directions+B still runs in the dance
area. Physical L/R remain independent. Both activities set the original
menu-disabled byte `$0110`; Start and Select respect it even between dances and
while moving in the Tent. Location entry clears it before the next script
initializes, along with the source accumulated-input latch `$0150..0151`.

## Runtime corrections

The source edge latch retains a quick tap until its opcode consumes that
button, including taps between the object's cadence visits. Held and edge
tests cover all six source buttons independently. The handheld supplies two
virtual face buttons only at the field-host boundary.

Animated vector opcode92 restores idle on completion (C0:4E85/568B), while
9C/9D retain the held assemblies used by the bell. A zero-duration vector
issues its original completion ticket but integrates no movement; the ROM's
C0:AA11/AAFD check the zero counter before adding velocity.

Gato's defeat must resume his original loss song. C1:813D writes outcome1 to
`$7F01EC`; C0:0298 tests `$2A1F & 20` to continue a scripted loss. His original
`D8 92 20` has this permission. The native battle now returns that outcome
without rewards instead of remaining on its defeat screen or replacing the
outcome with0. Ordinary battles retain their existing defeat screen. The
common exit clears KO status and floors zero-HP character sheets to1, matching
C1:EAE8 and CF:FCCF. REA bytes are retained under
`build/re/leene-gato-*-evidence.json`. The complete general game-over/reboot
sequence remains outside this Fair-specific correction.

Gato's damage group7/formula0 dispatches the original one-damage result.
His tech0x10 now has its own stationary singing poses, five independently
moving original note effects, sustained target flinch, singing sound and
late damage marker. The source program, native playback and remaining
upload/palette-history limits are recorded in [Gato's song](gato-song-animation.md).
Other unsupported combat tracks still require their own implementation.

## Reproduction scope

`python tools/checks/leene_event_inventory.py` regenerates the static inventory from
the original compressed script pointers at 3CF9F0 and scene headers at360000.
`python tools/checks/test_leene_content.py` checks original script identity, complete
cartridge inclusion, all sprite loads, required static assemblies and source
game cost/reward branches. This is an asset/content integrity check.

The focused ARM event-VM suite passed 3,295 assertions covering the original
bell, drinking, exchange, lunch, dance, Tent10/40/80 success/failure/repeat
branches, blue-light rescue, race payout and cat flags. Those tests invoke
native VM activation/movement primitives; the separate controller suite below
checks the actual world interaction geometry and movement on the GBA.

`tools/checks/leene_route_test.py` provides cold-boot controller fixtures for the bell,
drinking success/failure, exchange success/insufficient funds, lunch recovery,
four dance actions, Tent10/40 first/repeat prizes, Tent80 solo refusal/failure
and first/repeat wins, race selection, cat following/return/scaring and all
three shops. Select cases with repeated
`--case` arguments and pass `--base-save build/oracle/early-scene-bedroom-seed.sav`.
Its incremental report is `build/leene-route-test-report.json`. Availability of
a recipe does not mean that recipe has passed; inspect the recorded result.

The complete 21-case native replay passed 129 controller checks on playable SHA
`4f674195de022fb200506a4761c92badfdfcae28b02a0a459af5bfe2a158ce98`.
This includes actual 80-point first/repeat wins, all 22 mimic prompts, returned
and frightened cat branches, all four dance buttons and all three shops.
No source VM fault or sampled CPU cycle-budget overrun occurred. The maximum
frame-plus-audio sample was 267,846 of 280,896 cycles. The report retains the
initial 7–8 PPU-frame Continue load and isolated 2–3-frame scene/menu transitions;
ordinary activity updates are overwhelmingly one PPU frame each.

ARM VM tests and controller-driven GBA tests are separate functional evidence;
their reports should list which success, failure and repeat branches they
actually exercise. A prepared FRAM fixture can set scene-entry metadata,
roster and saved points before cold boot; subsequent live game WRAM remains
read only. Do not treat a fixture as uninterrupted New Game playthrough proof.

The complete verification run passed on this build:
46,751 ARM assertions, the 129 Fair controller checks, 30 Gato outcome checks
(three victories including a revisit and point cap, plus one real defeat),
416 save-menu presentation checks and 62 world-label checks. The uninterrupted
opening replay passed 462 route checks and 302 Marle choice-pointer checks.
Gato's zero-base song formula is additionally checked by two original-65816
leaf tests and a genuine neutral-input SNES replay. The saved identity and
report index are `build/re/leene-square-verified.json`.
