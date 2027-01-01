# Original-bug and port-regression ledger

Status: research seed, October 20, 2026. Original-game glitches the port fixes are recorded as intentional divergences in [source-divergences.md](source-divergences.md); CT-002, CT-003 and CT-004 are listed there as closed by the native design. Existing control tests verify the new foundation only. Planned regression IDs below are reservations, not implemented tests. External reports refer to their stated versions; each must be checked against the supplied ROM revision.

## Evidence and fix policy

Track evidence and implementation separately:

- **Candidate:** a report exists, but the symptom, version, or mechanism is insufficiently established.
- **Externally documented:** a researcher/patch author or replay supplies technical evidence. Local reproduction is still pending.
- **Locally reproduced:** attach ROM hash, emulator/version, initial state, input/reset timing, expected/actual behavior, and trace or replay.
- **Corrected:** a reviewed native change and named automated test demonstrate the selected result; retain a failing baseline fixture.
- **Verified:** the correction passes the broader related-system matrix and the GBA runtime check. This is the only state counted as a completed fix.

Classify each entry as an implementation defect, display/text discrepancy, port regression, ambiguous intended behavior, or deliberate player exploit. The last category describes how a player uses a defect; it does not mean the original developers intended it. Preserve normal mechanics and balance until evidence supports a change. A stronger exploit alone is not evidence that an ordinary mechanic should be weakened.

Fix confirmed crashes, unsafe state, save damage, invalid transactions, and clearly incorrect logic. For ambiguous effects, document the intended behavior and rationale before implementation. Translation, censorship, new content, and preference changes in a bundled community patch are separate decisions. Do not import an entire patch and count all its changes as bug fixes.

## Seed entries

| ID | Report and source | Classification / evidence | Native policy and reserved regression |
| --- | --- | --- | --- |
| CT-001 | Lowest-HP AI selector `0x08` fails to check PC1 HP correctly. [Technical AI notes](https://datacrystal.tcrf.net/wiki/Chrono_Trigger_%28SNES%29/Enemy_AI_Documentation) provide a US-ROM patch location; [Chronosplit's author post, reply 16](https://ff5central.com/slickproductions.org/forum/indexcb39.html?topic=2355.15) corroborates the targeting correction. | Logic defect; externally documented. Local baseline, tie handling, and target-eligibility rules pending. | After reproduction, compare all eligible party members without slot bias. Preserve unrelated AI behavior. `REG-AI-001`: strict-minimum HP in each party slot, permutations, ties, KO/ineligible members, and one-/two-member parties. |
| CT-002 | Interrupted saving can leave partial records, and simultaneous A plus Up/Down can load corrupted data. [inichi's submission and replay](https://tasvideos.org/2240S), “Item duplication,” documents the mechanism. | Save-integrity defect used as a deliberate player exploit; externally demonstrated, not reproduced here. | Validate the exact selected save after navigation, before committing any live state. Use recoverable versioned writes. `REG-SAVE-001`: invalid slots under simultaneous inputs; `REG-SAVE-002`: interrupt each write boundary and recover either the last valid or fully committed record. |
| CT-003 | Simultaneous equipment-slot and character changes can unequip normally required gear. [keylie's submission and replay](https://tasvideos.org/4280S), “Un-equip glitch.” | Menu transaction defect used as a deliberate player exploit; externally demonstrated. | Apply menu changes atomically and validate the final slot/item/character combination. Never use invalid IDs as equipment data. `REG-EQUIP-001`: direction + L/R + A permutations, empty filtered lists, boundaries, and repeated/held keys. |
| CT-004 | Menu interruption during fades can allow movement and inconsistent event completion. [keylie's submission](https://tasvideos.org/4280S), “Fade-out glitch.” | Transition/event defect used as a deliberate player exploit; externally demonstrated. | Define one owner for transition state and commit map/story changes consistently. `REG-EVENT-001`: menu/open/close requests on each exit/fade tick; no unintended movement or early story-flag commit. |
| CT-005 | Third Eye has a discrepancy between menu and battle handling; patch author Mauron reports battle evasion at 2.5× and above 99. [Mauron's post 9](https://gamefaqs.gamespot.com/boards/563538-chrono-trigger/77471633) and [patch author discussion](https://gamefaqs.gamespot.com/boards/563538-chrono-trigger/80513673). | Display/mechanics discrepancy; externally documented. Intended correction is unresolved. | First measure displayed and effective values with controlled RNG. Do not silently reduce the effect to 2× or impose a new 99 cap. `REG-STATS-001`: unequipped/equipped display and battle values across thresholds and other modifiers. |
| CT-006 | An HP-to-1 ability issue and bicycle-race corrections are mentioned by [Chronosplit, reply 17](https://ff5central.com/slickproductions.org/forum/indexcb39.html?topic=2355.15), with insufficient repro detail in the cited post. | Candidates; specific inputs and mechanisms pending. These are not evidence of a generic arithmetic defect. | Locate the original individual fixes and construct baseline cases before specifying changes. `REG-HP1-001` and `REG-RACE-001` are reserved only. |

## First investigation: CT-001

This is the highest-value first gameplay candidate: it has a specific selector, patch-author corroboration, and a narrow deterministic contract. The technical notes identify offset `0x01A50C` in an unheadered US ROM and replacement bytes `D0 05 EA EA`. This is a research locator; this project has not patched the supplied ROM. A native implementation needs a selector correction, not a hard-coded ROM-byte edit. [Technical AI notes](https://datacrystal.tcrf.net/wiki/Chrono_Trigger_%28SNES%29/Enemy_AI_Documentation)

Planned local work:

1. Capture the original selector routine and its caller, party-slot mapping, eligibility mask, and HP inputs in the SNES debugger. Confirm the named offset against the recorded ROM revision.
2. Run controlled fixtures with one unique minimum in each slot, including swaps of identical character records. Preserve both unmodified baseline outputs and a locally evaluated reference correction.
3. Determine tie ordering, missing slots, KO status, and whether the caller applies additional filters. Record those contracts rather than guessing from the selector's name.
4. Implement the native selector, then exercise an actual encounter using it. Require the local baseline to demonstrate the defect before changing this entry to “locally reproduced.”
5. Compare neighboring AI selectors and counter/targeting paths. Only then mark the native correction verified.

## Boundaries and exclusions

No reliable primary evidence for a specific “Magus MDef overflow” or “Scouter status-memory corruption” defect was established in this research pass. These names are not confirmed ledger bugs. A Scouter's strong counter behavior is not itself proof of corruption. Open an entry only when it has a specific report, version, and reproducible state.

Likewise, a save incompatibility caused by a community patch's changed data format is not automatically an original SNES defect. Record it under the responsible patch/version. Original-game, desktop-reference, emulator, and new-GBA defects need separate ownership so a bug in one is not silently attributed to another.

Original timing, equipment bonuses, enemy targeting, minigame scoring, and progression flags must first have baseline fixtures. Preserve an untouched baseline oracle; fixes become narrowly named expected deviations. Release notes may claim only specific verified entries, with test evidence. “All SNES bugs fixed” requires a completed audited inventory and supporting coverage; it is not a current project claim.

## Entry record required for each correction

Store the entry ID, affected version/subsystem, evidence links and source author, local reproduction fixture, classification, original result, intended result/rationale, severity, native change reference, regression IDs/results, nearby-system checks, and GBA/emulator/hardware verification. Keep evidence links near the specific claims they support. Retain rejected reports with their reason so they are not repeatedly rediscovered.

## Port defects corrected during canyon integration

These are defects introduced by the GBA implementation, not original SNES
bugs. They do not change the unverified status of the original-game ledger.

- The VM allowed 32 successful handlers per actor visit instead of the original
  five. This exhausted Truce Canyon's ambush timer during landing. Original
  ROM bytes at C0/0BCA and C0/5A93..5ABA establish the correct budget. The physical
  ARM route now requires a controllable landing with a live timer, then reaches
  the original battle request by walking west; the complete suite passes 7,711
  assertions in mGBA.
- The portal edge builder could write beyond its 224-line output when a circle
  began below the original viewport. The final fill is clipped to the buffer.
  Canary tests cover every byte-sized radius at all four offscreen corners;
  nineteen fixtures compare the original circle routine's output independently.
- The new corpse queue could hang if a queued party action killed an enemy
  whose counter was already armed. Only living combatants serviced counters,
  but the queue waited on dead combatants' nonzero counters too. `die()` now
  clears the killed unit's counter. `test_killed_counter_does_not_block_dissolve`
  reproduces the interrupted-counter state and requires removal of that corpse
  while two other Imps remain alive. It passes in the 9,910-assertion mGBA ARM
  suite; the physical first-fight route still wins, grants rewards once and
  resumes the original event script.
- Victory rewards used unrelated fixed number/label positions, creating
  different gaps for XP, TP and gold. Each reward now renders as one compact
  font line at the same left margin. Actual mGBA video captures are preserved
  in `build/previews/battle-video/`.
- A ready enemy could dispatch its normal physical before finishing its
  approach. The original scheduler at C1:84A3–84BD requires mode1 arrival
  within32pixels and clears the arrival latch as the turn starts. The native
  host now keeps that turn ready while it approaches; when-hit counters keep
  their independent dispatch path. A40pixel native fixture checks the exact
  arrival boundary and a counter from the same unarrived position.
- Marle's choice opcode marked the complete multi-page message as selectable.
  The renderer restarted line numbering on each page, so it drew a pointer on
  narrative continuation lines before Yes/No appeared. `event_dialogue_choice_page`
  now gates formatting and selection to the final original page; rendering waits
  for its text to finish. The actual New Game route checks both source messages
  41 and43 during narrative, options typing and ready selection, including the
  cursor's actual video pixels (`build/animation-story-test-report.json`).
- The first shop implementation rasterized its window picture on each selection
  and decoded padded OBJ pieces for every bitmap frame. Cursor updates took
  thirteen PPU frames. Packed source poses, ROM window pictures and partial cache
  updates reduce selection and animation to one PPU frame across all eight
  designs, including three party members (`build/shop-test-report.json`).
- Marle inherited the generic melee fallback for ranged attacks. Her own native
  driver now follows the original normal, critical and close scripts. The source
  controller tests also corrected reference approximations for moving projectile
  direction, critical's second shot and close engagement. See
  [Marle physical attacks](marle-crossbow.md) for the source traces and limits.

- Native inline copy4E could run indefinitely under GCC14's interprocedural
  register allocation for ARM7 Thumb interworking. The emitted loop retained
  its destination inr1 across `memory()`, whose pop/bx return overwrote r1 with
  its return PC. This was observed at native08002B64/0800078E in the failing
  core ELF SHA256 `bbec2928016e2c9a85c683d006819064781ec5ae979c9719a05f779eaa0bb9bd`.
  `event_vm.c` now disables that optimization while retainingO2; a native
  three-byte inline copy regression requires exact bytes and the next event PC.
  This is a compiler/port correction, with no claim about an original SNES bug.

- Bulk extraction grows the actor catalogue past255. The renderer's old8-bit
  index cache truncated later actor IDs and the world miniature; it also used
  index255 as a missing marker. The cache and miniature index now use16 bits
  and an out-of-range sentinel. A generated-table contract covers every source
  ID and indices above255; final native controller captures exercise later
  fields. Battle framing now uses the same direct ROM lookup, recovering its
  frame budget as the catalogue grows. Final first-battle peak is264,558cycles
  with no observed missed combat commit. This is a port scalability correction.

- Enemy effect records incorrectly inherited the PC participant's bit7 skip
  test. Original C1/D81D compares enemy selectors with FF;128–254 are valid
  headers. The native table resolver now distinguishes these two formats.
  The static census identifies218 affected encoded enemy actions. Original
  instruction fixtures and ARM tests pin representative high-index spell
  damage/RNG and a complete native spell/defeat handoff.
- Side-status predicates combined ailments across units with OR, allowing
  different units' bits to satisfy one mask. The live native host now checks
  each unit's entire requested mask and source status-byte offset separately.
- A skipped first PC effect left the accumulator's miss bit initialized as a
  successful hit. Accumulation now tracks whether each target has received an
  actual resolved effect before combining later participant records.
- Newly supported Charm tracks each enemy's stolen charm/drop availability;
  the victory grant consults that state, preventing a taken drop from being
  duplicated. Native tests steal both items, repeat the attempt and then win.
- Expanding stat reads to include HP bytes must not expand the writable-byte
  contract. Multi-stat actions now validate every destination with the writer
  before applying any store. A native fixture places a valid defence store
  before a read-only HP byte and requires both values to remain unchanged.

- World event cells use C2:32B7's `$1B43` completion flag. Ending an unrelated
  ambient script must not release the event, and `$0281` must acknowledge the
  event mode once per visit so party subscripts do not restart their waits.
  The native host now preserves both ownership rules. Its regression executes
  original world 0 event `$113F`, follows Crono's `$1177` subscript beyond the
  first 24-frame wait, and requires the original event to return player control.
  This is a correction to the port; no original SNES bug is claimed.

- Field sprites sorted by whole-pixel y with the higher object index in
  front on a tie, so followers regrouped onto the leader (the Guardia Forest
  gate, DA) were drawn over Crono. C0:A800 unlinks every object each frame and
  C0:A9CD pushes it on the head of a list per 4-pixel screen row (`$0A80 >> 2`,
  heads at `$0E00`, links at `$0E80/$0E81`), in object order; party slot 1
  (`$99`) and then the leader (`$97`) are pushed again last. The head is drawn
  in front. Within a row the leader is therefore frontmost, then slot 1, then
  the higher index; y inside the row does not matter. `actor_depth` in
  `src/render/render.c` reproduces that key from the source camera
  (`event_source_camera`). SNES WRAM pokes of `$1880` confirmed the row
  boundaries and that the order does not depend on earlier frames.
- Checkpoints after story 54 kept `$1F0` bits 4/5 from the Arris Dome
  recording, so the 2300 A.D. world script (era 2 offset 0x40F tests bit 4)
  loaded the recording globe's grid on BG3 over the map. The story timeline
  now treats `$1F0` as a transient work byte.
- Static `AC` poses outside a sprite's action table fell back to frame 0.
  AC (C0:2F45) names an assembly directly; the extractor kept only frames
  reached through action tables, so scene 30's knocked-down executioners
  (sprite 82, `AC 19`) stood upright. `scene_static_poses` in
  `tools/extract_opening_assets.py` now collects every AC operand per
  loaded sprite across the event programs (662 sprite/pose pairs) and
  `sprite_data` keeps the ones with opaque pixels. Found by
  [movie differential replay](movie-diff.md).
- Plain PC attacks used a native choreography with no sound cues, so
  weapon swings and hits were silent for every character. Attacks now run
  the weapon record's ROM script (C1/45BB), as techs already did; its
  7C/7D ops issue the weapon sounds (C1/61EB). Crono's Wood Sword now sends
  `18 4F` panned to him and the hit `18 40`, matching the SNES request log.
  `tools/checks/battle_trace.py --check` still passes.
- Scene entry runs object 0's function 1 to its 00 (C0:595C). The port
  failed any yield that left the pc in place, so a counted wait (`AD 02`)
  faulted the VM on entry to scenes 333, 361, 411, 414, 416 and 418 (Ocean
  Palace among them). Only a pc that never moves is now a stall. Also,
  `fail()` keeps the first faulting instruction, so a later instruction no
  longer overwrites the cause.
- Battle script op 18 (walk to a role) slid to 16 px beside the target at
  its height. C1/4A71 routes through the arena cells ($7BFD plus each unit's
  foot cell, CC/F110) with a breadth-first flood, and the walker (C1/54C1)
  stops when the target is one or two cells ahead. `approach_step` in
  `src/battle/battle_script.c` ports both; on the Spekkio sweep Ayla's attack went
  from 46 frames of lag to 16. The walker now follows C1/54C1 in full (see
  below).
- Every action's end (op 01) now sends the engine's effect stop, `18 FF`
  (C1/40D3).
- Battle scripts read every combatant's feet as the field foot
  `(fixed_y+1)/16`. `$1D23` is the 12.4 word's whole part, so a unit that
  kept a script-placed field word (`y*16-1`, such as Spekkio or a canyon Blue
  Imp) stood one pixel low in script coordinates, enough to move op 18's
  goal a whole cell. Battle placements (`position()` in `battle.c` and
  `battle_anim.c`) now store `y*16`, whose whole part is `y` under both
  readings; the script reads `fixed_y>>4` (`script_foot_y`) and its write-back
  keeps each actor's fraction, so drawing is unchanged. On the Spekkio sweep
  every unit now starts on the SNES feet and Ayla's attack lags 2 frames
  instead of 46. Op 18's walker also moves whole cells from where the unit
  stands, as C1/54C1 does, rather than to each cell's foot point.
- Ayla's frames that use tiles 1024-1119 were garbled (her seated End of
  Time pose, assembly 159, among 133 such chips). Her graphics are 1120
  tiles and assembly chips index source tiles with 11 bits; the reader capped
  PC graphics at 1024 tiles and the field and dissolve extractors masked
  10 bits. The cap is now 2048 tiles and every chip decode uses `0x7FF`
  (the battle extractor already did). Ayla is the only character past 1024.
- Charm had no result message or sound. C1/E9D5 takes the charm item while
  it is still there (even an empty one), else the drop; C1/BC20 then opens a
  battle system message through CD/01B3: "Got 1x {item}!" or "It was the
  thought that counted..." (CE:EF11 ids 3 and 13). CD/01B3 plays
  D1:EE99[id] (C0 for id 13, none for id 3), opens the window 7 frames
  later, holds it 16 frames plus the message-speed dwell (CD:019D) and
  resumes the battle 16 frames after it closes. The port now shows these
  messages with the same timing and sound, and takes an empty charm item as
  the SNES does instead of falling through to the drop.
- Rock Throw played its normal animation on a miss. A battle script header
  holds two track masks; C1/4459 loads the second set when `$A0B3` is set,
  which C1/4093 copies from `$AE94` bit 6. C1/E8E2 sets that bit on a miss
  when the attack record's byte 11 has bit 6 (a miss on the target's class,
  C1/D2FA) or bit 7 (a miss on evade). `CtScriptAction.alternate` and the
  hit's new `immune` flag carry this.
- Op 18's walker cut no corners. C1/4A71 marks the route E0 back from the
  goal; C1/54C1 then picks each 8-frame step from the cells ahead: straight
  while the route continues two cells ahead, otherwise a diagonal step into
  the cell the route turns into, curved when the cell beside the walker is
  taken (CC:F454/F475), and it stops when the goal is one cell ahead, two
  ahead or diagonally ahead. CF/EC78 moves the walker by CC:F494/F594 per
  frame. The port keeps up to four walkers (`CtScriptWalk`), each with the
  route's inputs as they were when it started.
- Effect-program techs started about 20 frames late. CD/0EBD waits 31 or
  15 frames by arena and then uploads five BG3 sheets, one DMA a frame. The
  port's lead is now 22 + that wait + 10 upload frames, the SNES's own
  minimum; the SNES runs 41-57 frames in all because the uploads slow down
  when its CPU is busy.
- The Arris Dome smoke hid the party. Its scenes put only BG3 on the main
  screen and BG1, BG2 and OBJs on the subscreen, averaged by CGADSUB $44.
  The extractor kept three layer bits per screen and dropped the header
  nibble's OBJ bit (bit 3), so `gba_video._blend` never made OBJs a second
  blend target and the smoke layer covered them. Scenes now carry
  `obj_screens`, and OBJs only on the subscreen join the blend in every
  scene that uses it.
- Battle sprites vanished while an effect ran (the Dragon Tank for its whole
  attack). Effects reserved a fixed 192 tiles at the top of the actor OBJ
  area, leaving 136 tiles; the tank body is one 110-tile frame. Effect cells
  and actor frames now share one least-recently-drawn pool (`obj_reserve` in
  `render.c`), so an effect takes only the cells it draws.
- Field tiles vanished during techs on four-layer maps (Fire Whirl at Mystic
  Mts). An effect lends a whole GBA layer, to its BG3 or to a windowed tint.
  Only the BG3 loan was merged into a neighbour, and only into its empty cells;
  the tint loan (Fire Whirl's effect 0A) merged nothing, and Delta Force there
  lost 182 cells merging SNES BG2 high into BG1 low. Both loans now merge, into
  a receiver of the same GBA priority only, with composite tiles where both
  layers fill a cell. A first version paired the two priority bands of one SNES
  layer, which moved BG2 high rocks behind the actors: Crono drew over them
  during Fire Whirl. See `docs/color-tint.md`.
- Actors a windowed tint leaves out of the colour math rose to OBJ priority 0,
  in front of every field layer, so they crossed in front of high-priority
  cells. They now keep their priority where a field layer drawn in front of
  them covers them.
- World-map objects drew in the wrong order (a dactyl's shadow over the
  dactyl and the party). SNES OBJs overlap in OAM order whatever their
  priority; the GBA ranks OBJs by priority first. World frames now raise no
  entry above the one in front of it before the stable priority sort.
- The 65,000,000 B.C. dactyl checkpoint flashed black. Its arrival script's
  fade-in (C2:2105) ran from full brightness, since the port loads worlds lit
  where C2 loads them black, and stepped past 15 forever. A fade-in that
  starts at full now ends at once.
- Attacking the Guardian walked the attacker into its body, behind its arm.
  The Guardian's cells are walled off, so C1/4A71 finds no route; the SNES
  attacker then stays where it stands. The port headed beside the target.
- Field exits loaded at once. C0:9CF5 marks the exit pending ($0117 bit 7);
  C0:0C8A dims the screen one step a frame while the field runs on (the lead
  still walks), loads at black, and C0:2829 brightens the new field one step a
  frame without input. The port now does the same; the SNES's load time
  between them is not reproduced.
- Scripted location changes loaded at full brightness. The location loader
  (C0/0B92, `STZ $19` at C0/0BA2) leaves the screen dark, and C0:2826 then
  brightens the field a step a frame unless `$011E` is set. Opcodes DE
  (C0/3B45) and DF (C0/3B98) set it; DF is E1 that keeps the new location dark
  for its own script to brighten. The port's loader set brightness 15 and DF
  did not set `$011E`, so the Ocean Palace's cut to the Mammon Machine room
  (scene 423 to 415, DF) showed the room at once where the SNES holds black
  until the room's script fades it in (one step every 9 frames). DF now sets
  `$011E`, and a load with it set stays dark (`world.c` `enter`). Every other
  load of a location brightens a step a frame from black, as C0:2826 does. Until
  then the first one or two frames were lit in full, a flash wherever the room's
  own script blackens its colours at once: Lavos's inner body and core, Giga Gaia,
  Yakra XIII. Input waits for the light only after a walked exit
  (`entry_waits`). In nine recorded SNES movies `$0119` follows this on all 43
  ordinary changes seen in full (1 to 15, a step a frame; one load stalls at 5)
  and all 8 with `$011E` set (black until the script's own steps). The SNES's load time before the script resumes (about
  35 frames there) is not reproduced. Magus's North Cape flashback also returns
  by DF and now fades in from black, so the `boss-magus-ocean` checkpoint's
  battle starts later: its timeout rose from 6,050 to 6,400 frames.
- Users of the shared `menu_cache` scratch could read each other's bytes as their
  own. A fight's layer loans keep palette matches and the Frog Flare warm state over
  the field's wave cache and `FieldRgbScratch.animated`; their merged maps lie in
  `FieldRgbScratch.art`; and the windowed tint loan's queued map (words 1,024-2,048)
  shared words with the field wave raster's pages, which are written later in the
  same frame. Neither side cleared the other's validity. Now the raster pages start
  at word 2,048, after both loans' maps (and the wave cache follows them, at byte
  24,832). A loan that writes the scratch clears `field_rgb_loaded`, and a fight's
  also clears `field_rgb_wave_valid` (`fx_loans_take_scratch`). Composed field
  backgrounds end both loans when they reset the scratch (`field_rgb_reset`). A probe
  over every checkpoint (2,400 frames each, A pressed) saw 9 loan merges and 110
  composed resets, never with the other's data still held, and no windowed raster
  in `menu_cache`: no checked scene showed the hazard. Composed backgrounds and a
  windowed raster in `menu_cache` would still share bytes within a frame;
  no scene is known to use both.
- Fixed: after Crono is struck down, the Ocean Palace beam stayed white while the
  screen faded to black before the palace (scene 423). Sub-screen adds now clamp
  before master brightness as on the SNES (`field_sub_headroom`, color-tint.md).
- Fixed: scene 80 (Leene Square at night, in the ending) halted on entry with
  "Event halted 050 / E4 / 0000". Its initializers set 22 object priorities with
  `8E`, each of which queued an effect nothing reads, and its object 0 function 1
  then copied 14 tile rectangles: 36 entries for a 32-entry queue. `8E` applies the
  priority directly and no longer queues an effect (`tests/test_events.c`).
- Fixed: a spoken text box followed by an `ED`/`EE` sound poll ignored A until the
  sound ended, which stalled the ending at Leene's Bell (scene 81, object 7, body
  `02CC`). Only notice pages wait out their sound now; other text closes on A.
- Open: loading some checkpoints changes one global byte that the compiled row
  and the SNES state agree on, before any of the scene's scripts run on the SNES:
  `$1CF` bit 7 is cleared in `prison-office` and `boss-terra-mutant`, `$1ED` is set
  in `trial` and cleared in `boss-magus-ocean` and `boss-mammon-machine`, `$1A1`
  takes 1 or 65 in `ozzies-fort` and its three bosses, and `$1A3` becomes 6 in
  `boss-melphyx`. The SNES keeps the movie's value through its arrival. Each row
  enters from the checkpoint's own position rather than the movie's door, so a
  scene initializer may branch differently; the cause is not yet traced.
- The 2300 A.D. world checkpoint stood the party in the sea at (192, 384).
  It now arrives where Bangor Dome's world exit puts the party, (216, 440)
  facing down, from the exit record of its previous scene (208).
- The Select map of a world hid the same six top rows for every era, which
  cut off 2300 A.D.'s lowest islands (land reaches preview row 154). The
  extractor now writes `ct_world_map_lift`: per era, the fewest top rows that
  leave its lowest land on screen, never past its highest land, and at least
  six. 2300 A.D. takes 11 rows and 12,000 B.C. 16; the other eras keep 6.
- Marle slid around the bell plaza after a talk while she paced. Her script
  plays action 23 once (AB) at each waypoint; a talk can restart it while
  the previous one still runs. The port then saved the temporary action as
  the return action, as a loop, so she moved with action 23 held. C0:2ED7/
  2F45 keep the return action in $1680 while a finite action runs (FF:
  automatic movement); a finite action that interrupts another now returns
  to that, for every actor.
- The Fair's stairs to Leene's Bell (scene 5, exit row 20) could not be
  climbed. The movement box (C0/5B63, top 19) stops the lead's foot in row
  20, the exit's row, but the exit test took the tile from `y >> 4`, which
  is row 21 when y is a multiple of 16. The exit test now uses the high
  byte of the 12.4 foot point, as the box and collision do, so every exit
  against a movement-box edge is reachable.
- The Dragon Tank's body vanished every other 10 frames as it rolled in.
  Its sprite (403) is size class 3: C0:47E9 calls C0:E12A once at load,
  which composes assembly 0 into VRAM, and the per-frame drawer C0:CAD9
  skips class 3. The SNES steps its walk action ($1681 toggles) but never
  redraws it; assembly 1 is all-zero chips. The extractor now gives the
  three class-3 sprites (367, 403, 471) assembly 0 for every step, which
  also drops their unused frames (256 bytes of cartridge).
- The Tank Head and Lavos Spawn's head were never drawn, so the head's
  cursor fell back to the shared position at the grinder. Their sprites
  (429, 366, 472) lie wholly right of or below the object, giving negative
  anchors, which `CtOpeningSprite` stored as `uint16_t`. Anchors are now
  `int16_t`.
- All Dragon Tank parts' damage numbers rose from one point. CC:EBB0 copies
  each enemy's E4:F600 record bytes 5/6 to $970B/$9716, a signed offset
  from the object (body -8,-24; head +32,-64); the oracle's digit OAM rises
  from exactly those points. Popups now add it for every enemy.
- A hit on the Tank Head flashes a white head silhouette over the body's
  own head art. This is original: the SNES draws the same frame (oracle
  movie battle-dragon-tank.ctm, frame 7494).
- The `end-of-time` developer checkpoint entered scene 464 at (632,639),
  the staging tile of scene 227's `E0` exit, while setting global `5B` bit 0,
  which only the real gate trip sets (scene 227, 0x0551..0x055E, `DD` to tile
  (13,10)). The source camera is seeded from the entry tile (C0:7506) and the
  arrival script moves the party without moving it, so the object activation
  window (C0:A947, `$0F00`) stayed 280px away and the bridge trigger (object
  24) never fired: the Old Man's platform could not be reached. The
  checkpoint now enters at the gate's tile, (216,175). From there the source
  camera follows the party as on the SNES (oracle movie
  battle-unequipped-armor.ctm, gate arrival at frame 14166).
- Spekkio's practice form follows the ROM: scene 465 object 10 reads the
  lead's level ($7E2600 + 0x50*pc + 0x12) and loads enemy E0 (level <= 9),
  E1 (<= 19), E2 (<= 29), E3 (<= 39), E4 (<= 98) or E5, the pink Nu
  (>= 99), with the C0:6467 comparison table. Levels 9, 10, 98 and 99 load
  E0, E1, E4 and E5 on the cartridge.
- The `boss-golem-sisters` checkpoint started the Golem Boss (enemy F3) on the
  bridge of scene 363. The Golem Twins are scene 414, which loads Golem (95)
  twice: object 0 arms object 12 while story < C9 and global $F8 bit 7 is
  clear, and object 12 runs Dalton's scene when the lead walks above tile row
  19. The row now enters at scene 413's entrance (128,463) at story C8 and
  walks up; the boss solver looks for enemy 95 in scene 414 only.
- The `boss-magus-ocean` checkpoint invoked object 9's function at North Cape
  (scene 428) from the cape's foot. The fight started with the source camera
  at the entry, so the formation scan (C0:0617) found no Magus on screen. In
  the ROM, talking to Magus (object 16, tile (7,6)) with global $0138 clear
  plays the flashback (object 9 function 1, scenes 415/423/464), then asks
  "You wish to fight me?" and Yes reaches object 7's D8. The row now starts
  below Magus at (120,143) from the north-cape story state and talks to him.
- After Heckran's whirlpool the party stayed in the sea at (440,400) on the
  1000 A.D. map instead of jumping to Vortex Pt. The world script arms that
  cell's event record a few frames after the arrival, while the party stands
  still. C2:3564 sets $0282 bit 0 on every visit the lead stands tile-aligned
  (C2:39AE) and C2:3264 scans the trigger lists in event mode 0, so the SNES
  fires the event three frames after arming it (oracle: armed at frame 19911,
  fired at 19914). The port only scanned when the party entered a new cell.
  It now scans on every aligned visit, as the original does; a triggered
  event disarms its record, so it cannot repeat. The party surfaces and
  lands at (360,400), as on the SNES.
- Two NPCs (scene 439 objects 16/17) blocked the stairs to the Fair's
  telepod for checkpoints after the first day. They leave once global $55
  bit 7 is set, which Leene Square's first-day events do (scene 5,
  0x04CE..0x05C9) and nothing clears. Checkpoint rows from story 8 on now
  carry that bit; tools/checks/boss_checkpoints.py adds it to boss rows.
- The `zenan-bridge` checkpoint entered scene 133 at story 84. The 600 A.D.
  map has two entrances on the bridge cell (15,28): entrance 0 to scene 133
  and entrance 1 to scene 135. At story 84 the world script has armed
  entrance 1, so play reaches scene 135 (cartridge and SNES oracle movie
  battle-zombor.ctm both enter 135 at (1000,159)). Only scene 135 holds the
  Knight Captain, the Jerky delivery (story 87), Ozzie and Zombor (story
  90). The checkpoint now enters scene 135.
- The Zombor fight never ended once both halves were down. Killing the
  upper half (enemy B3) starts its death reaction (`ai.dying`, counter 4),
  and the result check defers while that reaction is pending. When the
  counter ran out and the reaction did nothing, the battle cleared the flag
  but never re-ran the result check, so with no enemy left to target the
  command menu waited forever (both halves at 0 HP, status 80, phase 2).
  Clearing a death reaction now re-runs the result check when no death
  animation is pending. From the `boss-zombor` checkpoint the fight now
  ends in victory 95 frames after the last half falls.
- Zombor's halves drifted apart. Enemy B3 (foot y 136 in the `boss-zombor`
  arena) has a mover (E4 byte 9 = 42) and its AI arms the sideways modes 13
  and 14, so it stepped up to 14 pixels while B4 (foot y 104, no mover)
  stayed put. The original links them: battle setup (CC:EB70) makes the
  enemy whose E4 record byte 4 has bit 3 set the formation anchor ($AA63,
  $A002 = its seat), CC:EC31 stores every enemy's foot offset from it
  ($AA64/$AA6C), and each frame CF:E75C calls CF:F9D3, which puts every
  present enemy back at the anchor's foot plus its offset. With B3 and B4
  forced into the canyon fight, the SNES moves both B4 seats pixel for pixel
  with B3 while only B3's mover is active. The flag is also set on the
  Dragon Tank's Wheel (94), Son of the Sun (F6) and enemies 36, 38, B5 and
  B9. `battle.c` now keeps the anchor and offsets (`formation_link`) and
  applies CF:F9D3 after every battle frame (`formation_follow`), moving a
  running script's feet as well as the actor. In the `boss-zombor` fight
  both halves now step together, including during attacks.
- Targeting Zombor's torso showed a blank name box. The name table
  (CC:6500, 11 bytes per enemy) has "Zombor" for B3 and a blank entry for
  B4. On the SNES, with B3 and B4 forced into the canyon fight, the target
  cursor shows no name for either half, so the ROM gives no name to copy.
  For the name box, a nameless enemy in a linked formation is part of the
  anchor's body and takes the anchor's name (`battle_unit_is_body_part`).
  A multi-target line counts the body once ("Zombor", not "Zombor x2").
- Denadoro's waterfall drew as dark teal blocks. These fields (scenes 142,
  143, 144, 205; 422 likewise) add the subscreen to BG1 (CGADSUB 01, TS 06):
  the subscreen is BG2 and BG3, and BG2 is also on the main screen. The GBA
  blend made only sub-only layers (BG3) second targets, so where BG2 lay
  under the dark BG1 water nothing was added. tools/gba_video.py `_blend`
  now makes every subscreen layer that is not itself a math target a second
  target. All five scenes go from 1,291-5,515 mismatching preview pixels to
  0 against the SNES composite; the oracle (warped into scene 143) shows the
  same white water and mist.
- The End of Time's pillars of light drew as dark grey shapes. Scenes 84,
  379 and 464 add BG1 to a subscreen of BG2 and OBJ (TM 17, TS 12, CGADSUB
  01); the pillars are BG1 light added to the BG2 floor. The front GBA layer
  merges BG1 and BG2 high priority, and tools/gba_video.py
  `_blend_over_main` made a layer a first target only when every BG in it
  was lit, so that layer drew opaque. A merged layer now blends when either
  BG is lit, as `_blend` already does. Preview mismatch against the SNES
  composite falls from 87 to 3 pixels in all three scenes; scenes 27 and 438
  also gain the merged target with no change (2 pixels). The cartridge now
  shows the pillars white-blue, as the SNES does.
- Two spectators in the courtroom's left gallery (scene 27) stood in black
  boxes. The front GBA layer merges BG1 and BG2 high priority, and a cell both
  fill needs a merged tile. The extractor made them for the stored map only,
  while the room's script copies its spectators in from rows below the room
  (`E5`), so those cells showed the front tile over nothing. `script_map_states`
  in `tools/extract_opening_assets.py` now applies each room's `E4`/`E5` copies
  as well. Of the 152 rooms with such copies, 60 merge layers and six lacked
  tiles: 10, 24, 27, 81, 355 and 357. In the gallery, 259 pixels differed from
  the SNES before and 2 do now. It costs 6,976 bytes of cartridge and no work
  at run time.
- Glass tubes and domes drew opaque in scenes 97, 98, 404 and 451. These rooms
  add a lit BG to a subscreen of BGs that are also on the main screen, and
  `_blend_over_main` gave up on the blend whenever any of those lay in front of
  the light. A layer in front hides the light on both machines, so the room now
  blends when some target lies behind it. Mismatch against the SNES composite
  falls from 1.4-3.8% of the sampled pixels to 0 in all four.
- The Mountain of Woe's haze (scenes 392-394) drew as a dark octagon with a
  hard edge. The haze is BG1 on the subscreen, added to BG2 and BG3, and it
  lies in front of BG2 on the GBA, where a second target alone does nothing.
  A plain sum is the same in either order, so `_blend` makes such a layer a
  first target too when every main BG is lit. Mismatch falls from 29% to 0 in
  the three rooms; no other room's blend changes. Rooms that average their
  layers keep the older rule: the GBA would also halve
  the light over an empty subscreen.
  Rooms with a layer that merges two BGs keep it too.
- The Vortex caves 601, 648, 663 and 664 lost their drifting light over most of
  the rock. The DS adds the light at full weight: its display registers hold
  BLDCNT `1E41` and BLDALPHA `1010` there. `_whole_sum_plan` in
  `tools/gba_video.py` puts the light in front, so each sum lies in two adjacent
  layers. It falls on the actors too, as on the DS. Rooms 578 and 581 use the
  same settings and take the same order.
- The mist of the Vortex rooms 595, 597, 624, 661, 662, 665 and 666 covered half of the
  screen. The DS averages it over the whole room (BLDALPHA `0808`), but only its
  high-priority tiles lay in front of the ground; the others were drawn behind the
  waterfall. `_whole_sum_plan` now takes an averaged light as it takes an added one.
- The mountain room 626 drew its haze as a dark octagon. It has five bands for
  four GBA layers, so the ground was merged with the haze. BG3's low band never
  shows behind BG2, which is opaque over its whole map; `build_scene` drops it
  when a room needs a merge, and 626 gets the plan and blend of scenes 392-394.
- Actors in 626 and 392-394 stood clear of the haze over the middle of the
  screen. Only the subscreen shows them, so the DS (BLDCNT `1649`) and the SNES
  add the haze to them. On the GBA that haze lies behind the ground and cannot
  reach an OBJ. `actor_light` in the scene record names the background colour
  nearest to the haze's mean, and `obj_palette_write` adds it to every actor
  palette. This is an even tint in place of the haze's texture, which spans two
  or three steps a channel. Near the screen's edge the vignette is added as well,
  so an actor there is about four steps of 31 too light.
- Scene 395 drew its haze at the actors' own priority, which puts an OBJ in
  front. `_blend_order` now puts a lit main stack in front of actors that only
  the subscreen shows, and the blend lights them exactly. The other 20 SNES rooms
  with such actors (57, 87, 129, 130, 132, 151, 209-211, 214-218, 220, 221, 226,
  241, 242 and 344) already had
  the light in front of them and the OBJ target set.
- For all of these, mismatch against the room data falls from 26-99% of the
  sampled pixels to 0, apart from a few shades that the palette rounds by one or
  two steps. Of the 495 SNES rooms scored only 395 changes its layers. Checked by
  `tools/checks/test_vortex_light.py`. The DS captures come from melonDS DS 1.4.0, with
  a room exit pointed at each room in memory.
  The cartridge grows by 96 bytes. Over 360 updates no room misses a frame:
  scene 601 averages 109,353 cycles against 129,928 before, and 626, 392 and 395
  are unchanged. All 128 checkpoint replay pictures are identical.
- The Blackbird (scene 366) flew without the cloud drifting over its hull. BG3's
  cloud is added to BG1 only, but BG2's opaque sky lay between the two.
  `_blend_order` now puts BG3 directly under the hull, and
  `hull_light_registers` in `src/render/render.c` opens a window over the hull on each
  line, so the open sky takes none of it. The window is one run a line, which
  covers 97% of the hull; thin masts and fins outside it stay unlit. Mismatch
  falls from 31% to 0.13%. `tools/hull_light.py` measures the hull, and
  `tools/checks/test_hull_light.py` checks all eight rooms.
- tools/checks/story_timeline.py paired flag and item writes only with opcode 5A.
  Opcode 56 with address 0000 also stores the story counter (C0:69A6 writes
  $7F0000,X). Tata's father (scene 152 object 9) sets story 102 that way and
  hands over the Hero Medal (item B3). Frog's scene 141 branches on story
  102 (`18 66`) into the Hero Medal talk and the Bent Hilt (story 105). Story 102 is now in the timeline,
  so checkpoints from story 102 on hold the Hero Medal. Scenes 20 and 235
  (stories 51 and 63) store the same way; neither function pairs other writes.
- The name-entry screen's portrait window ran from x 56 to the screen's
  right edge, while the keyboard window ran from 8 to 232, so their right
  edges did not line up. Both windows are now centred on the 240-pixel
  screen: the portrait window at x 28 (184 wide), the keyboard at x 8 (224
  wide). tools/extract_shop_assets.py holds the window rectangles in pixels
  (NAMING_NAME_WINDOW, NAMING_KEYBOARD_WINDOW, NAMING_PROMPT_WINDOW), and
  src/render/render_menu_art.inc places the portrait and name from NAME_PANEL_X.
  The off-grid window edge adds unique tiles (largest theme 398 of the 413
  the backup span holds); the cartridge grows by 13,536 bytes.
- After Ayla joins in Ioka (scene 275, story 120) the party could not move
  or open the menu. Ayla's wake-up script removes Marle, Lucca and Robo
  (D4), adds Ayla and Marle (D3) and opens the exchange (C8 00). D4 leaves
  the removed members' objects as NPCs (state 3) and Ayla is an NPC object,
  so only Crono stayed bound; Marle's and Lucca's solid objects boxed him
  in. On the SNES the exchange rebinds the field objects when it closes,
  swap or not (oracle from ctsave05 slot 1 with story 117 restored: $197 =
  02 0C 04, Ayla's object 6 and Marle's object 2 bound, Lucca's object 3
  set to $80, Ayla's later copy object 15 unchanged). event_party_rebind
  now takes a PC-loaded object first and otherwise the first NPC object
  showing the member, retires PC-cadence objects outside the party, and
  runs when the C8 00 exchange closes. The cartridge binds objects 1, 6, 2
  as the SNES does, and the party walks out and saves.
- The `reptite-lair` checkpoint (story 123) put Ayla third (party 0, 2, 5).
  After Nizbel, Ayla's object in scene 289 runs `07 04 16`, a waiting call
  to party slot 2's object: with Ayla in that slot she waits on herself.
  C0:6214 resolves the slot and joins C0:6131, whose equal-priority request
  returns without advancing, so the scene hangs before story 124 on the SNES
  rules too. The story itself never makes that order: Ayla's exchange in
  Ioka (scene 275) leaves Crono, Ayla and the chosen member. The checkpoint
  now carries party 0, 5, 2; from it the lair plays through Nizbel to story
  124 and the Ioka farewell (story 125). Across all scenes, only scene 289
  (Ayla) and scene 143 (Frog, `07 04 36`) make a waiting slot-2 call from a
  party member's own object.
- Melchior's Grandleon forge (scene 41, story 126 -> 129) stopped after
  "let's get started". The forge adds Robo (`D3 03`) and turns object 8
  into his party object (`80 03`). The party was full (Crono, Lucca,
  Marle), and the port's D3 only filled an empty active slot: it took Robo
  out of the reserve, added him nowhere, and object 8 died before it set
  $19B bit 5 and returned to scene 40. D3 now follows C2:8C79 (C2:8C36
  mode 1): it clears the member's existing roster entry (C2:8CF7), takes
  the first empty active slot and sets the recruited bit ($29AF, mask
  FF:F9BB), and with a full party replaces the third member, who moves to
  the front of the reserve (C2:8CBA).
- The field menu's Save opened in every room. It now opens where the SNES
  opens it, on a world map or on a save point, and is dimmed elsewhere
  (`field_menu_can_save`).
- Checkpoints from story 84 on never had the gate bits in global $A6, so
  the End of Time's Leene Square and Truce Canyon pillars (scene 464
  objects 18-19, `16 A6 01`) stayed dead after a checkpoint start, as did
  the later Guardia/Bangor and Tyran/Earthbound pillars. The gate scripts
  that set them (scenes 8 and 113 bit 0, 20 and 208 bit 1, 307/396/397
  bit 2) write no story value, so the timeline cannot carry them.
  tools/checkpoints.py now sets $A6 bits 0-2 from the SNES save library:
  bit 0 from story 84, bits 0+2 from 159, 0+1 from 171, all three from 187.
- Field doors never opened: the party walked through closed doors in the
  Cathedral, Guardia Castle and 82 SNES fields in all. The port read each
  cell's door flag (property byte 1 bit 4) but nothing acted on it. On the
  SNES, C0:9D3F checks the cell one row ahead of the lead's foot after every
  committed step (above while moving up, below otherwise) and requests
  C0:0D3E ($0117 bit 4, cell in $015B). That handler reads the closed BG1
  metatile there and steps every cell of the door to the next metatile:
  E6 one column by two rows, EC/EE the left/right half of two columns by two
  rows, FA/FC the same by three rows. It plays effect $53 (C0:0C50, C0:1B90)
  panned at the lead's screen X and lists the door at $7F:1CC8 so a map
  rebuild after a menu or battle keeps it open (C0:28E1); the list is cleared
  on scene load (C0:28AA). An exit pending that frame takes priority
  (C0:0C8F). `door_probe` and `door_open` in src/world/world.c now do the same;
  the port's map survives menus and battles, so it needs no list.
  tools/checks/field_door_route_test.py walks into the Cathedral dungeon's FA/FC
  door from its checkpoint.

## Port defects found playing from Tyrano Lair to Terra Cave

- Developer checkpoints carried world-map cutscene triggers. $7F:01F0-01FF
  are mirrored at $1BA7-$1BB6 while a world map runs; field programs set a
  bit and the era script clears it with op 15 when it plays the scene.
  tools/checks/story_timeline.py replayed the sets but never the clears, so every
  checkpoint from story 66 on held $01F3 bit 0 (the 2300 A.D. script's
  attract-demo flyover, set only by scene 230's demo branch) and bit 4.
  After the Golem the Lair Ruins send the party to the 2300 A.D. map, which
  then ran the flyover into location 433 and its FF02 back to the title.
  The timeline now leaves out every bit an era script clears
  (`world_triggers`, from `world_script_walk.Walk.cleared`). The SNES saves
  at story 147 and 171 hold `01 00 00 00 00 00 01` there, as the rebuilt
  rows do.
- A Dactyl landing walked the party back to where it boarded. A walk step
  begun before boarding kept `world_stepping` and its target while the
  vehicle placed the party; after landing, `overworld_movement` finished
  the old step at one pixel a frame. The SNES leaves the party where the
  Dactyl lands (landing at 384,736 from the story-147 save). The vehicle
  now ends the step (src/world/world.c).
- The time machine's name slot started empty, so its naming page opened
  blank and Start could not accept it. The SNES name table at $7E:2C23
  holds "Epoch" in its eighth entry from new game. `event_init` and the
  checkpoint names now start it as "Epoch"; the naming page fills it for
  saves that still hold it empty.
- The Epoch's first flight looped back to "Take off / Get off". The 2300
  A.D. script answers the time gauge in $0000 and calls C6:EE31
  (`LDA $00 / STA $7F:00CD`) before returning to the hangar, whose object
  15 branches on $CD; the hangar's launch (location 432) then reads the
  destination word at $7E:02AF. World op 4E skipped C6:EE31, and the
  field never saw $02AF. src/world/world_ambient.c now runs EE31, EE38, E237,
  E2AF, E63D and E644 (each a few bytes of state), and the vehicle store
  publishes $02AF-$02B0 with the other shared vehicle bytes.
- The Mud Imp battle stopped with "Unported battle instruction FF". The
  Blue Beast's (enemy 127) normal action list ends in FF with no FE. The
  SNES finds the counter sections at the first FF byte (C1/B49A) and treats
  any action byte from $80 up as the end of the list (C1/8CAC); the port
  scanned whole entries and failed on the FF. Both now follow the ROM; no
  other enemy's counter section moves.

## Port defect found in the Ocean Palace

- The stairs down to Masa and Mune (scene 409) could be left a map early.
  The map is 64 rows, and the stairs scroll to y=1952, where the exit to
  the landing (410) sits on row 122. The port matched exits in the wrapped
  grid alone, so the exit also fired on row 58 (y about 930), halfway
  down. That skips the touch trigger at (344,1919) that plays Masa and
  Mune's scene (409 object at body 1562, through scene 415), and reaches
  the landing with the story at C3 instead of C6. On the SNES (ctsave10 slot
  2, the party placed at (312,930) and walked down) row 58 does not exit
  and row 122 does. C0:9CB7 finds the exit through the wrapped grid at
  $7E:7080; C0:9CDD then requires the record's own tile to match the
  lead's unwrapped tile, either the same column within 63 rows or the same
  row. `exit_record_matches` in src/world/world.c applies that check;
  tests/test_world.c walks both copies of row 58.

## Port defects found on the Blackbird

- After the Golem Boss, the hangar scene (367) where Dalton shows off the
  winged Epoch looked frozen for about four minutes. Its lift-off lights the
  ship with SNES colour math: main screen BG1-3 and OBJ, sub screen BG1-2 and
  OBJ, add, inside a window about 240x100 pixels. The port's exact per-pixel
  path searched every OBJ for each pixel's sub-screen operand and, because
  OBJs were operands, rebuilt every 8bpp tile each update: 23-42 million
  cycles an update for 81 updates. The game was not hung; the GBA advanced
  one update every 100 video frames. On the SNES (battle-dalton.ctm on
  blackbird-before-dalton.srm, CRC 1A23E145) the same stretch runs at full
  speed. `field_rgb_self_operand` in src/render/field_rgb.inc now recognises a sub
  screen that repeats the main screen, where each pixel is added to itself,
  and a scroll alone no longer discards the atlas; see `color-tint.md`. The
  worst update is now 22 video frames.
- The Epoch's controls (scene 377, after Dalton Plus) could not be tested.
  The script waits for Y (op 42, after "Try hitting that Y Button!") and
  then X (op 41, after "Try the X Button!"), but the port gave scene 377 no
  X or Y, so the party stood on the Epoch for good. Scene 377 now takes L as
  X and R as Y while menus are disabled, as the Factory terminals do, and the
  eight prompt lines (374DAA:9B-A2) end with the GBA button to press.
- The confiscated gear and items had no effect outside the scripts. The
  scripts set $7F00BA bit 0 and a byte per member at $7F00B4-B9, but fights
  and menus ignored them. As on the SNES (CF:FBB8, $A09B, $A0A7), a member
  without a weapon now stands in the fight with an empty gauge, takes no
  turn and is no target for either side; a fight with nobody armed is lost as
  it opens. Until $7F00BA bit 1 says the bag is back, Item is shut in fights,
  and the Items page and the equipment lists are empty (C2:9875); the bag
  itself keeps its contents. Reserve members cannot be swapped in while
  bit 0 is set (FF:F820). The rules were compared in the Golem Boss fight
  with one member and with every member disarmed. Whether a disarmed member
  earns experience on the SNES is not measured; the port gives none.
  `src/event/confiscation.h` holds the flags.

## Port defect found at the Keeper's Dome

- With the Doppel Doll, Belthasar's terminal in Keeper's Dome room 242
  (object 16) could not be spoken to, so `$7F007C` bit 1 was never set and
  Death Peak's guides (location 244) would never appear: the story could
  not continue. Room 242's initializer draws objects 16 and 17 only while
  `$7F00EC` bit 2 is set, and DIV-002 cleared that bit on every location
  entry once the Epoch had wings, to keep the old Epoch out of the hangar.
  On the SNES the bit stays set through story D4 (WRAM 0xEF at the wings
  prompt, in the 472 cockpit and at D4). DIV-002 now clears it only in the
  hangar (location 243) and sets it everywhere else after the wings; see
  `source-divergences.md`. tests/test_events.c enters 243 and then 242 with
  wings and checks that object 16 is drawn.

## Port defect found on Death Peak

- Objects marked pushable (`84` with bit 1, `$1B01` bit 1) could not be
  pushed. On the SNES, touching one runs C0:31B1 after the touch function:
  unless `$54` bit 1 already marks a push, or the object is at priority 0,
  it takes the tile beyond the object in the player's facing, refuses it if
  that tile's mover-solid bit (`$7E:7040` bit 7) is set or the object is on
  the map's top or left edge, writes the tile into the engine's push script
  at `$7F:3780` (`96 x y`, `FF 9D`, `00`, copied from C0:5D68), saves the
  object's PC at its priority and runs that script at priority 0. The port
  had no such path, so the Lavos Spawn shell in location 495 could never
  reach the ladder and Death Peak's summit could not be climbed.
  `event_touch` now follows C0:3154/31B1, and `extract_events.py` stores
  the push script after the party templates. tests/test_events.c checks
  the push, the blocked tile, the map edge and an object that is not
  pushable.

## Port defects found at the Black Omen

- The Black Omen could not be entered or seen from the 1000 A.D. map. Three
  SNES routines were missing. C2:2D91 loads the Omen's graphics on entering
  any era map from story $D4: 2 KiB of packed 4bpp tiles (FD:F0 packet 3),
  one 16-colour row (FE:A0 packet 3) placed in OBJ row 1, 2 or 3 by
  location, and the 224-byte colour cycle at 7E:C600 (FE:A0 packet 18).
  World object class C2:49CF tests the Epoch's box against the Omen's
  (`$0294` bit 4 clear, vehicle mode 2); on a hit it sets `$0294` bit 3,
  shows place sign $4C ("Black Omen") through `$1B58`/`$0282` bit 1, and
  lets A enter location 449. The port now has `black_omen_resources`,
  `black_omen_tick` and `world_ambient_place_sign`, and
  `extract_world_ambient.py` extracts the three packets.
- The Omen's shadow drew in the era's colours. C2:2D3A copies the black
  row at C6:F620 over OBJ row 7 for every era map; the extractor now does
  the same.
- The Omen over the Epoch needs 37 distinct OBJ pieces, more than the 24
  world ambient sprite slots, so its lower body was dropped. The slot count
  is now 40 (see rom-size.md).

The Omen was then played from the dock to the ending: Mega Mutant, Giga
Mutant, Terra Mutant, Lavos Spawn, Zeal, Mammon Machine, Zeal's second form
(scene 107), Lavos's shell gauntlet, inner Lavos and the core, then the
ending with Crono. No further defect was found.

## Port defects found in the other endings

Every ending was reached from the Lavos-core checkpoint, with the story
byte, `$7F00DD` bit 1 and the roster set before the win. The SNES
reference for each comes from the same globals written into a
`ctsave15-black_omen.srm` slot at the ending router (scene 82), and
`ctsave11-crono_gone.srm` for Reunion. Both run the same scene sequence and
stop in the same scene for all twelve endings. Successor of Guardia, Dream
Project and Reunion return control to the player there, as on the SNES.

- Captions on the second page of the BG3 caption plane were drawn off
  screen. C0:0670 ORs `$1D86` into BG3SC: size 1 (64x32, the second page
  to the right) unless op 29's high bit stored 2 in `$0BE9` (32x64, below;
  C0:3EA6, C0:0AF6). The port always used 32x64, so Good Night (scene 240,
  `29 00`) lost all its staff credits and its "THE END". The size now
  follows `$0BE9`.
- The caption plane always took GBA BG3. On maps with four field layers
  that dropped the plane BG3 held; in scene 87 (Successor of Guardia) that
  is BG2's low half, the red room the closing FE window shows behind
  Marle. The FE window's layer masks then hid the caption outside the
  window, so "THE END" never showed. The caption now takes the layer that
  shows only the map's BG3, which it replaces.
- E7's held framing kept the camera from following a later E6 scroll of
  BG1 while the player has no control. In Good Night the sleepers stayed
  on screen beside "THE END" instead of panning off. On the SNES both
  move the same BG1 scroll; the later one now owns the view, and the axis
  E6 does not scroll stays on the source view.
- Presentation: the "THE END" sprite (NPC $CA) sits below the handheld
  crop in Reunion (scene 88, feet at y 208) and The Oath (scene 165). While
  it is shown the camera moves the least that keeps the words in view.

Checked against SNES frames and memory: the 64x32 page layout (Good Night
credits at x 104, y 100), the scroll (`$1D8F`=$A8 in Good Night, `$1D91`
=$FF80 in scene 87), and the end screens of all twelve endings. "THE END"
drawn by sprite $CA follows the port's camera; its position differs from
the cropped SNES frame by up to 44 rows but stays in view.

## Port defects found at the time gauge

- The Epoch's time gauge was a text window ("Epoch - Time Gauge", the
  year, "D-pad choose / A travel / B cancel") over the world. It is now the
  original screen, C2:261D-26A2 and C2:6A34: the world fades out, the
  Mode 7 swirl (C2:6F85) turns under the dial, the needle (C2:6AC8) is the
  colour window C2:6CC1 draws, and each era's label (C2:7143) opens while
  the needle rests on it. See docs/world-ambient.md.
- A world palette fade that found another user on its row waited for it.
  C2:1E8B instead ends the fade (`$0B20` decremented, the object deleted).
  Two fades on one row then froze each other: the gauge's plane stopped
  cycling after its first fade, 384 frames in.

Checked against the SNES: the needle's three corners at End of Time,
2300, 1000 and 600 A.D. (the last two in the unit cartridge), the swirl's
angle rule against the SNES matrix on all 224 lines of three states, the
plane row's colour sequence through three fades, the OBJ sizes (OBSEL $03: 8x8
and 16x16) and the cancel timeline. On the SNES `$027C` returns to 1 61
frames after B; the black frames between the fades are C2:2C93
decompressing the world, which the port does not wait for.

## Port defect found in Ozzie's Fort

- The last fight with Ozzie (scene 181) froze when the party hit the switch
  behind him, the way the fight is meant to be won. The switch ($F1)
  counters by dropping the blade, which fells Ozzie and the switch. Felling
  the switch inside its own counter armed its death reaction (`die()`:
  `ai.dying`, counter 4), and the end of the counter then cleared
  `ai.dying`. The countdown only runs for live or dying enemies, so counter
  4 never ran, the death queue waited for it, and no menu ever opened. A
  counter arms no reaction in the original (C1:8626), so the switch now falls
  without one ([death reactions](boss-turn-targets.md#death-reactions-need-the-reaction-scan)).
  The fight ends, Ozzie's trapdoor drops the party into scene
  180, and the closing scene ("N-no! Not that switch!") plays in scene 181.

Checked by playing the fort from the End of Time save: scenes 177, 183,
178, 184, 179 (Ozzie's chest trap misfires), the Great Ozzie Gang in 180,
the switch in 181 and the closing scene. Not compared with an SNES run of
the same fight.

## Checkpoint defect found in Lucca's sidequest

Developer checkpoints after story 0x27 started with $7F005A bit 0 set. Scene 8
sets that bit at story 0x27 while Lucca stays at the Fair; scene 28's bridge
function clears it when she rejoins in the prison, but that function writes no
story value, so `tools/checks/story_timeline.py` dropped the clear as room state. With
the bit set, scene 4 (Lucca's house, ten years earlier) loads Lucca as an NPC
(object 3, `16 5A 01` then `81 02`) instead of the playable character. No party
object exists, op 22 reads no coordinates, and Lara's accident at the machine
never starts. The timeline now clears the bit at story 0x30, the first story value after
the bridge (`ROOM_CLEARS`). With the bit clear, scene 4 plays Lara's
lines, the password prompt and the return to scene 10 at (408,152), as the SNES
movie events-luccas-mother.ctm does.

The password at Lara's machine could not be entered. Scene 4 shows "Enter
password." and then waits with op 2D until $00F8 or $00F9 is nonzero, testing
each key with op 38 or 39 on $00F2 (L, A, R, A). The port filled $00F8 only from A
and Select, so L and R never ended the wait, and the next A failed the L test.
With the default button settings the SNES writes $00F8 as A 0x80, X 0x40,
L 0x20, R 0x10, B 0x0A, Select 0x04 and Y 0x01 (measured in the oracle).
`event_tick` now adds X, L, R and B in their $00F2 positions. Bit 0x02 stays on
Select, which ops 30/3B test.

Twelve more bits follow the same pattern: set in a story function, cleared only
in a function with no story write. SNES states taken after each scene show that
eleven are clear there: $055 bit 3 (scene 439), $057 bit 7 (396/397), $063 bit 0
(299), $0A6 bit 7 (464), $0BA bit 0 (377), $138 bit 7 (428), $19B bit 4 (41) and
$1DF bits 3-6 (226, 248, 268, 275, 377). `ROOM_CLEARS` in
`tools/checks/story_timeline.py` clears them. $0EC bit 2 (243) stays set on the SNES.

## Party roster, protection and activation palettes

| Fault | Original rule | Port |
| --- | --- | --- |
| The recruited byte `$29AF` was never written. | C2:8C93 and C2:959C. | `event_roster_mark_recruited()` and the recruiting ops. |
| `D3` left an object that was already loaded outside the party. | C0:392F-394B binds it to seat 2 or 3. | `party_bind_joined()` |
| Protect and Magic Wall kept cutting damage for the whole battle, so a hit of 1 became 0 and the scene 361 Nu fight could not be lost. | C1:EF30 (effect routine 9, "leave at 1 HP") sets `$B1FC` bit 0. No code in bank C1 clears it, and C1:DD11 skips both reductions while it is set. | `CtBattle.protection_off` |
| Marle stayed black after her entrance in scene 438. | C0:7170 uploads colours 1-12 each time the allocator activates an object, unless an active object holds the same palette. `$0154` bit 7 turns the allocator off. | `event_object_activated()`, called from `object_window()`. |

With the activation rule disabled, one of the 128 checkpoint replay pictures
changes: `boss-yakra-xiii`.

Boss fights were ended by a win or a loss with several casts each, 180 runs in
all. None raised an event fault. In 13 runs no battle opened: eight were the DS
bonus bosses, whose checkpoints start a short walk from the fight (see below),
and five used a cast or a start the fight does not accept. The
scene 361 loss now leads to scene 355 with each of the three casts tried.

The Archaeofangs and the Tower Spirit were then played with the walk, with seven
casts each, some without Crono and some with Magus. All 14 losses reach the
normal game over. Every cast won both fights and got control back in scene 583
or 575 with its roster unchanged. The wins include fights against the bosses'
own HP, with the party's HP held up. Either Archaeofang can fall first and be
revived by the other, with 2000 or 1875 HP, once per partner. 

Both fights were then run beside the DS game, with equal party stats and an idle
party. The four bosses' level, HP, attributes, element responses and
immunities are identical. The order of moves and the damage agree: the Archaeofangs'
dual attack takes 422-426 on both, Holy Light 511-523 against 513-523. The
differences in the scripts are the listed `boss_ai` changes (DIV-016).

With the party attacking, the sword stance answers with 511-571 on the DS and
521-555 in the port, and the pair's healing is 1000 HP on both. Outside the
stance the DS answers every blow with 202-256; the port answers one in four. On
the DS, Soul Link returns the partner with its full 8000 HP and can repeat; the
port's returns a quarter, once. Both games give 6200 EXP for the Archaeofangs and
8200 for the Tower Spirit and its Bladesman, then lead to the same scenes.

The two checkpoints "Fortress" and "Archaeofangs" of the Lost Sanctum started
with quest byte `$2E14` at 1. The elder's talk before the fortress clears it, so
a win from the checkpoint replayed that talk instead of the thanks and the Valor
Crest. Both checkpoints now start with it clear. Play from a save was not affected.

The comparison found one missing rule. The Archaeofangs' tech 1F sets HP Down
(ailment bit $10), which the port stored but never acted on. C1:8AF3 takes 1 HP
every 30 status ticks, 15 with Haste and 60 with Slow, with no number or pause;
it has no expiry and can kill. The port now does the same, one point every 75
frames, as measured on the SNES. The DS game takes one every 60.

The window light missed the sprites in front of it, so Marle's shadow in scene
438 was black where the SNES shows it brown. In 17 rooms (27, 64, 141, 191, 253,
255, 291, 327, 331-334, 376, 397, 414, 438 and 478; 332, 334, 397 and 478 show no
light at first) CGADSUB names OBJ, so the SNES adds the subscreen's BG3 to every
sprite on palettes 4-7. C0:7170 gives party seats 0-2 palettes 5-7. The GBA adds
a layer only to the one directly over it, and the floor lies between.
`field_light_objects` gives each lit piece a semi-transparent mode and a copy in
OBJ-window mode, and the OBJ window hides the layers behind the piece. The light
is then directly under it, in scene 141 as an average, as on the SNES. OBJ and
the backdrop leave the second target, which had tinted scenery drawn over a
sprite. Two limits: where a lit piece passes behind scenery, a nearer lit piece
over that same layer keeps its plain colours; and an NPC that the SNES allocator
puts in palette 4 (the fifth in view) stays unlit, because the port's palette
rows are virtual. Cost: 5,000-17,000 cycles an update while a sprite is in the
light, with no late update in nine rooms over 360 updates.

## Port defect found in the Geno Dome

- Field conveyors did not move the party. C0:9D6A reads the low nibble of the
  lead's foot tile in the prop1 plane ($7E7000,X): bits 2-3 choose no belt or a
  speed of $08, $10 or $20 (12.4 units a frame), bits 0-1 the direction (up,
  down, left, right). It writes the vector to $1D2A/$1D2B, which C0:882C adds to
  the next frame's step, and sets $1D34 bit 3. The port's packed properties
  dropped the nibble, so `movement()` only ever saw vectors set by scripts.
  The nibble now travels in collision mover bits 3-6, with the prop1 bits of a
  tile copy, and `conveyor_probe()` sets the vector after each committed step.
  Twenty rooms have belts, among them scenes 159-161 (the Factory), 244 and
  256 (the Geno Dome's lower floor).
- In scene 256 the belt column at tiles $22-$23 runs down until wall switch c
  ($13D bit 2) copies the upward strip from tiles $3E-$3F over it. Without belts the
  charged run to pod 28 was easier than on the SNES. On the same route
  (charger, west, south, east along the bottom, north up the belt, west to the
  pod) the SNES reaches the pod at frame 671 with the charge running, and the
  port now at frame 694. Idle on the unswitched belt both drift 1 px a frame
  south; after switch c the port drifts 1 px a frame north.

Checked by playing the dome through to Mother Brain on the fixed cartridge:
pod 28, the escort robot to its gate ($13C bit 7), doll 2, both doll stands
($13C bits 4-5), Atropos (Robo alone; Atropos's Ribbon), and Mother Brain.
Her three Displays (enemy 183, 1 HP) restore her to 5,000 HP while any of them
stands; with the Displays felled first the fight ends, the Teraton Arm and
Crisis Arm are given once each, and the party leaves for the world map
(scene 498). The checks used HP refills (one each for Atropos and Mother
Brain) and were not compared with an SNES run of the same fights. ROM tests:
`tools/checks/test_conveyor_rom.py`.

## Port defects found in the Dimensional Vortex

The three Vortex routes were played on the cartridge from their world-map
portals to their Shades and back out. The runs used prepared completed files,
refilled HP, scripted input and, in some fights, raised statistics, so they
check scripts, flags, exits and fight endings rather than balance.

| Route | Entrance and Shade | Exit | Clear flag (service byte $22) |
| --- | --- | --- | --- |
| Present | 595, 646 | world 496 | bit 2 (0x04) |
| Future | 661, 647 | world 498 | bit 1 (0x02) |
| Antiquity | 662, 645 | world 502 | bit 0 (0x01) |

The last of the three clears raises the shared gate stage. With all three set,
Gaspar's warning, the bucket's Time's Eclipse choice, the Dream Devourer fight,
the loss path to the title and scenes 593-594 all run.

- **DS opcodes BF, 93, 9B, A2 and A3** faulted or read the wrong operands, and
  CF was decoded with the wrong length. 93 and 9B take their coordinates from
  locals. A3 (layer priority) is accepted without effect; the Shade rooms that
  use it look right without it.
- **Script turns.** F0, F2, E4 and E5 end an object's visit
  (C0:3CF0/3CFC, 3CFD, 3DC4/3DF3); E6 runs on (C0:3E2F). The port ran on after
  all of them, which hung the game after Once-King Dalton. The same fault drew
  Lucca as a solid black figure in the original Queen Zeal fight.
- **Endless counters.** An enemy's counter armed further enemy counters, so
  the Eggsterminator's Osmose answered itself for ever in the Shade of Lucca
  fight. See [allied reactions](boss-allied-reactions.md).
- **Missing data.** The three Shades had no sprites; the added enemies had no
  statistics, scripts or techs of their own.
- **Field rules.** The top row of DS rooms was unreachable; belts and battle
  walls did not work there; belts and exits ignored the lead while control was
  off, which soft-locked room 603.
- **Message box.** A dialogue box opened after a notice kept the HUD colours.
- **Green backdrop.** ARM9 02035BBC clears colour 0 after each room palette
  load. The port kept the colour stored in the file, so the room behind Magus in
  the ending (593) was solid green. The room graphics and the event program's
  own palette page each held a copy; both now use `nds_scenes.room_palette`.
- **Still palettes.** DS rooms never started the palette program in scene header
  byte 6 (ARM9 0203E984), so mist and the Eclipse arena's floor did not move.
- **Wrong BG3 colours.** A DS BG3 chip numbers four-colour sub-palettes, exactly
  as the SNES tile words do: the two agree in all 100,681 tile corners that the
  original rooms share. The converter read the number as a 16-colour row, so
  mist, water and light layers used field colours. Room 626 showed a blue ring
  made of unused filler colours. Bank 135 (room 647) is the only 4bpp BG3 bank
  and does number whole rows.
- **Still tiles.** The frames in layout bank 6 were not converted, so torches,
  candles, machines and water did not move. 45 rooms name a bank and 29 of them
  draw an animated tile; all 29 now move. The other 16 share a tileset but place
  none of its animated tiles.

Checks: `tests/test_events.c`, `tests/test_battle_ai.c`, `tests/test_dream.c`,
`tools/checks/test_dream_content.py`, `tools/checks/test_nds_events.py`.

## Cursed Woods entrance ambush

Reported: the snakes come in too late, their cry is cut short, and the fight
starts only on walking back. Both machines were driven from (136,751) with the
same inputs.

- **Same on the SNES.** The snakes leap out behind the party and fight only on
  contact, and neither machine starts a fight if the party walks on or stands
  still. The cry `6F` lasts 0.85 s alone, but the script plays it three times,
  three frames apart, and the leap's sound `84` takes its voices after about
  0.3 s. The driver recordings end it at the same point on both machines.
- **Fixed: the leap was below the crop**, and the view returned to the lead
  before the snakes crawled out. See [presentation](gba-presentation.md).
- **Fixed: running could skip the trigger row**, here and in 29 other fight
  rooms. See [DIV-011](source-divergences.md).
- **Checked: other hidden ambushers.** A scan of the original fight rooms'
  scripts, for enemies hidden at load and shown by a call while the lead keeps
  control, found no other fight with this framing problem. Elsewhere the script
  starts the fight itself, or the enemy walks into view ahead of the party.
  The scan reads the scripts; those rooms were not all played.

## Hidden staff text in the recorded endings

FF2A, FF2B, FF2E and FF2F showed only some of their large staff pages and none of
the fireworks, FF2D's rolling list was black on black, and the planet behind the
other lists was too dark. The faults were in the stream converter: it dropped
sub-screen sprites outside the main screen's window, took the folded fixed color
from a line above the crop, and cleared the upper palette half in mode 4. These
sequences now run [natively](native-cutscenes.md).

## Faults in the recorded portal (FF9B)

The recorded overlay had a black disc in place of the turning blue whirl, no turning
of the room's first layer, a mosaic over the whole room, and damaged characters: it had
been taken from a staged room with an empty party. The [native
portal](native-cutscenes.md#ff9b-the-portal-over-the-live-room) shows the original's
picture with the player's own party.

## Port defects found with the Vortex gear

- **Weapon effects never ran.** All 14 original weapons with a special effect
  hit as plain weapons. `battle_math_resolve()` now runs the weapon's record.
- **Always-on accessories did nothing.** Flags of the Amulet, Third Eye,
  GreenDream, Berserker, Seraph Song, Sunglasses and Prism Specs were not
  copied into the fight. `accessory_flags()` copies them.
- **Ayla's fist never grew.** The row for her level is now used in a fight.
- **DS gear left its item-guide entries dark.** `registered_items` in
  `tools/nds_runtime_assets.py` maps the native IDs to their guide rows.

Rules and addresses are in [battle-math.md](battle-math.md#weapon-effects).
- **Confused party members lost their turns.** They now attack a random unit,
  allies included, as in the original (`FD:AB77`).

- **Confused enemies lost their turns.** They now attack the party or each
  other from the shared script at `CC:8D1E`, as in the original (`C1:B4AA`).

## Open: Vortex details

- Enemy 263 drops packed item 0x5024 (Lumicite Shard), which has no inventory
  item in the port. The drop is left empty.
- The target row `0B 01` of tech 256 (Energy Blast) is read as the line from
  caster to target. That reading fits the art but has not been traced in the DS
  program.
- The Queen Zeal correction has not been compared side by side with the SNES.

## Open: the Epoch lift-off's remaining slow updates

In scene 367 above, 59 updates still take 10-22 video frames (1.5-3.6 million
cycles), all in `field_rgb_maps` rebuilding the lit window's maps while the
window grows and then fades. A faster rebuild (or a hardware path for a
self-added window) is still to do.

## Backgrounds lost under tint-and-BG3 techs

- Lightning II (and every tech that shows a window tint and BG3 graphics together) turned
  the whole background black in one-layer rooms, such as Queen Zeal and Lavos Core, and
  lent a layer it did not need in two-layer rooms. `fx_bg_registers()` treated the free
  layers as taken once the tint had one. It now takes the next free layer.
- Merged cells with no exact palette row used the front cell's row even where another was
  much closer, and a view short of tiles dropped whichever cells came last. Both choices
  are now prepared per tile pair: see "Prepared tile pairs" in `docs/color-tint.md`.
- The first cast's merged map froze the picture for 3 to 6 refreshes at Zombor, Dalton and
  Giga Mutant. The map is now built while the effect loads.
- The sea behind Zombor's bridge turned black during Lightning II: the view needs 98
  composites and a loan could hold 48. Both loans now share up to 128.
- At Zombor (scene 173) a composite could turn white with a lightning flash. CGRAM 125 cycles
  there and starts equal to a still white, and the pair table matched the two by value.
  Nearest colours had the same fault in five rooms (107, 228, 282, 291 and 475): a still
  colour could be drawn with a cycling one. The table now never picks one for it.

## The overworld's story scenes

The era scripts' scenes reached the right rooms, but the port skipped the routines
that light them: up to 10,504 calls in one scene. Missing were the lights in the 600
A.D. cave, Lavos's fireball, dome and explosions at Tyrano Lair, Zeal's beams, sparkles
and falling wreckage, the Ocean Palace's beam and fade, the Black Omen's lights, storm
and lightning, and the shadowed end of the Omen. They now run as on the SNES; see
"Story scenes with lights" in [world-ambient.md](world-ambient.md). The scenes were
compared with the SNES frame by frame: the light shapes agree on every line, except
one edge pixel in a few frames of the beams.

Open: the Epoch's flight in the 1000 A.D. ending branch (`$1F3` bit 2) is a Mode 7
picture that the port does not draw. The scene still ends where it should.

## Softlock audit

A softlock here is a state the player cannot leave: a wait that nothing ends, a
battle with no result, or a party that cannot move. The event interpreter, the
field and battle hosts and the enemy scripts were read for such waits.

### Corrected in the port

These were faults of the port, not of the original. Each has a test that fails
without its correction.

| Fault | Correction | Test |
| --- | --- | --- |
| A battle requested while an exit dimmed the screen opened, and the fade then loaded the next room under it. The original tests the pending exit first (`C0:0C8A`) and clears all of `$0117` on a load (`C0:0B96`). | `world_tick()` leaves the request alone during the fade; `enter()` clears `$0117`. | `tests/test_world.c`, after the scene 57 exit |
| `E6` with a layer 0 speed ended the host's camera seek, so an `E7` still waiting on it never finished. | `camera_seek_step()` runs whenever `$1D00` is 1. | `tests/test_world.c`, the `E7`/`E6` pair |
| The last member fell (to poison, for example) while an enemy whose corpse stands waited for its death reaction. Neither victory nor defeat was declared. The same gap followed a death reaction with no target or no form to change into. | `abandoned_death_reaction()` in `src/battle/battle.c` runs the result check. | `test_party_falls_before_death_reaction` |
| A member who attacked alone while a list was open left the list's Wait-mode hold behind, which stopped every gauge if nobody else was ready. No status in the game is known to cause this mid-list. | `close_action()` closes the list. | `test_uncontrolled_attack_closes_list` |
| A DS song stopped the driver tick that publishes the sound ports, which kept their last value. An `ED`/`EE` wait could then never end. Every such wait in the bonus rooms follows song `$3D`, which restarts the tick, so no present script is affected. | `run_command()` in `src/audio/audio.c` clears the ports. | None |

### Enemy scripts

All 251 enemy scripts were walked. Every action, condition, stat operand and
movement mode they use is supported, and
`test_every_scripted_enemy_tech_resolves` checks every technique they name. An
unsupported one would stop its battle.

### The fight in 1999 A.D.

| Fault in the port | Cause and correction |
| --- | --- |
| The core fight lacked its darkening vortex, the eras behind enemy techs 7B-7F and the closing effect | Not ported. `src/battle/lavos_core.c` and `battle_result_effect` follow D1/EA4B, D1/ECF3 and CD/0DB1. |
| The core stood after its death, and the party took a victory pose | The rule for layout 2 enemies was too wide; the closing effect holds the party still. |
| The inner room's floor did not glow during tech A5 | Op F8 (CD/17BE) was not read. |
| The target window was blank for parts without a name | See DIV-003. |

### Reports about the original

Sources: the [Chrono Speedruns glitch list](http://chrono.wikidot.com/glitches),
[GameRant](https://gamerant.com/snes-game-breaking-glitches-bugs/) and the
[Jets of Time known bugs](https://wiki.ctjot.com/doku.php?id=known_bugs). None was
reproduced on the SNES here; the port column comes from reading its code.

| Report | Port |
| --- | --- |
| Boarding the old Epoch in 2300 A.D. | Closed by DIV-002. |
| Opening the menu during a room fade, and the skipped scenes that follow from it. | The menu, A and Select are ignored until the next room loads. |
| Saving while walking leaves the party in a wall. | `save_world()` refuses a save in the middle of a world step. |
| A pressed on the frame a trigger is stepped on skips it (the prison door, the Dragon Tank). | Contact is tested on every frame a direction is held, with or without A. |
| The Green Dream crashes the Golem fight that must be lost. | The result waits for the revival, and the fight goes on until the party falls again. Not played through. |
| Music cuts out and later screens stay black. Cause unknown. | The sound driver is native code. No equivalent was found. |
| A member drifts away while text is open. | Followers keep taking recorded steps while the leader walks under text. |
| Proto Dome and the whirlpool after Heckran's Cave. | Reported for the Jets of Time randomizer. |

## Menus, saving and 12000 B.C.'s overworld

| Fault | Original rule | Port |
| --- | --- | --- |
| 12000 B.C.'s land slid away from a party standing still, and again after every building. | The camera is BG2; class 7849 drifts BG1, the clouds. | `world_ambient_tick()` follows BG2; `test_zeal_clouds_drift_over_still_land` |
| The party was drawn behind 12000 B.C.'s islands. | C2:34FF gives it OBJ attributes $B8 there. | `world_actor()` |
| The overworld's Select map showed every era as it is stored, without the bridges, castles and ruins the story adds or removes. | C2:63DF-653C draws the picture from the live maps. | `world_map_picture` in `src/render/render_menu_art.inc` |
| The shrine in 1000 A.D.'s restored forest and the crater the Tyrano Lair leaves were mostly blank on the overworld. | Ops 07 and 4F place blocks that no era map holds at entry; all their tiles are in the era's graphics. | `era_map_states()` in `tools/world_script_walk.py`, read by `world_data()` |
| The Select map of 12000 B.C. showed clouds alone. | BG2's front tiles lie over BG1's back ones. | `world_data()` in `tools/extract_opening_assets.py` |
| No member could be exchanged on the overworld. | C2:2605 opens the exchange from story step $49. | `event_party_rebind()`; `tests/test_field_menu.c` |
| A locked character in the reserve could not join. | C2:CD55 tests the active seats only. | `field_menu_seat_locked()` |
| The developer build saved in any room, and the cursor stopped on a barred Save. | C2:98A1 allows world maps and save points. | `field_menu_can_save()`, `root_choice()` |
| Dimmed rows of the save page had a light shadow. | None: port palette. | The button pictures' colours overwrote the dim shadow's; `BUTTON_FILE_PALETTE` |

## Magus's flames on the other stages

Loading scene 592 after the Magus fight, without a restart, drew garbage tiles
about the Devourer, and the same in the three rooms of 1999 A.D. The flame, candlestand and flicker counts of Magus's room
were cleared only when that room was built again, so the next stage drew
seven flames and two stands from tiles that now held its own art.
`stage_forget()` clears them on every field load. `tools/checks/debug_menu_route_test.py`
checks the count, and the two fights match a fresh start in either order.

## Chests and people under one press of A

| Fault | Original rule | Port |
| --- | --- | --- |
| Two chests could not be opened, because an object near them took the press: (2,34) in scene 179, under Vynega's blade, and (61,22) in scene 258. | C0/1AD0 looks for a chest on every press, whether or not an object took it. | `treasure_probe()` runs after `interact()`; scene 179 in `tests/test_world.c` |
| A press could reach another object than the one walked against. | C0/1AC6 asks the object in $1EB first, then the first one in C0/1CFC's box; C0/5AC5 makes that choice final. | `contact_object()` and `interact()` in `src/world/world.c` |

Doors (C0/0D3E), exits (C0/9CA1), walking into objects (C0/9923) and boarding a
vehicle parked on an entrance (C2/30CD, which clears the latched entrance)
already follow the original.

## People and enemies that a location had removed

| Fault | Original rule | Port |
| --- | --- | --- |
| A guard at the entrance of Leene Square spoke of the Princess's disguise on the first visit and led to Guardia Castle. | C0/5700-5895 fills every object's defaults before the first initializer runs. Object 27 of scene 5 removes itself and guard 28; 28 then loads with `$1A81` still 0 and is neither drawn nor answered. | `seed_objects()` in `src/event/event_vm.c`; `test_removed_object_stays_hidden` |

The defaults were filled object by object, so an object that an earlier one had
removed became visible again as it loaded. Entering all 615 locations at ten
story steps, before and after, changes 43 of them, and only by keeping such
objects hidden: 2, 5, 17, 79, 81, 113, 118, 129-132, 137, 138, 140, 151, 155,
198-200, 202, 203, 223, 227, 261, 273-275, 277, 279, 287, 288, 293-295, 335, 355,
415, and the bonus rooms 541, 545, 549, 551, 578 and 621. SNES memory captured in
2, 5, 81, 113 and 130 has the same objects hidden.

## Pages and boxes around New Game

| Fault | Cause | Port |
| --- | --- | --- |
| The Battle Mode page was black. | It dimmed with the field behind it, which a load leaves dark. | `bitmap_frame()` lights every page of the start menu |
| A dialogue box with the character's name opened as a naming page was about to appear. | Naming holds the message state, with the name as its text. | `event_dialogue_boxed()`; `test_naming_opens_no_box` |
| The field cut to black, or to a lit page, for one frame before a naming page's fade. | A script asks for the page late in a tick and the fade starts on the next. | `world_name_page_shown()` |
| Battle Mode cut straight to Crono's naming page. | It dims two brightness steps a frame, stays dark for 10 frames, and the page brightens at the same rate. | `world_first_name_open()` |
| The Epoch's naming page showed Crono. | The page fell back to the first portrait for the eighth name. | [DIV-033](source-divergences.md#div-033-the-epoch-has-a-portrait-on-its-naming-screen) |

## 2300 A.D.'s haze and lightning

| Fault | Original rule | Port |
| --- | --- | --- |
| The haze moved as one flat layer. | Class `C2:7759` shifts every odd line of BG3 by a sine (HDMA to `$2111`). | `ripple()` in `src/world/world_ambient.c`; `test_future_haze_ripples` |
| Lightning whitened the year placard and could whiten the place names. | Colour math reaches OBJ palettes 4-7 only. | `ambient_curve_objects()` in `src/render/render_world_ambient.inc` |

[world-ambient.md](world-ambient.md) has the rules and the comparison.

## Notices after speech

| Fault | Original rule | Port |
| --- | --- | --- |
| "Obtained 200 G!" replaced the mother's line in the next frame. | The box empties, and the next page starts typing about 15 frames later. | `notice_gap_step()` in `src/render/render_battle_hud.inc`: a notice waits 15 frames after a box or another notice. One with nothing before it, such as a chest's, appears at once. |

## Views, lights and lines after an event

| Fault | Original rule | Port |
| --- | --- | --- |
| The descendants Lucca shows were cut off at the bottom. | The 224-line view shows them; the lead waits elsewhere. | `descendants_framing()` in `src/world/world_camera.inc` |
| The spiked hall stayed off centre after its fight. | `E7 $0E10` places the view, which ends the `E6` drift before it. | `view_scroll()` and `spiked_hall_framing()` |
| The view slid down while the lead climbed Truce Canyon's stairs. | No such movement; the slide was the end of the hawk's framing. | `canyon_hawk_framing()` |
| The sea of 600 A.D. flashed light blue when the map opened. | The map loads in the dark, and its colour cycle has replaced that row before it shows. | `world_palette()` in `tools/extract_opening_assets.py` |
| One picture of stripes covered the arena as Electrocute, Megavolt or Frog Flare began. | No such picture. | The tint's map is written while the frame is drawn, over the merged map still on screen in that block. `fx_tint_screen_wanted()` keeps the block free from the effect's start |
| The arena's edge showed black or stray cells while an effect shook the view. | The view's edge moves with the arena. | `fx_layer_bounds()` counts the cells a shake shows when field layers merge |
| Exits at the side of a room had no mark, or a mark beside the door, on the area map. | The exit's own cells in the map data. | `src/render/render_area_map.inc` |
| A removed character's line stayed on screen, as at the Telepod after the Queen's rescue. | C0/A910-A933 closes the plain message of an object that is removed. | `close_removed_speaker()` in `src/event/event_text.inc`. No line is exempt, the Telepod woman's included |
| A fight could open with nobody in it and end at once, as the cathedral's bat and henchman did, after the menu had been opened in the same room. | The menu works on the page at `$0D00` and puts the field's values back on closing; objects keep their battle seats there. | `field_menu_recalculate()` no longer writes a tenth of each maximum HP over the seats of objects `$1C`-`$22`; `seats_kept_tests()`. 21 room scripts with fights use those objects. |
| The Dragon Tank's wheel came in front of the bridge while the head repaired it. | Every OBJ keeps attribute `$20` (`$AB57`, `$99B5`) through the action, behind the bridge's high tiles; only OAM order sets the wheel against the sparkles. | `fx_obj_step_forward()` in `src/render/render.c`: a combatant steps in front of an attached effect only where no field layer covers it |
| Equipping and healing in the menu were silent. | `$18 $B5`, `$19 $06`, `$19 $07`; `$18 $01` for a refusal. | `menu_sound_*()` in `src/menu/field_menu.c` |
| A lead who walked into a doorway with a chest's message still open stopped in it and could not leave by walking on, as in the prison's storeroom. | C0:9CA1 tests only a pending exit; walking and exits go on under a message. | `check_exit()` in `src/world/world_movement.inc` no longer waits for the message in rooms; `tests/test_world.c` leaves a room under one. |
| Chests opened in silence. | C0:16EB plays effect `$65` (`$01FB`) with command `$19` when a chest opens, panned at the lead; an empty one is silent. | `treasure_probe()` in `src/world/world_tiles.inc` |
| The bodies of the Guardian, both Tyrannos, Giga Gaia and the inner Lavos did not flash when hit. | C1/5DDC writes the flash row to the body's background colours. | `battle_body_flash_show()` in `src/render/render_effect_colours.inc` |
| The view rocked during Aura Whirl in the Guardian's room. | The view never moves in a fight. | `battle_action_stands()` in `src/world/world_battle_view.inc` |
| The upper exit of Arris Dome's lower passage had no mark on the area map. | The exit's own cell in the map data. | A door one tile wide on a map of two-pixel tiles keeps its mark, at the corridor's tip: `area_map_exit_corridor_tip()` in `src/render/render_area_map.inc` |
| Some exits had no mark on the area map: 59 of the 922 in all rooms, among them ones the party can use, as in Fiona's Temple, the Denadoro Mountains and on the Ocean Palace stairs. | An exit also works in the repeats of its map (`exit_record_matches()`). | `area_map_exits()` looks at the repeats, marks an exit of any shape on its own or the adjoining floor, and shows the 64-row part of a taller room that the party is in. `tools/checks/area_map_exits_test.py` visits every room |
| Flat slats between two platforms of the domes, and sills in the Derelict Factory, were ruled as stairs on the area map. | One row of slats, with floor of the same height on both sides. | `data/area-map-stairs.json` no longer lists them |
| A tech on an enemy at the side of the room slid the view 8 pixels that way, where it stayed. | The view never moves in a fight. | `BATTLE_SIDE_HOLD` in `src/world/world_battle_view.inc`: during an action, a leap up to 16 pixels past the side does not move the view |
| Every arrival on an overworld began with one bright picture of solid clouds, black bars in 600 A.D. or a green grid in 1999 A.D., with the party standing where the Epoch should be. | A world loads black and its scripts light it. | The first picture is drawn before the era's scripts have run. `enter()` leaves it dark, and their first tick gives the brightness. |
| The mist of 600 A.D. stayed white while the Epoch's flash faded to black. | The screen's brightness dims the finished sum of map and mist. | The GBA adds colours that are already dimmed. `ambient_clouds_white()`: white clouds cover the white map instead of adding to it. |
| The Epoch could land inside three trees of 1999 A.D. | The era's walkability table was never finished; elsewhere such trees are blocked. | `trees` in `data/world-1999.json` |
| A dark block of 8 by 12 pixels stayed in the corner of the white flash as the Epoch left 1000 A.D. | The flash writes white to every map colour (`C2:1DD4`). | Tiles that merge two layers have palette rows of their own, which now follow the map's: `merged_colours_follow()` in `src/render/render_field_layers.inc` |
| The name of a place on the ground showed for one frame as the Epoch left the era above it. | The latch for a name (C2:3757) is part of the walking party's routine. | `world_entrance_latch()` in `src/world/world_movement.inc` clears it while a vehicle is in use |
| A dot remained above Vynega's description after scrolling past Mayoné in the developer menu. | The menu font's acute accent occupies the row above its text origin. | `developer_step()` in `src/render/render_menu_art.inc` restores that row with the description background. The scrolling capture differs by exactly one pixel at `(49, 98)` and now matches a freshly opened menu; `debug_menu_route_test.py` checks that transition. The cartridge builds, ARM units pass 2,595,337 assertions, and the checkpoint replay passes 804 checks. All 129 pre-existing replay captures match an isolated build with the old description clear bounds. |
| The price of Headman's Scythe stood one pixel from its name in a shop. | The name needs nine columns more than a five-digit price leaves it, and closing its gaps gives six. | The prices end three columns farther right and the scroll bar two (`shop_shelf_row()`, `shop_shelf_bar()`) |
| The white behind the logo at the end of the opening movie had faint vertical bands, and other white and black screens of the movies showed a dither. | The logo's picture is plain white; the fades stop just short of white and black. | Stored pixels stop at 248 instead of 247, which is the whole 31st level, so white needs no dither. `settle_fades()` in `tools/encode_movie.py` ends fades on flat black and white, and `KeepFlat()` in `tools/MovieEncode.cs` keeps them so. |
| Starting a movie from the Theater ended the menu's chime with a faint pop. | None: the SNES has no Theater. | The movie player stops the sound hardware, which held the chime's last sample for ten to seventeen VBlanks before it dropped to zero. `fade_before_movie()` in `src/core/main.c` fades the sound first. `tools/checks/theater_test.py` listens from the VBlank before the movie takes over. |
| On the title, the melody that enters over the pendulum cut in and out, and each stroke of the pendulum ended in crackle. | Both fade smoothly. | They are one to three steps of the 8-bit output high. A song that starts out of silence now plays at half the hardware volume with doubled samples until it grows loud (`docs/audio.md`, Quiet passages). |
| Holding L and R to throw the hidden switches of Arris Dome (scenes 216 and 217) opened the menu. | L and R open nothing in the field; the switches test both with ops 38 and 39 as A is pressed. | Only Start opens and closes the menu, on foot and in vehicles. Scenes 4, 7, 280 and 434 read L or R as well. `tools/checks/shoulder_switch_test.py` throws the three switches. |
| The computer's beeping under Arris Dome's recordings gave way to the overworld's song in the first and stopped as the Day of Lavos opened. | A load of an overworld names no song: its object script plays one (op `3D`, `C2:18F1`; `C2:2F0F`), and the recordings' branches play none. | `world_script_music()` only restores the music's volume. Both recordings then send the original's commands in its order, and the eleven overworld checkpoints keep their songs. `test_overworld_script_plays_its_song` |
| Winning the Lab 32 jet bike race restarted the game two frames after the line. Losing returned to the room. | A win keeps both bikes riding (`7E:4677`), stops the sound while the victory song loads (`C3:09D1`), waits for it (`7E:4755`), brings the camera in (`7E:416D`) and runs the script at `7E:41A6`; A ends it early. | The three routines were missing, and a sequence that meets an unknown routine restarts. The camera then leaves one bike behind at the scaler's largest step, whose column sums pass 65,535; they now wrap as at `C3:0353`. `tools/checks/race_finish_test.py` loses, wins in both modes and skips a win. |
| The area map of the Cathedral and of many other rooms showed patches of floor that nothing leads to. | Spare art stored beside the room in its map data. | `hidden` marks in `data/area-map-stairs.json` |
| The target cursor opened on the nearest enemy, a heal opened on the first member, Slash, the row techs and other bands walked the wrong way for some directions, and an attack whose target had fallen always took the nearest enemy. | The cursor opens on the first enemy in the list or on the user, each kind of area has its own pad rules (C1/1F79), and the new target is a draw (C1/D677). A heal for a member who fell first is lost, not passed to another (C1/C346). | `aim_seats()` and `aim_direction()` in `src/battle/battle_commands.inc`, `queued_target()` in `src/battle/battle_turns.inc`; `test_aiming_matches_original` and three more in `tests/test_battle.c` |
| Opening the Music Box unlocked Singing Mountain. | The song is that of six rooms of the DS game's Dimensional Vortexes, 602 to 607. | Only hearing it there unlocks it; `test_extras.c` and `tools/checks/extras_menu_test.py` |
| Flat areas of the Theater's movies showed vertical stripes four pixels apart. | The movie player's dither (`src/movie/movie_convert.s`) repeated every two lines, so a shade between two levels always lit the same columns. | The pattern moves two pixels aside on every second pair of lines; `tools/checks/movie_player_test.py` |
| After backing out of the file menu, the title's picture ended before its song. | Only a cold start gave the song its lead of 43 refreshes over the picture. Leaving the file menu or the demo, the demo's end and a defeat started both at once. | `title_start()` holds the picture back on every way into the title; `tools/checks/title_timing_test.py` |
| The ending Dino Age closed on a black screen. | "THE END" appears with a reptite below it (scene 271, objects 7 and 8). | `actors()` in `src/render/render.c` drew no actor in that scene. The view also moves down to hold the reptite (`the_end_framing()`). |
| The snare of Robo's Theme popped. | It has 6 dB less above 5 kHz (`$0E`, instrument `$06`). | The sample was read without interpolation, which left each hit jagged. `$06` is interpolated now ([audio](audio.md#clicks-and-drum-interpolation)). |
| The attract demo ended before its song: the picture went black in the middle of the music. | The song kept playing over a black screen for two seconds. | The original spends 14 seconds of the song loading, which the port skipped. Each part of the demo now waits for its place in the song ([demo](attract-demo.md#keeping-to-the-song)). |
| The picture stood still for one frame as some techs began, in five boss fights. | It has no such stop. | Damage, script start and the tech's name fell in one frame that ran over. The repeated work is gone ([performance](performance.md#the-first-frame-of-a-tech)). |
| The Sight Scope did nothing. | Worn by any member, it writes HP and maximum HP after the name of a single enemy under the cursor (`CC:F033`, `C1:19F7`). Bosses and others with bit 1 of record byte 21 are left out, as are Gato and the Soul, which have no name window (`E1:DE80`). The unused accessory `B8`, the port's Relic, does the same. | `battle_unit_shows_hp()` in `src/battle/battle.c`, drawn by `hud_targets()`. The original keeps a tech's description up while it is aimed; the port names the target there, so its HP shows as well. Several targets show names only. |
| The Music Box cut "Crono & Marle - A Distant Promise" short. | None: the SNES has no Music Box. | `extras_label()` in `src/render/render_extras.inc` closes the gaps between the words by as much as the name needs, which also fits two six-letter character names. |
| In the Derelict Factory's conveyor room (scene 231) the claw could take far longer to come. | A robot on the belt calls it by touching the party (objects 12-15). The robots set off 0, 128, 960 and 1,216 frames into the room, each at 7 pixels in 16 frames, so the first reaches the steps by the right elevator after 20 seconds. | Passing under the belt calls a function on every robot (object 0), and that restarted the count of a robot still waiting: the third set off after about 1,400 frames. Only the counted waits touch the count at `$7F0A01` (`C0:2F96`); `request()` in `src/event/event_vm.c` now leaves it alone. All four robots, the claw and the source camera match the original. |
| Pausing a battle ended in a crackle, and so could leaving one. | The S-DSP zeroes the volumes and the echo rings out. | The notes were cut inside a wave, a jump of 3,216 of 32,768 in the measured one (now 1,008), and the last ones came back from the echo line in a 10 ms burst after the silence. The pause now fades them over one tick and feeds the echo nothing (`voice_update()`, `mix()` in `src/audio/audio.c`); a new song joins the old output (`join_slice()` in `src/audio/audio_echo.inc`). |
| After Robo's repair the Gate of the Proto Dome did not open, and the one in Medina's wardrobe had a white cap. | The circle lies over the Gate (scenes 227 and 36, `FF90`). | The circle was placed as if the original's screen started at the room's corner. `iris_registers()` takes the place of its screen into account. |
| At the End of Time the party walked over the front of the wall by the right stairs. | The wall covers them. | The lit layer 1 of scenes 84, 379 and 464 shared a GBA layer with the ground. `_light_apart()` in `tools/gba_video.py` keeps it apart and merges the ground's two layers. |
| Nothing marked the Arena's entrance at the End of Time. | None: the DS has a pillar of light there. | `show_arena_gate()` ([Arena](arena-of-the-ages.md)). |
| Leaving the Arena, nobody was visible at the End of Time and the controls did nothing. | None. The DS script brings the party down on the Arena's pillar. | The room's script chooses the pillar by the Gate taken and had none for the Arena, so the party stood in the map's corner. `arrive_from_arena()`. |
| After a won Arena match with an item for a prize, the picture flashed and another match was offered. | None. | Handing over the item gave the page to the lead, so the Pit Boss ran the command that opens a match again. `event_arena_collect()`. |
| A monster that came back from training during a visit closed the page and moved the party to the entrance, and what it found kept its page greyed out until two more talks. | None. | The trip ends in place ([Arena](arena-of-the-ages.md)). |
| Fading notes crackled in the pauses of At the End of Time and at the end of the jingle for a new tech. | They fade smoothly. | They fall below one step of the 8-bit output. The finer steps of a song's opening now serve every quiet passage ([audio](audio.md#quiet-passages)). |
| The sound interrupt could run past the end of the stack in the party menu, in Extras and while a room's actors were drawn. | None. | The pages kept buffers they no longer needed ([performance](performance.md#the-stack-under-a-sound-interrupt)). |
| Battle music went on after some fights in Heckran's cave. | The cave's song returns. | The fight's own script starts the song there, so no field song is saved. The original resumes the room's song (`$29AE`) and then runs the room's function again (object 0, function 1, `C0:0330`), which sets the cave's song. `battle_music_end()`, `event_run_room_function()`. |
| One band of Aura Whirl's rings was olive or orange. | Blue, green and red bands between black. | The band rows are kept from one cast to the next in a buffer that an effect's wave (Heckran's `$32`) also fills. They are built again once it was handed out in between (`platform_palette_raster_fills()`). |
| The water of Heckran's cave went out while Ice showed. | It is out for the whole fight: the SNES gives BG3 to the battle. | The port keeps it ([DIV-035](source-divergences.md#div-035-room-lights-and-fogs-stay-on-in-fights)), but the floor that adds to it stopped blending beside the spell's picture. `fx_layer_over_light()` ([colour](color-tint.md#room-lights-beside-an-effect)). |
| The songs of Heckran's cave and Medina's square crackled, and notes of the square changed in loudness. | A steady hiss, and even notes. | Two causes: a driver sample was stored without the folding that the S-DSP adds, and the finer output steps switched on and off ([audio](audio.md#quiet-passages)). |
| The fiends that circle the statue in Medina spoke without a portrait. | None: the SNES has no portraits. | Their line belongs to an object without a picture. It now takes the face of the one who called it ([portraits](dialogue-portraits.md)). |
| Gates had clipped swirls and rotating black wedges, including Medina’s wardrobe. | A complete colored swirl aligned with the circular opening. | Both source sprites 94 and 95 belong to the Gate; the background window already masks the wardrobe. An extra OBJ cutout was removed, and the imageless room object’s C0:49F8 write now seeds all 15 colors of shared palette 180. |
| Struck in his first phase, Magus answered with up to four spells in a row and always ended on Shadow. | One spell of an element drawn at random. | A reaction is one action: `C1:8E4D` keeps no place in its list. The port went on through the entries after the one that op `04` had drawn. Mud Imp, Sentry, Base, Nizbel II, Lavos's copy of Magus and the Magus of the Ocean Palace had the same fault ([reactions](boss-allied-reactions.md#one-action-and-before-anything-else)). |
| An Ogan kept its hammer after Fire, and a Reptite its defence after Lightning, when another member's command was already chosen. | Every reaction plays before the next command. | The port waits four frames before a reaction, and a chosen command could start in them and replace it. `reaction_waits()` in `src/battle/battle_turns.inc` holds the turn. |
| The snakes of the Cursed Woods rose out of sight below the view. | The SNES view ends above them as well. | The limit that keeps crops inside the SNES view also cut the hold that shows them. The hold is now exempt, and works for a lead from the north ([camera](camera-panning.md#the-cursed-woods-hold)). |
| After the Guardian's fight the view jerked up between steps down. | A steady scroll of seven rows a frame. | The held crop was measured against a source view one step newer. It uses `camera_source_y` now ([camera](camera-panning.md#returning-from-a-fight)). |
| Walking down in Truce Canyon after the hawk's scene left the lead near the bottom edge. | The view follows the lead. | The release compared two values that move together. It now uses the lead's row ([camera](camera-panning.md#the-hawk-of-lower-truce-canyon)). |
| At the End of Time, the member who joined in an exchange stayed visible among those who wait. | The figure of everyone in the party is hidden. | Closing any menu ends by running the room's function (`C0:01A5`, `C0:0206`), and there it shows or hides each figure (scene 464, objects 29 to 35). The port ran it only on entry and after fights. `event_menu_return()` in `src/event/event_vm.c`. |
| With the top of Zombor dead, its legs could announce "Doom, doom, doom..." and never strike. | It happens there too. | The attack walks to the member with the most HP, and the rail of the bridge stops the legs before the first seat. The legs strike from the rail after a while ([DIV-052](source-divergences.md#div-052-an-enemy-held-by-a-wall-strikes-from-where-it-stands)). |
| Choosing a revival with nobody fallen opened targeting without a cursor. A did nothing, and in Wait mode the gauges stood still until B. | Targeting does not open. | `C1:1498` leaves the list open when `$9613` has bit 7 set, and `C1:1564` closes an aim that reaches nobody any more. `battle_aim_open()` and `refresh_aim()` in `src/battle/battle_commands.inc`. |
| In the second phase of his fight, Slash flickered between poses as he walked and stopped. | He keeps the pose until its time is up. | A new movement mode only reloads the pose tables (`C1:3364-3405`); the port started the pose again each time. `enemy_idle_window()` in `src/battle/battle_enemies.inc`, `test_movement_keeps_the_pose_timer`. |
| The save point's chime and other effects sounded rough. | They are clean. | The reduced copies of their short loops had about four samples a cycle, and the straight lines between them added tones. These copies keep up to four times the samples now ([audio](audio.md#short-driver-samples)). |
| An empty box followed "Crono..." and "Crono!" in the dark after Magus's fight. | No such page. | Line ends before a page's closing wait filled a page of their own once the text was laid out for the window. `flow_page()` in `tools/dialogue_layout.py`; `tools/checks/test_story_text.py`. |
| A Juggler over the stairs of Magus's Castle (scene 176) stood wholly under the panel. | It is visible; the SNES view is taller. | [DIV-053](source-divergences.md#div-053-the-battle-view-uncovers-an-enemy-under-the-panel). |
| In the Dactyl Nest (scene 293) a member was hidden behind the land bridge during the fight with the three Schists. | All three are in front of it. | The script sets each member's draw priority (op `8E`, `$0F80`) as the fight starts. The follower trail then overwrote it with the lead's old value. The trail keeps no priority now; `C0:4C7C` is the only writer of `$0F80`. `src/core/party.c`, `tests/test_party.c`. |
| Aiming at the switches of Ozzie's fight in Magus's Castle put the brackets on the floor beside the chandeliers. | The hand points at the chandelier's lever. | The switches have no picture to measure. `pictureless_box()` in `src/render/render_battle_hud.inc` frames the chandelier. |
| After a switch was hit, members could still choose commands until the scene began. | A command given then has no effect. | `fight_settled()` in `src/battle/battle.c` closes the menus, also once every enemy has fallen; `test_hit_switch_closes_the_menus`. |
