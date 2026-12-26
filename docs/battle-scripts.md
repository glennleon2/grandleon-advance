# Battle animation scripts, effect programs and windows

Every attack, tech, combo, item and enemy action in Chrono Trigger is an
animation script of up to sixteen tracks in the cartridge (C1/4562), and most
magic adds a bank-D1 effect program that draws the BG3 layer, the two PPU
windows and the colour fades. The native port now runs these from the ROM
itself, for every PC and enemy. The previously verified hand-written
choreographies stay in front: Crono's and Marle's physicals and Gato's song.
Cyclone and everything else use the scripts, including every other enemy
action.

## Modules

| File | Original | What it does |
| --- | --- | --- |
| `src/battle/battle_script.c` | C1/4BBE–C1/75BB, C1/423A, CF/EFAF, CC/F278 | Tracks, roles (CC/F156), rendezvous and the `$5D80` file, pose engine, slides, hops, forwards, orbits, homing, shake, hop-slides, effect objects and their animation records, palettes (op 60 and the cycles), sounds, ShowDamage. |
| `src/battle/battle_program.c` | CD/1609, CD/1654, FD/E39C, CD/0B51, D1/F67A | The two program slots, loops, calls, jumps and waits on the shared file, colour records (fades toward black or white), the op-80 palette staging, the screen shake, BG3 load, palettes and block requests. |
| `src/battle/battle_layer_motion.c` | CD/1FC8, CD/1C63, CD/1C7B, CD/19E5, D1/F47C, D1/EEA5, D1/EEC4, D1/EFD0, D1/EFE3 | The BG3 motion ops: the hanging tail, orbits, jitter, scattered bolts, and the per-line scroll table that stretches, ripples and breaks a picture. |
| `src/battle/battle_window.c` | D1/F9AF, CD/2466, CD/367C, CD/3952, CD/3189, CE/EA7E, CD/2660-28D2, CD/1E27-1F4D, CD/3C8F | The window rasterizer: segments, quads, triangles, wedges, shapes and half-planes into two buffers of 224 line spans. It also covers the two 3-D objects (A2-A8, AE, B1, BC, C2, C6): projection, rotation about three axes, the D1:EC5F spin models (BA/BE) and the scaled triangle fill. |
| `src/render/render.c` | CF/EDB8, CD/0607, CD/06B4 | Effect-object cells as 16x16 OBJs, the BG3 layer, window spans as WIN0/WIN1 per scanline, fades and blending. |

`tools/extract_battle_script_assets.py` emits banks CD–D1 unchanged, a table
of each opcode's length and frame cost read from its C1:7A6B handler, all 256
OBJ effect sheets decoded to GBA tiles and every effect frame table. Nothing
is decoded at run time except the BG3 sheets of the effect in use.

## How actions are dispatched

`battle.c` builds the original action: PC techs via CD:45A6, items via
CD:5C26, PC physicals via CD:4000/4007/400E (40 px range for ranged weapons),
enemy attacks via CD:4926/4F26, enemy techs via CD:5526. A combo's roles follow
the tech's character order in CC:249F (Aura Whirl is Marle, then Crono). Role 3
is the primary target and later roles are the rest of the hit set. The script
moves and poses the combatants. Op 50's second visit puts up the damage, and
op 01 ends the action. HP still changes when the action closes, as before.

## Graphics on GBA

- **Effect objects.** These are the six sheets the action stages (code C0 on
  the SNES). Each cell is packed into a 48-slot cache in the top 192 tiles of
  the actor OBJ area while a script draws, and SNES OBJ palette 0 becomes GBA
  palette 15. Objects are drawn only when attached to a combatant (ops 73/74)
  and are hidden while numbers are up.
- **BG3 effect layer.** The four 2bpp sheets (CF:8000 words over CF:0000)
  become char block 2, twice, once for SNES palette 6 and once for 7, so
  CGRAM 24–31 keep their positions. Requested blocks (CD/107D) fill a 64x64
  map in screen blocks 24–27. While the program's TM shows BG3, the arena's
  front GBA layer takes it at priority 0, and the arena and actors step back
  one priority. BG3 colour addition is GBA alpha 16/16 (8/8 for half).
- **COLDATA bands (Frog Squash, Aura Whirl).** Op `80` (CD/2A4A) runs its
  sub-command through the table at CD/2A51. `80 00`, `80 0E` and `80 13`
  (CD/2D4A, CD/2D44, CD/2D39) build the 96-band COLDATA table in
  `$BB06/$BB86/$BC06`, entries of four lines, or twenty for `80 13`; `80 01`
  (CD/2D1F) rotates it by one band; `80 10` (CD/2B45) zeroes every band. Any
  program that starts the table on a fixed-colour BG3 draws it
  (`program_band_use`, `band_table`): Aura Whirl (effect 3, techs `$39` and
  `$4B`), Frog Squash (`$41`) and effects `$37`, `$3A`, `$8D`, `$96`, `$9F`,
  `$B3`, `$B6` and `$CD`, and the programs that also put BG3 on the sub screen
  (effects 4, `$74` (tech `$47`), `$BD` and `$BE`). The bands' HDMA writes
  CGWSEL from `$BB05`, which is 0, so while they run colour math adds the fixed
  colour whatever the program chose before. The renderer keeps BG3's eight
  colours (CGRAM 24-31, or CD/1004's) in a private bank and adds each line's
  band to them, saturating. HBlank DMA writes the rows; when DMA0 already
  streams a window raster (Aura Whirl's rings), the HBlank interrupt writes
  them (`platform_hblank`). Program command `80 09` draws Frog Squash's eye
  and body-detail objects from the second program slot; `80 0A` and `80 0B`
  advance their bobbing motion. The field's palette entries remain available
  for room lights and cycles.
- **Room colours (Lavos).** Op `F8` (CD/17BE) copies one room colour over another in both
  palette pages: tech `$A5` makes the inner room's floor glow with it. Op `F2` (D1/ECF3) and
  `80 17`, `80 18` and `80 1A` ask the last fight's room for an era, a second vortex, their
  joining and the white (`room_commands`); see
  [battle-stage.md](battle-stage.md#the-cores-vortex).
- **Windows.** W1/W2 spans go to WIN0H/WIN1H every line. The three regions
  (inside W1, inside W2 only, outside) take the arena, BG3 and colour math by
  the SNES window rules. Fixed-colour addition and subtraction become GBA
  brightening or darkening by COLDATA's strongest channel.
- **Fades and shake.** Mode 4/5 colour records fade their exact CGRAM words in
  the BG palette (which keeps CGRAM's layout). A record covering most of
  $80–$FF fades the actor palettes. The shake offsets the arena layers.

## Verification

- `python tools/battle_script_census.py`: every one of the 481 distinct scripts
  parses with ROM-derived op lengths (127 opcodes).
- `python tools/battle_program_census.py`: all 123 programs that real effects
  name parse to their end. Ten handlers missing from the reference
  (C2 C6 C8 DD E2 E4 EC F2 F3 F8, plus AD AE BB ED) were read with REA/Rizin.
- `python tools/checks/battle_script_report.py` builds a focused cartridge and runs
  every dispatchable script on mGBA. **937 battle scripts end, with no
  faulting op.** The earlier tech 1D timeout used a Blue Imp pose for a
  Slash/Lavos technique; the census now uses Slash and additionally checks
  both other ROM-declared users. The 22 remaining timeouts are items DC–F1,
  which cannot be used in battle. This isolated script completion check does
  not establish that every enemy action matches a real encounter.
- `tests/test_battle.c` covers Aura Whirl's roles and the scripted Tonic. The
  battle suite passes on the ARM test cartridge.
- `tools/checks/dev_tech_probe.py` gives Crono and Marle every tech in the Gato fight
  and saves frames. Checked by eye: Slash, Lightning (darkened arena, BG3
  bolt), Lightning 2 (screen-wide bolts, window flash), Aura, Ice, Haste
  (clock and window column) and Luminaire (rotating 3-D beams over the
  darkened arena, then the dome).

## Timing against the SNES

`tools/checks/snes_tech_timing.py` restores the canyon state before the Blue Imp
ambush on SNES9x, walks into the fight, gives Crono every tech (a measurement
poke of the sheets), casts with pad input, and records each frame's track
cursors (`$5DBD + 4t`, 24-bit), the feet (`$1D0C/$1D23`) and the program
cursors (`$CA35 + 16k`). `tools/checks/port_tech_timing.py` does the same on
the cartridge at the `blue-imps` checkpoint, reading
`g_battle_script_debug` and `g_battle_script_ip`. Build with
`python tools/build.py --define CTA_SCRIPT_ONLY` to send every action, Cyclone
included, through the scripts. Frames count from `$A013`'s rise, with the
first Blue Imp as the target:

| Tech | SNES show / close | Port show / close | Difference |
| --- | --- | --- | --- |
| Cyclone (1) | 234 / 320 | 234 / 320 | 0 / 0, every op on the same frame |
| Lightning (3) | 263 / 325 | 263 / 325 | 0 / 0 |
| Spincut (4) | 201 / 265 | 199 / 262 | -2 / -3 |
| Lightning 2 (5) | 412 / 475 | 405 / 468 | -7 / -7 |
| Cyclone, native choreography | - / 320 | - / 274 | - / -46 |

The live cartridge now dispatches Cyclone through the source script as well:
the standard development build measures show/close at 234/320 when opened
59 frames after the first enemy step. This also restores its script sound
commands 78 91 and 78 FF, which the older native choreography omitted.

Two divergences were found and fixed:

- **The staging lead.** C1/40A6 runs C1/4310 once before its frame loop. The
  staging (C1/4850 and on) is a chain of frame waits, and CD/0018 adds the
  BG3 sheet uploads of CD/0EBD when the effect has a program. The first op
  runs 22 frames after `$A013` rises, or 53–54 with a BG3 program. Before the
  fix, the port started on the action's first frame. `battle_script_begin`
  now sets `lead` to 22, or 22+32 when `$987C != FF`. CD/0EBD also waits 31
  frames when `$2A21` bit 0 is set, or 15 when `$2C66|$2C67` bit 2 is. The
  native action lead applies both waits and initializes the source display
  mask for bit 0. The Lavos Core backdrop and its victory FX84 use the
  separate CE:E18E/D1:EA4B service.
- **The close.** C1/41BA clears `$A013` two frames after op 01. The port
  closed on op 01's own frame and now waits the same two (`tail`).

The rest traces to positions, not the interpreter. Spincut's slides and
Lightning 2's bolt objects (`12 18` to the targets' feet) cover different
distances because the port casts at another moment of the imps' wander: the
SNES runs cast 59 and 1016 frames after the first enemy step, the port as soon
as Crono's turn comes up. Every op before those slides lands on the same frame
on both sides. Slash was measured on the SNES only on turns whose target was
not recorded, so it is not in the table.

## Positions against the SNES

`tools/checks/battle_feet_compare.py` walks into the same ambush on both sides,
idles, and prints every unit's foot each frame (`$1D0C/$1D23` on the SNES,
`g_battle_feet` on the port), aligned on the first enemy step.

- **Formation.** The imps start at (168,83), (184,156) and (67,159) on both
  sides. The port's third imp lands from its ambush jump at y 159 + 15/16,
  which reads as foot 160 against the SNES's 159. Crono's foot is x 128 on the
  SNES. In the port it is 128 when the walk starts at x 135 or 137, and 129
  from the `blue-imps` checkpoint's own start at 136: the stop position
  depends on the walk's phase.
- **Fixed: arena collision.** C1/285A + C1/2926 test every 16x16 cell of the
  arena grid `$7BFD` under the projected body box: foot x +/- E4 byte 7, foot
  y - byte 8 to foot y + 8 (+0 when `$2989` bit 2 is set). CC/E46D builds the
  grid from a template that walls the two outer columns and rows, ORed with
  `$2B23`, which is the field tile's mover bit (prop2 bit 7), cell for cell.
  The port tested one foot pixel against the field's walls. Imp 0, heading
  down-left at Crono, now hits the cell under it and deflects due west as on
  the SNES (`arena_blocked` in `battle.c`; the world host answers per tile).
  The first leg of all three imps, and the long pause after it, now match the
  SNES frame for frame through frame 240.
- **Fixed: the lost idle frame.** The idle loop (C1/1080) waits twice per
  pass, and `$E5` flips once per half-pass. On the SNES it holds one frame in
  five, so each ATB tick takes 2.5 frames, while the per-frame mover stepper
  keeps running. The port ticked the ATB every 2 frames and now skips the
  same fifth frame (`idle_clock`). That frame is also what the enemy
  handler's four-of-five `clock` models.
- **Fixed: enemy action timing.** The pause after the first leg is imp 1's
  attack. Both sides start that turn on frame 79, when C1/84BD clears the
  arrival latch `$9826+X`. On the SNES, `$A013` rises 3 frames later and the
  first op runs 24 frames after that, and `$A013` clears 5 frames after op 01
  sets `$9876`. That is 4 frames longer before and 3 after than a PC action,
  and enemy scripts now take both. The native Blue Imp choreography struck at
  frame 119, while the SNES shows the damage (`$A3D1`) at 178. Enemy
  physicals now run their ROM scripts, and the attack matches the SNES at
  ShowDamage (178) and close (243).
- **Fixed: the turn scheduler.** C1/8030-8097 builds the turn order `$B163`
  at battle start. It lists the present PCs and enemy slots 3-10 (`$AEC6` = 8)
  and draws them in random order with C1/AF22, redrawing used entries; the
  canyon fight gets [5, 7, 0, 6, 10, 4, 3, 8, 9]. The idle pass counter `$27`
  rises once per pass, and on odd passes (every 5 frames) C1/82B3 runs 13
  channels. Each channel scans the order from its pointer `$B179[ch]` for the
  first unit whose flag `C1:B947[ch] + unit` has bit 7 set. It leaves the
  pointer just past that unit and marks the channel pending, or resets the
  pointer to 0 when none qualifies. Channel 12 (`$B185`, flags `$B03A`, set
  to 0x81 when the unit's ATB runs out) is the turn channel. Its handler
  C1/847E offers that one unit a turn, under the existing ATB-zero and
  arrival gates. The port checked every unit every frame. It now keeps
  `turn_order`, `turn_ptr` and `turn_pass` and runs `turn_channel` on odd
  passes. This reproduces every observed `$B185` value (3, 0, 3, 0, … then 6,
  7, 0, 1, 3, …). Imp 2 now starts at 278 against the SNES's 274, where it
  used to start at 264, and imp 0's chained second leg matches. Unit tests
  that force an enemy ready set `battle.turn_unit` to stand for the channel
  reaching it.
- **Still different: lag.** See `docs/battle-trace.md`, which now holds the
  idle-loop model and the current numbers.
- **Settings.** The SNES save is in Active mode (`$2990` C4, `$2989` 00) and
  the checkpoint in Wait mode (84, 88), so enemies stand still in the port's
  tech menus. `tools/checks/port_tech_timing.py` now pokes the SNES values, and
  `--open-at N` opens each action N frames after the first enemy step.

## Enemies that arrive during a fight

Enemy AI command 07 (C1/9B8D) changes an enemy into a waiting form; commands 10 and 16
(C1/9E98) revive fallen parts. Each names an animation script: 7C, 7D or 70 for forms, AA, AB
or 7A for revivals. Stats, HP and gauge are set when the command is chosen, the message box
comes first, and the script then runs as an action (`BATTLE_ACTION_FORM_CHANGE`,
`BATTLE_ACTION_REVIVAL`) with the arriving seats in `hit_set`. A unit stays unseen until op 5D
(C1/5CF1, a form) or op 2C (C1/58AB, a fallen unit) shows it. A new form stands where the old
one stood, and its HP is capped at its own maximum when the action closes.

| Script | Frames, SNES / GBA | Enemy appears, SNES / GBA |
| --- | ---: | ---: |
| AA (Guardian) | 263 / 266 | 121 / 126 |
| AB (Giga Gaia) | 253 / 266 | 90 / 95 |
| 7C | 64 / 73 | 27 / 32 |
| 7D | 102 / 111 | 28 / 33 |
| 70 | 106 / 114 | 24 / 28 |

## Known limits

- The frame-by-frame comparison covers Crono's techs in one fight. Enemy
  actions and items use the same lead unmeasured. Gato's song, measured in
  another state, first ran 34 frames in.
- The native Cyclone choreography closes 46 frames before the SNES does. The
  script path matches it to the frame.
- The spin models (BA/BE) appear in techs 20, 41 and the triple 6B. Their
  colours differ from the SNES; see "Effect pictures against the SNES" below. Mosaic
  and the afterimage drawing (A4) are not drawn.
- The half-plane (97) and the shape placers' edge clipping are simplified.
  Tints follow [colour tints and battle pans](color-tint.md); windowed
  subtraction alone loses its hue.
- Only one SNES window region can be told apart where W1 and W2 overlap. The
  GBA layer that hosts BG3 loses its own arena tiles while an effect shows. It is
  the layer with the fewest filled map cells.

## Effect pictures against the SNES

Player techs were cast in the Spekkio fight and enemy techs by a Blue Imp or by
Spekkio, on both machines, with a screen saved every 8 frames. The pictures agree
in what is drawn, where and in which colours, apart from the list at the end of this
section. Ids are hexadecimal; "E" marks an enemy tech.

### Which sprites take colour math

- The SNES applies colour math to OBJ palettes 4-7 only, and only when CGADSUB
  names OBJ (bit 4). `$993C` holds each combatant's palette: the party starts in
  4-7, enemies in 0-3. `CtScriptUnit.lit` is that choice. C9 (CD/1B78) flips bit 2 of
  the palette for every unit; op 69 puts a unit in palette 4 and op 6A returns it.
- A windowed tint is a GBA layer over everything behind it, so sprites the SNES
  leaves alone step in front of it (`fx_math_objects`), unless scenery or a covering
  BG3 has a pixel over them. A tint without a window goes through palette rows.
- Ops 6B and 6D turn colours 1-12 of the flash row at a rate (C1/5EDF). Healing
  sets the party's palettes to it: that is the glow of techs 1D, 24, 39, 4B, 4D, 50
  and 5C.
- Where BG3 only lights sprites (the healing curtain), copies of the lit sprites in
  OBJ-window mode clip the blend to them.
- A program that fades the flash row shows its base colours instead, a blue ramp
  that every fight shares: the caster of E7A.

### The live colour page

Records write the live CGRAM page from the base page, so the last write to a colour
wins (`CtBattleProgram.page`, up to 12 writes). A white fade of red or of blue alone
(FD:E64F) writes one byte of each colour and leaves the other byte as an older fade
left it. Record modes 20 (FD:E532) and 30 (FD:E4E8) turn a run of colours; effects
05, 07, 1F, 2D, 60, 6E, 6F, 80 and 8F use them on BG3's three colours.

### Layers and order

- Op 9D removes layers from the main screen; E7A's star field shows because the
  arena's BG2 is off. Op B0 without its bit for a front BG3 leaves that layer under the
  sprites.
- An object placed by op 73 is written to OAM just before the combatant it is
  attached to. Combatants written earlier cover it: Ayla rides the crystal of tech 53,
  and Crono is under the comet of tech 47.
- `D9 00` is OBJ priority 0, behind the arena's floor, not "no choice".

### Domes

Techs 34 and 36 and E62 subtract the scene from BG3 and halve the result (CGADSUB
C4). The GBA cannot subtract one layer from another. BG3 takes the difference from
the arena's mean colour, sampled over a grid, and every sprite piece whose centre is
inside takes its own difference in a spare OBJ palette.

### Cost

The slowest frame of each swept action, over 19,424 frames of 28 party sweeps, has at most
267,000 of the 280,896 cycles, and none is late, as before. Testing every sprite
against the scenery pixel by pixel took up to 191,000 cycles a frame from the
cartridge. In ARM code in the field bank, comparing whole tile rows, it takes 11,000
to 54,000. `fx_obj_order` runs there too. The field bank is 6,160 bytes, below the
stage bank's 7,880, which sets the IWRAM budget.

The two boss stages have less time to spare. All 116 party techs, cast on each, before
the effect pictures were corrected, with them, and with the savings listed in "Work taken
out of every fight frame" in [the battle stage](battle-stage.md):

| Stage | Frames | Late before | Corrected | With the savings | Mean net cycles before | Corrected | With the savings |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Magus's | 50,028 | 14 | 22 | 0 | 108,135 | 109,295 | 102,200 |
| Devourer's | 50,924 | 0 | 5 | 0 | 101,661 | 102,657 | 96,811 |

Three rules keep the cost there:

- `page_write` drops a write that the live page already shows, so a program that
  reloads its palettes every frame does not rebuild its fades (`page_serial`).
- A stage maps only the bound points an operation uses (`CtProgramPointMap`).
- `sky_beam` walks its two parallel edges with one step, in the battle bank.

### What still differs

| Difference | Seen in | Reason |
| --- | --- | --- |
| A windowed tint or beam also colours the black surround of the arena. | 3F, 5C, 41, E10 | The backdrop cannot be left out of a GBA window blend. |
| The floor inside a dome is one flat colour. | 34, 36, E62 | See "Domes". |
| Colours are not turned on OBJ palettes. | effects 38, 84 | Only the BG3 runs are drawn. |
| The party stays visible under the giant frog's shadow. | 65 | The SNES drops them: the frog's cells are added about seven times while the CPU is busy and fill OAM. It is a slowdown fault, not a rule. |
| An object behind its own combatant does not cover the ones after it. | op 74 objects | The GBA ranks sprites by priority before OAM order. |
| Some flashes and rings come 8 to 32 frames earlier. | 53, 71 | SNES upload and CPU waits. |

E43, E1A, E21, E4C and E86 never finish in either SNES fixture, because they need
their own formation, so their pictures are not compared. E92 stalls after its first
beam. Techs 06 and 10 need a fallen ally and were not cast. No enemy AI script casts
E7A.

## Column shapes and effect sprite order

- Op 8B shape 2 (Haste, Geyser and every other column) is CD/347D's rows plus
  CD/34F1, which fills every line from 0 to cy-1 with the centre row (`$BA00`),
  over the circle's upper half. The SNES draws a column standing on the
  flattened lower half, a cylinder's foot. The port used to stop the column at
  cy-r and draw the narrowing upper half-circle under it, which looked like a
  rectangle stacked on a semicircle. `tests/test_battle_script.c` checks it.
- Effect OBJs now keep their SNES OBJ priority (`$AB5F`, op D9, default `$A5E3`).
  `fx_obj_order` (render.c) maps it the way the actors are mapped, one step back
  while the BG3 layer shows. It then keeps the SNES OAM order against every
  actor each piece overlaps: front effects (place 0x40) cover them, back
  effects stay under them. Before this, every effect was GBA priority 1, so back
  effects showed over the actors and over high-priority arena tiles. The Magus
  stage keeps its own layering.

## Effect object priority from the battle flags

- Every effect object starts an action with `$AB5F` and `$AB57` = `$A5E3`
  (CC/E3FC), and op DA (C1/75AD) restores `$AB57`. CF/FBAE sets
  `$A5E3 = 0x20 | ($2989 & 0x10)`, where `$2989` is the battle's op D8 flag
  byte. A fight with bit 4 set draws its effect objects at OBJ priority 3
  instead of 2. The same value seeds each combatant's `$99B5`/`$9F3B`.
- The Ocean Palace Lavos fight (scene 467) has `$2989` 0x91. The port fixed the
  default at 0x20, so the cells of "Destruction rains from the heavens" sorted
  behind the arena's background layers. Rings showed as cut rectangles, and
  most beams were hidden. The script state was already right: the eight object
  slots' mode, frame, position, dwell and visible counter, and packet D1:0060
  entry 60's cells, match the SNES frame by frame. Drawing was the only
  difference. `CtScriptAction.battle_flags` now carries `$2989` and
  `CtBattleScript.object_attr` holds `$A5E3`. `tests/test_battle_script.c`
  checks both values of bit 4.
- How it was found: play `events-ocean-palace-lavos.ctm` on the SNES oracle
  and read `$A1A8` (mode), `$A1B0` (dwell), `$A1B8` (cursor), `$A1D8`
  (visible), `$A2C0` (frame), `$A240`/`$A250` (x, y), `$AB5F` (attribute),
  `$A05B` (cells per frame) and `$4500` (cells) during the action ($A013 set,
  SNES frames 8747-9093). Compare them with `CtBattleScript.object[]` on the
  `boss-lavos-ocean-palace` checkpoint. CF/EEF0 is the SNES object draw. It
  skips a slot whose dwell is 0, as the port does.
- Combatants use their battle `$99B5` attribute while a battle is active.
  CC/E3FC seeds `$99B5` and its restore copy `$9F3B` from `$A5E3`;
  C1/7583 restores the combatant copy for op DA. The renderer follows
  CF/EAAD's battle attribute rather than the field `$0C00/$0C01` pair,
  including script op D9 overrides. This applies to every combatant and
  assembly piece, including dissolve pieces. The Magus stage retains its
  separate depth arrangement.
- Field priority can place an animated battle sprite in front of a doorway
  when its idle field assembly was placed at priority 3. Battle priority is
  independent of that field placement, so moving poses and techs keep the
  arena's original layering.

### Battle windows and arena fades

- Delta Force's D1:9546 window program builds three cyclic vertex orders.
  CD:2CB3 (op 80 05) rotates each of the two triangles in its working
  object data. CD:0607 consumes the BG3 upload quadrant with its map
  block, so a later block without B7 targets the default quadrant.
  Applying both rules restores the textured red panel in the shared BG3
  renderer.
- CF:E83A puts combatants marked by op 27 ahead of the foot-sorted list.
  Op 28 releases that priority. In Guardian's Fire Whirl, the SNES
  capture shows Crono over the body during the leap.
- CC:EC63 reads the arena type and background palette limit from E1:DE00.
  CD:0B1E clips ordinary background fades at the limit. Op 80 11 enables
  the dedicated body-colour fade on the other side of that boundary.
  The Fire Whirl frame dims Guardian's arena while leaving the body and
  both Bits lit. The same rule applies to every arena of this type.


## Leaps and impact shakes

Frog Squash (effect `$41`) moves its BG3 frog and the frog's OBJ eyes with two
program ops, eight steps a frame:

- **`CD n` (CD:1AEB)** starts a leap from the slot's current `$CA60`: speed
  `$FFFF` in 1/65536 pixels per step, and `$FFFF / n` taken off it per step.
- **`CE` (D1:F559)** takes one step. The speed runs down, then back up, and the
  16.16 height follows it. When the speed carries past `$FFFF` the slot is
  rising again. The OBJ slot (X = `$10`) subtracts the height from `$CA54`; the
  BG3 slot adds it, because its value is a scroll position.

`tests/test_battle_script.c` holds the first 32 frames of the leap against the
values the untouched ROM program writes to `$CA60`.

**`C0` (CD:1D98)** is the shake of an impact. Both axes redraw their noise every
frame; each has an amplitude, an amplitude it steps to and the frames per step.
A first operand with bit 7 set stops the shake. Effects `$26`, `$40`, `$41`, `$57`,
`$68`, `$8B` and `$8E` use it, always on BG1 and BG2 (`$F0`).

## Doorway priority and shake edge streaming

The scene 304 Nizbel II encounter uses battle flags `$2989 = 0x92`.
The original ROM initializes all eleven `$99B5` attributes and `$9F3B`
restore attributes to `0x30`, matching `$A5E3`. During the jumping attack,
Nizbel II draws completely in front of the doorway. The battle-script
initialization and DA restore apply that same rule to every encounter;
field placement priorities do not override a combatant's battle attribute.

CD:0B51/CD:06C4 screen shake changes the displayed arena scroll. Streaming
only the unshaken viewport leaves newly exposed bottom/right cells stale.
Their unused palette entries can appear as a pink strip beside the HUD.
`stream_shake_edges` prepares those strips through the existing field cell
renderer while retaining the base view for effect compositors. The Magus
stage uses its separate backdrop path.

`python tools/checks/doorway_priority_test.py` replays 7,000 Nizbel II updates,
checks actual mGBA corner pixels, and runs Ayla's Boulder Toss. The failing
cartridge produces corner debris at update 1,127. The corrected cartridge
has no corner artifacts across 3,779 enemy-action updates. Boulder Toss
runs for 440 updates with no missed presentations or IWRAM bank damage.
The checkpoint replay passes 663 checks, with all 106 frames identical to
the timing baseline. The edge preparation adds 288 cartridge bytes and no
RAM, IWRAM or overlay bytes. Boulder Toss render cycles measure median
47,153 before and 48,171 after, maximum 90,951 before and 91,064 after;
both builds have zero late commits. Scene entry has no added work: the
additional cell preparation runs only during active battle screen shake.

## Status icons

C1/2F97 picks a unit's status effect from CC:F77F, and C1/3216 starts its
display: effects 6, 7, B, C and D cycle the PC's sprite colours 1 and 12
(CF/E7D7), and effects 1-5, 8, 9, A and E start an icon whose frame code
($A4D0) is 10, 10, 20, 30, 40, 50, 60, 10 and 70. Effect 3's setup (C1/3102)
also writes CC:F77B's two colours into the PC's colours 3 and 4; its icon
cells are blank. CF/EE2C draws the icon as one 16x16 OBJ at the unit's feet
plus the offsets of the CC:F6D4 + code + 4 * frame record, advancing the
frame (0-3) every CC:F5FC + code / 16 frames, and only on the frames it
draws. CF/EDB8 draws icons only while no action is open ($A013) and the
fight is not ending ($A0FE), and draws effect objects otherwise.

The art is SNES OBJ tiles 1A0-1DF, D1:3900 in the ROM, in colours 13-15 of
SNES OBJ palette 2 (D1:38F2) or 3 (D1:38FA). The port reads both from its
copy of bank D1: palette 15 holds them while icons show (palette 3's colours
at 10-12, its pixels moved to match), and each needed cell is decoded into
the frame's mask staging and copied to one of five slots (the Gato song and
crossbow tiles, and the four tiles after the numbers). Nothing else uses
those slots or palette 15 while no action runs; each side forgets the
other's art when it loads. The Magus stage keeps its flames in the Gato
tiles and shows no icons.

A live PC's status is rescanned when its idle pose comes due (C1/2E28), as
on the SNES, so an icon appears 2-7 frames after the status lands. Enemies
are rescanned every frame; the SNES scans them in turn (C1/305C).

Measured against the SNES in Spekkio's fight (seat 0 given each status), the
seven icons match in art, colours, position and frame rate. Cost: 1.4 KiB of
code and 64 bytes of battle state; no new data.

## Beam, bands and bent wedges

Op E8 (D1/FB72) draws window 1 as a band around line 6A and op E9 (D1/FB68) moves its edges:
the opening of Antipode Bomb III. Op 80 06 (CD/2C98) starts the beam of effect 19, Zombor's,
and op 80 07 (CD/2C8B) narrows it by two lines a step. Op 80 0D (D1/F108) bends both windows
along a sine, for the wedges of effect 72. The window tables of the band and the beam equal
the SNES's.
