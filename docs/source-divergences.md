# Intentional divergences from the SNES release

The SNES ROM is the source of truth for rules, values, timing and staging
(`AGENTS.md`). This page lists every place where the port deliberately does
something else to close a glitch or exploit in the original release, and
the Chrono Trigger DS names the port uses in place of the SNES's (DIV-003), and
the echo fade at song changes and pauses (DIV-004), the DS script and wording
restorations (DIV-005), seamless intro clouds (DIV-006), and semibold live
battle feedback (DIV-007), bounded native battle scheduling (DIV-008), 1999 A.D.
as a place to visit (DIV-013), the save point flash (DIV-014), full words
in the battle's top window (DIV-015), the Lost Sanctum's quest line (DIV-016),
five unobtainable items (DIV-018), the Wondershot's timing (DIV-019), the bonus
rooms' colours (DIV-020), the ways into the Dimensional Vortexes (DIV-021), the
room lights in fights (DIV-035), Crono's jump back in the prison (DIV-038), the
doorways of its storeroom bridge (DIV-039), the menu's opening sound (DIV-040),
the jingle of a gift's notice (DIV-043) and the elements in the menus (DIV-047).
Each entry names the original behaviour, the port's behaviour, where the change
lives and the test that holds it. The Magus fight's redesign is a separate,
standing exception and is described in [battle-stage.md](battle-stage.md).

Glitch reports are tracked in [bug-ledger.md](bug-ledger.md). An entry moves
here once the port's behaviour differs from the SNES on purpose.

## Changed from the original

### DIV-001: Guardia Forest 600 A.D. gives its Shelter once

- **Original.** Location 119 (script 116), object 47 at tile (29, 14). Its
  activate function (body offset `06AE`) tests local `$0F` (`7F021E`), calls
  object 48's function 3 so a critter jumps out of the bush, sets `$0F`,
  shows message `8E` and gives item `C8` (Shelter). Objects 45 and 46, the
  neighbouring bushes, test the same latch. Locals are cleared on every
  location entry, so leaving and re-entering the forest yields another
  Shelter each time: an unlimited supply.
- **Port.** The pickup is remembered in the save, in native byte
  `system[0x2E50]` bit 0 (`CT_SOURCE_DIVERGENCE_GUARDIA_FOREST_SHELTER`).
  On entry to location 119 with the bit set, `$0F` is set again before any
  script runs, so the forest behaves as the original does after the first
  find within one visit: the bushes stay quiet and no Shelter is given.
  New Game+ does not carry the byte, so each story finds the Shelter once.
  Saves made before the change find it once more.
- **Code.** `src/core/source_divergence.c`, called from the `CA` item handler and
  from `event_enter` in `src/event/event_vm.c`.
- **Test.** `tests/test_events.c`, "600 A.D. Guardia Forest": two visits,
  one Shelter.

### DIV-002: No second Epoch in Keeper's Dome after the wings

- **Original.** Story bit `$7F00EC` bit 2 parks the first Epoch on the pad of
  the Keeper's Dome hangar (location 243). Object 15 sets it when the Epoch
  is claimed (`04AA`, story below `$AE`). Object 16's prompt clears it only
  on the fly-out answer (`04D3`); the other answer (`04C1`→`04C9`) changes
  location to the 2300 A.D. map and leaves it set. Location 377 grants the
  wings (`$7F00BA` bit 7, `0882`) without clearing it, and a winged time
  trip never lands in the hangar (C2:47xx sends only a wingless trip into
  `0x1F2` to location 243). The hangar then shows the old Epoch beside the
  winged one. Boarding it writes `$7E0294 = $80`, stripping the wings from
  the real Epoch's flags, and starts a wingless launch: the "two Epochs"
  softlock (repeated time-warp sound or crash). Locations 241 and 242 test
  the same bit: location 242's initializer (`0018`) draws objects 16 and 17
  only while it is set, and object 16's activate function (`016D`) sets
  `$7F007C` bit 1, which Death Peak (location 244) requires before its
  guides appear.
- **Port.** On every location entry, if `$7F00BA` bit 7 is set, `$7F00EC`
  bit 2 is cleared in the hangar (location 243) and set everywhere else.
  The winged Epoch is the only Epoch after the wings, as the story intends,
  and Belthasar's terminal in location 242 stays drawn and can be spoken
  to. Nothing changes before the wings. A save that reached the wings with
  the bit clear, from the original's `04D3` answer or from a build that
  cleared it on every entry, gets it back at its next location entry.
- **Code.** `hangar_epoch_after_wings` in `src/core/source_divergence.c`,
  called from `event_enter`.
- **Test.** `tests/test_events.c`, "Keeper's Dome hangar": the parked bit is
  kept without wings; with them it is cleared in the hangar, and location
  242 reads it set and draws object 16.

## Closed by the native design

These glitches depend on how the SNES menu, save or transition code was
written. The port reimplements those systems natively, and the reimplemented
rules leave no path to the glitch. They are intentional divergences in
result, though no code exists only to block them.

| Ledger | Original glitch | Port behaviour |
| --- | --- | --- |
| CT-002 | Resetting during a save write leaves a partial slot; loading it can duplicate items, change characters or warp. | `src/core/save.c` keeps two banks per slot, each with a generation and a checksum over header and payload. A write invalidates only the older bank, so an interrupted write leaves the last committed record. A slot that fails its checksum is not offered for loading. |
| CT-003 | Pressing L/R with a direction while changing equipment unequips required gear or reads an invalid slot, giving +20 Magic and high elemental resistance. | `field_menu_input` handles L/R on the equipment page alone and returns before any other key. `field_menu_equip` checks member, slot, item class and character before changing anything, and there is no unequip action. No invalid item ID can reach a sheet. |
| CT-004 | Opening the menu as a field exit begins delays the transition, letting the lead walk out of bounds or past encounters (Truce Canyon, Lab 16, the Yakra skip). | `world_tick` opens the menu only when no exit is pending, and while an exit fades it removes A, Start, Select and L from the frame's input (`src/world/world.c`, `exit_fading`). |
| — | Healing the Dream Devourer past 32,767 HP wraps it negative and kills it (DS and Steam releases). | `src/battle/battle.c` adds healing in unsigned arithmetic and clamps to the target's maximum HP, so HP never wraps. |
| — | Learning a tech applies its TP again towards the next tech. | `single_reward` in `src/battle/battle_stats.c` carries only the remainder past each threshold into the next one. |

## Interface additions

These are not glitch fixes; they add an interface the SNES lacks.

| Original | Port behaviour |
| --- | --- |
| The field engine ignores Select. The SNES oracle shows Crono's bedroom unchanged after it; only the overworld opens a map. | Select in the field opens the DS-style area map: a parchment outline of the room's floor, filled in by quarters as the party walks. The overworld keeps its original era map. See [field-menus.md](field-menus.md#area-map). |
| The Select map of 12000 B.C. shows the islands over a plain blue ground (C2:648F skips the cloud layer). | The islands are shown over their clouds, as on the overworld. |
| One-line centred notices (items, gold, recovery, theft) are typed into the ordinary dialogue box. A notice that follows spoken pages shares that box: Mom's allowance turns the page from her lines to "Received 200 G!" (SNES oracle, `allowance-original-line`). | Every page that is one centred line shows in the item popup, not only a message that is one. `event_dialogue_is_notice` judges the page on screen, including the 11 DS pages whose centring blanks sit on a line of their own above the words (`Obtained 200 G!`), and the renderer closes the dialogue box before the popup opens. Test: `tests/test_events.c`, notice pages. |
| A notice page ("Got 1 Shelter!", Mom's "Received 200 G!") stays on screen until A is pressed; only a page ending in an `04` code ("Stole 500G!") closes itself. | A field notice page, the theft page included, closes itself after 120 frames (two seconds) on screen (`NOTICE_FRAMES`, counted from the frame the popup or box appears, so a spoken box closing first takes none of it), exactly as if A had been pressed, even when its pause codes would hold it longer; A still closes it at once once the page has finished showing (`world_notice_timeout` in `src/world/world_pages.inc`). Spoken pages and choices still wait for A. A notice whose script polls the sound driver next (`ED`/`EE`, found by `event_dialogue_waits_sound`) is held instead: the sealed family boxes in the Truce Inn (scenes 12 and 117: `EC 14 2E`, `BB D5` "Sealed by a mysterious force...", `EE`) keep the popup up while song 2E plays, ignore A, block walking, and close the frame the song ends. Test: `tests/test_events.c`, Truce Inn family box. |
| A naming screen opens as soon as the script asks for it. | Every naming screen after Crono's cuts to black and fades in over 16 frames, one brightness step a frame, with input ignored until it is fully lit (`world_name_begin`, `WorldState.name_delay`; the fade in `render_frame`). |

## Sound

### DIV-004: The echo fades out when a song stops, changes or pauses

- **Original.** The S-DSP echo is one delay line (EDL × 16 ms) with feedback
  (`EFB`). When a song is replaced (`$10`/`$11`/`$14`/`$15`, including song
  `$00` for silence) or stopped (`$F0`, `$F1`, or a fade reaching zero), the
  driver keys the voices off and leaves the line alone. The old song's echo
  keeps coming back and recirculating, under the new song or over silence,
  until feedback wears it down. A song with a different delay clears the line
  and waits out the reallocation.
- **Port.** At those moments the old song's content still in the line plays
  back once, under a linear fade of 100 ms (or one delay, if the delay is
  shorter), in steps of 28 samples (2 ms), and is never fed back. What the
  new song sends to the echo during that time is untouched, and it returns
  exactly when the old content has run out, so the new song's own echo is
  unchanged. A song with a different delay length needs the line cleared,
  so there the fade is cut to 20 ms (enough to avoid a click) and the new
  line starts when it reaches silence; the new song and its effects lose at
  most that much of their first echo. When a song stops, its releasing notes stop feeding the echo, so nothing
  new rings after the fade. The dry voices still release as the driver does.
  Pause (`$F5 nn`, the battle's Start pause, `CD:3E44`) silences the voices
  on the SNES and lets the echo ring out at the song's feedback; the port
  fades the line's content in the same way as at a stop, and on resume
  (`$F5 00`) the echo builds again from the voices.
- **Code.** `echo_tail_fade`, `echo_request_delay` and `echo_frame` in
  `src/audio/audio.c`; called from `song_start`, `stop_music` and the Music Box DS
  song start.
- **Test.** The Marle collision in Leene Square (song `$06`, then `$00` and
  effect `$8E`), recorded from the emulator's own audio output before and
  after the change; see [audio.md](audio.md#verification).

## Names

### DIV-003: Chrono Trigger DS names, and the Grandleon

- **Original.** The SNES names its items, techs, enemies, places, stats and
  chapters in its own fixed-width tables (`CC:0B5E` items, `CC:15C4` techs,
  `CC:6500` enemies, 11 bytes each) and in its dialogue and descriptions:
  Tonic, Power Tab, Hench, Magus's Lair, Power and Hit, The Final Battle. The
  hero's sword is the Masamune, and its spirits are Masa and Mune.
- **Port.** Every name changed by Chrono Trigger DS takes its DS form, after
  the list at <https://chrono.fandom.com/wiki/List_of_Chrono_Trigger_DS_name_changes>:
  Potion, Strength Capsule, Underling, Fiendlord's Keep, Strength and
  Accuracy, Dream's End, and so on. The sword is the Grandleon and its
  spirits are Gran and Leon (the boss is Gran & Leon), everywhere, the DS
  bonus content included. Grand Dream keeps its name: the DS's "Master Mune"
  names the spirit that is now Leon.
  - The ROM's name tables are renamed by index. Where one SNES name stands
    for several DS ones (Hench, Groupie, Retinite, Fire Whirl), the DS ROM's
    own table at the same index decides; its enemy and tech tables share the
    SNES order. Every tech takes the DS table's name, spacing included
    (Sword Stream, Gatling Kick, Poyozo Dance, Dark Matter), except index 116,
    which stays Grand Dream.
  - Items whose words the SNES joins to fit ten letters are spaced as in the
    DS table (Steel Saber, Bronze Helm, Power Glove, Seraph Song), and so are
    the techs their descriptions name (Eternal Darkness, Omega Flare, Spin
    Strike). Pico Magnum is two words here; the DS writes Picomagnum.
  - Places take the names of the DS table `msg/big/w_map.msg`, which has the SNES table's
    order (`places`): Site 32, Manolia Cathedral, Denadoro Mountains, Derelict Factory. A
    room keeps its own part ("Site 32 - West"). Vynega's Fort and Fiona's Temple stay.
  - Joined enemy names (Terra Mutant, Mother Brain) and battle messages
    (Needle Spin, Gaia Magnade, Hart Fire Sword, New Grandleon)
    are spaced too. AmpliFire and Breakdown stay one word, and "GolemBoss" speaks as the Golem Overlord.
  - Enemies whose names the SNES leaves blank take their DS names in the target window
    (`enemy_parts`): Lavos, Left Arm and Right Arm in the inner body, Lavos Core for its
    bits, Queen Zeal's hands, Giga Gaia's arms and others. One the DS has no name for takes
    that of the first named enemy beside it, and "???" if there is none. Linked bodies
    (Zombor, Mother Brain) keep the name of the part that leads them.
  - Dialogue, descriptions, battle messages, location and chapter names are
    renamed whole word by whole word, plurals included. Names that are also
    ordinary words or name something else in the script (Life, Guard,
    Zeal, Siren, Heal, Barrier, Shield) are left in running text;
    "Heal" and "Revive" change only where the text quotes the item.
  - The second ending movie's caption names the Grandleon. See
    [movie-playback.md](movie-playback.md#renamed-caption).
  - The developer checkpoint list uses the same names, and its boss rows'
    ids follow them (`boss-gran-leon`, `boss-queen-zeal`, ...).
  - Three of the Fiendlord's generals and a sword take the Japanese names, which
    neither English release has: Ozzie is Vynega, Flea is Mayoné, Slash is Soizo,
    and the Slasher and Slasher II are the Soyabane and Soyabane II. The table
    `characters` renames them in every text, and `characters_kept` lists the
    phrases where "slash" is the word or part of a tech (Wind Slash).
  - The status page reads Strength and Accuracy for Power and Hit.
  - The element badge reads Light for Lightning (the DS name). The port
    draws its own art for every badge at the SNES size and place. Robo, who
    has no badge on the SNES (`C2:A2C6` gives him `8`, none), shows Mecha, and
    Ayla, also none on the SNES, shows "???". See
    [field-menus.md](field-menus.md#element-badges).
  - SNES mode uses the original item, enemy and tech names with expanded
    spacing and abbreviations. The final triple tech is Mastermune. See
    [ds-story-dialogue.md](ds-story-dialogue.md#translation-setting).
- **Code.** `data/ds-name-changes.json` holds every rename; `tools/ds_names.py`
  applies it in `extract_battle_assets.py`, `extract_events.py`,
  `extract_shop_assets.py`, `extract_world_labels.py`, `dream_text.py` and
  `extras_viewer_assets.py` (DS Extras text). DS names run to 17 letters, so
  `ct_battle_*_names` rows are `CT_BATTLE_NAME_BYTES` (18) wide, and the shop
  list closes up the advance of a name that would reach its price
  (`art_text_fit`, `src/render/render_menu_art.inc`). The battle list's widest name
  (Carpenter's Tools, Antipode Bomb III) is 75 pixels of its 77.
- **Test.** `tools/checks/test_ds_names.py`, `tools/checks/test_battle_assets.py`, `tools/checks/test_shop_assets.py`,
  `tools/checks/test_world_labels.py`, `tests/test_events.c` and `tests/test_shop.c`
  read the DS names; `ds_names.rename_table` refuses to rename an entry
  whose ROM name differs from the recorded SNES name.

### DIV-005: DS story script and restored dialogue

- **Original.** SNES message tables supply the English SNES translation,
  original line layouts and original text-delay controls.
- **Port.** All 4,341 original story-dialogue records use the verified local
  English DS script. Source-keyed edits restore the specific profanity,
  sexuality, religion and alcohol examples in the Chronicles censorship listing.
  The exact item name is **Toma's Saké**, with the accent retained in both fonts.
  Other deliberate labels include Mayoné's Bra, Vynega's Undies, Alluring Bra, Fiona's Temple,
  Tavern and Shining. Light retains the DS element name and original damage
  flags, with narrower rounded badge lettering and a softer border. This entry
  supersedes the ordinary DS names of those items and that tech in DIV-003. Grandleon, Gran and Leon remain as in DIV-003.
  The Factory's door and crane codes name L and R where the original names X and
  Y ([ds-dialogue-buttons.md](ds-dialogue-buttons.md#factory-codes)).
  The item, equipment and shop pages add the DS item descriptions above the
  original effect text ([shop-ui.md](shop-ui.md#item-descriptions)).
- **Boundaries.** The SNES event bytecode and all gameplay conditions remain
  authoritative. DS page and text-delay controls are presentation differences,
  except in Magus's three speeches before his fight, which are timed to his theme as on the SNES.
  Choice-result lines, item selectors and numeric widths retain the SNES VM's
  meanings. Character and Epoch references use runtime names.
- **Code and evidence.** `tools/story_text.py`, `tools/dialogue_restoration.py`,
  `data/dialogue-restorations.json`, and the existing event and DS text
  extractors. [DS story dialogue](ds-story-dialogue.md) gives the source links,
  coverage, intentional adaptations and verification details. Do not revert
  these text differences as SNES accuracy fixes.
- **Tests.** `tools/checks/test_story_text.py` and the story-presentation cases in
  `tests/test_events.c`, together with cartridge and checkpoint verification.

### DIV-006: Seamless Blackbird intro clouds

- **Original.** Scene 366 paves BG2 with one opaque 64x64 cloud tile, each
  column of tiles 32 pixels lower than the last. The tile's edges do not
  match, so every join shows as a line.
- **Port.** The room's asset conversion removes the smooth brightness step at
  every join, using the original palette. The repeating cloud art remains
  recognizable, with continuous joins in both directions. This presentation
  improvement is intentional; do not restore the original seams during
  accuracy work.
- **Boundaries.** Only this background in the Blackbird attract shot changes.
  Motion, staging, ship graphics, palettes, music and timing retain their source.
- **Code and evidence.** `tools/cloud_seams.py` (`repair_chips`), called by
  `tools/extract_opening_assets.py`; `tools/checks/test_cloud_seams.py` and
  [attract-demo.md](attract-demo.md#known-differences).

### DIV-007: Semibold port battle feedback

- **Original.** Live damage/healing digits and the two-tile MISS label use
  SNES OBJ tiles 190..19B from D1:4C80 with D1:4D80 colours.
- **Port.** Live feedback uses semibold glyphs derived from the shared port
  5x7 font, with a dark edge, warm white damage and green healing. The row
  advances nine pixels per character; MISS spells four glyphs. Original
  popup values, motion curves and lifetime remain unchanged. The recorded
  attract demo retains its source tiles.
- **Implementation.** `port_popup_glyphs` in
  `tools/extract_battle_animation_assets.py` and `battle_popups` in
  `src/render/render.c`. Storage and OBJ residency are documented in
  [battle-animation.md](battle-animation.md).

### DIV-008: Bounded native battle scheduling

- **Original.** Sheet decoding, assembly copies, queued VRAM transfers and
  interrupt work consume source CPU time. An animation can miss an interpreter
  visit or begin on a later refresh even with the same programmed waits.
- **Port.** Native scheduling uses inexpensive preparation budgets and updates
  rather than reproducing every incidental source hardware stall. Small
  differences in elapsed animation duration are acceptable at a reasonable
  GBA frame cost. The original programmed waits, movement rules, AI choices,
  event ordering and staging remain accuracy obligations.
- **Verification.** Retain raw SNES timing comparisons as diagnostics. Check
  encounter identities, action sequences, phase transitions and staging
  separately; check script faults, sprite priority/clipping, tech effects
  and frame-budget compliance. A strict refresh mismatch alone is not a
  gameplay failure. Full encounter coverage is still an independent obligation.
- **Evidence.** [Source-clock measurements](boss-source-clock.md) distinguish
  instruction work from scanline stalls. [Practical boss staging](boss-practical-parity.md)
  records native fixes and their actual timing/performance measurements.

### DIV-009: Staff-credit font, spacing and spelling

- **Original.** The five interstitial staff pages (FF01/61) place names in
  8-pixel cells and roles as sprites every 5 pixels. A, M and V are 5 pixels
  wide in the role letters and touch the next letter; the narrow I leaves
  wider gaps in the names; stacked names have one blank line between them.
  Page 1 spells a role `DIRECTER`. The endings set staff text three more ways:
  large sprite letters, a rolling list in 8-pixel cells (FF2A, FF2D, FF2E and
  FF2F) and the field captions' 8-pixel cells (opcodes 29 to 32).
- **Port.** Names use the port's 5x7 caption letters and roles its window font,
  set by their ink: 1 blank column between letters, 5 between the words of a
  name and 4 between the words of a role. Stacked names are 10 lines apart.
  The role reads `DIRECTOR`, the spelling the DS staff roll uses. A heading that ends in
  `GRAPHIC`, such as `FIELD GRAPHIC`, reads `GRAPHICS` in the intro and every ending;
  `GRAPHIC DIRECTOR` stays. The endings'
  text uses the caption letters throughout, with the same gaps. Letters over the
  endings' pictures also get a dark shadow; "THE END" in the field captions is part of that text.
- **Boundaries.** Names, the letters' face colour, each line's starting column,
  page order and the 105-visit timing are unchanged. The endings keep their
  lines' rows, scrolling, fades and timing, and the pictured `The End` cards.
  FF2A shows its world view lower as the balloons rise, so the passengers stay in the
  picture, and its staff pages stand 88 pixels to the right there, beside the balloons.
- **Code and evidence.** `tools/extract_credits_assets.py`,
  `tools/checks/test_credits_assets.py` and [staff-credits.md](staff-credits.md);
  `src/sequence/ending_text.c`, `src/sequence/ending_roll.c`, `field_caption_compose` and
  `tools/checks/test_field_caption_rom.py`.

### DIV-010: Theater movies outside the story

- **Original.** The SNES game has no movies. The DS game plays ten during its
  boot, story and endings, and lists the seen ones in its Theater.
- **Port.** The ten movies play only from title Extras. No boot step, scene or
  ending starts one. A story movie appears in the list once the file's story
  counter has passed the scene it illustrates, and nothing announces it.
- **Boundaries.** Story scenes, endings and their timing are unchanged. The
  saved story counter is only read.
- **Code and evidence.** `src/movie/theater.c`, `src/menu/extras_discovery.c`,
  `tools/checks/theater_test.py` and [extras-runtime.md](extras-runtime.md#theater).

### DIV-011: Running past an ambush row

- **Original.** In 30 fight rooms one object publishes the lead's tile with
  opcode 22 and another object compares it with a single row or column
  (`12 07 27 00` at `0595` in the Cursed Woods). Both are polling loops that
  drift against each other, and a running lead stays on a tile for eight
  frames. The published value can last three frames while the comparison runs
  every four, so the lead can run past the row and the ambush never starts.
  Walking back over the row then starts it.
- **Port.** In those rooms the published tile follows the lead every frame, for
  up to 16 frames after its last publication. The comparison then has the full
  eight frames.
- **Boundaries.** Only rooms whose scripts do nothing with the locals but
  compare them are included. The Magus fight is not. A paused publisher still
  stops the trigger. Trigger rows, enemies, paths and fights are unchanged. A
  trigger may start a few frames earlier than on the SNES.
- **Code and evidence.** `lead_tile_refresh` in `src/event/event_vm.c`;
  `tools/checks/lead_tile_triggers.py` derives the rooms (92 comparisons) and
  `tools/checks/test_lead_tile_triggers.py` checks the list. Running north from the
  Cursed Woods entrance in 24 input phases, the SNES and the earlier port each
  released the snakes in 23.

### DIV-012: Bystanders keep moving during a fight

- **Original.** The field's animation timers (`$1601`) stop while a fight runs. An actor
  that is in the room but not in the fight holds one pose until it ends.
- **Port.** Such an actor keeps its standing or looping animation. Schala does so in the
  Dream Devourer's fight.
- **Boundaries.** Only visible, living, still actors that are no combatant are included.
  They do not walk, turn or run their scripts. Start's pause holds them. The Magus stage
  shows no bystanders and skips the step.
- **Code and evidence.** `battle_bystanders_tick` in `src/world/world.c`. Six recorded SNES
  fights show the original's held poses.

### DIV-013: 1999 A.D. can be visited

- **Original.** The overworld of 1999 A.D. (scene 503) is unfinished and only
  seen during the Day of Lavos. Choosing 1999 A.D. on the time gauge always
  leads to Lavos.
- **Port.** The map is completed to the DS release's overview of the era, with
  fifteen places to enter, their people and original dialogue. The small domes have
  interiors of their own, composed of the large domes' walls and floor and the furniture of
  other rooms. No building has a window, and every display is on. Select on the
  gauge's 1999 A.D. mark visits it. Most of the people wear clothes of the late
  1990s and have portraits to match; in other eras they look as they did. The Prehistoric
  Frog is a Tree Frog there, and six chests hold items of their own. Two of
  the places offer a rest, staged like Guardia Castle's. Ground that the ROM's
  table leaves open inside mountains and forests is walled. The enemies met there have a
  strength and rewards of their own, a little below Mount Woe's, and the shops follow
  the story; both suit the first visit, with the Epoch.
- **Boundaries.** A on the same mark starts the Day of Lavos as before. No
  story flag, original chest or ending depends on the visit. The blocks the ROM
  finished keep their picture.
- **Code and evidence.** `data/world-1999.json`, `data/rooms-1999.json`,
  `data/dome-interiors.json`, `tools/world_1999.py`, `tools/visit_rooms.py`,
  `tools/visit_maps.py`, `src/field/visit_rooms.h`,
  `tools/checks/test_world_1999.py` and [world-1999.md](world-1999.md).

### DIV-014: Save points flash

- **Original.** Stepping onto a save point plays sound `$0B`. The screen does
  not change.
- **Port.** The same step also adds white to the whole screen, 12 of 31 levels
  at first and one level less each frame, so it is gone after 12 frames.
- **Boundaries.** The flash starts where a script plays the sound and at once
  marks the party as standing on the point (`E8 0B`, `65 87 CF`). All 40 save
  point scripts in the ROM do this. Other uses of the sound do not flash, and
  the source's own fade registers are not touched.
- **Code and evidence.** `save_point_cue` and `save_flash` in
  `src/event/event_vm.c`, `palette_flash` in `src/render/render.c`, and
  `test_save_point_flash` in `tests/test_events.c`.

## Not addressed

- **Garbled item names in drop messages** ("WoIflobe sword"). No mechanism or
  reproduction is known; the item awarded is correct.
- **Dungeon skips by precise movement** (Geno Dome conveyors, birds and
  bats). These follow the original collision and are not tracked as defects.
- **Text-close and music softlocks** (Dragon Tank). No specific reproduction;
  open a ledger entry with inputs when one is found. The reports that name a
  cause are checked in [the softlock audit](bug-ledger.md#softlock-audit).
- **Steam release controller and prompt issues.** Not applicable to the GBA.

### DIV-015: Full words and sentence case in item, tech and battle text

- **Original.** The SNES's fixed-width text shortens words in the item and tech
  descriptions (`CC:2EB1`, `CC:3A09`) and the battle messages (`CC:CBC9`):
  `Mg Defense +5`, `Ups ally's phys. def.`, `Attack enemy w/ X-Strike`,
  `Def pwr up when attacked.`
- **Port.** Those words are written out: Magic Defense, physical defense, with,
  Defense power. HP, MP and names such as Max Shock stay. A line whose full
  form would not fit its window on one line keeps the original wording; at
  present every line fits. The item, equipment and shop pages show the same
  descriptions.
- **Capitals.** The SNES and the DS bonus fights capitalise some ordinary words
  inside a sentence (`Magic defense ON`, `decreases Defense power`, `DALTON:`,
  `Lowers Defense and begins storing power.`) and leave some technique names in
  lowercase (`Barrier change`). In the battle window only the names of
  techniques, items and characters, status names, and the start of a sentence
  are capitalised. The DS message table (`mon_tec`) decides which phrases are
  names. The corrected lines are stored in the cartridge, so nothing is
  converted while a message is shown.
- **Speech.** The SNES writes who speaks into some lines (`DALTON:...`) and
  leaves the others bare. A line spoken in battle always shows as
  `Golem Overlord: "Chew on this!"`. The `spoken` map in
  `data/battle-text-words.json` lists those lines; `battle_message_text()` in
  `src/battle/battle.c` puts the name of the enemy that holds the message before them.
- **Code.** `data/battle-text-words.json` lists the words, and the corrected
  lines under `letter_case`;
  `tools/battle_text.py` applies them in `extract_battle_assets.py` and
  `extract_shop_assets.py`, and to the DS lines in `dream_content.py`. A message window wider than 192 pixels starts at
  the left edge of the HUD canvas (`hud_message_left`,
  `src/render/render_battle_hud.inc`), so it can use the screen's full width.
  Description rows are 40 bytes (`CT_BATTLE_DESCRIPTION_BYTES`), up from 36:
  1,440 bytes of cartridge.
- **Test.** `tools/checks/test_battle_text.py`, `tools/checks/test_shop_assets.py`.

### DIV-016: A shorter Lost Sanctum

- **Original.** The SNES has no Lost Sanctum. In the DS release its errands
  climb the same mountain about ten times, ordinary fights return on every
  visit, the bridge takes three deliveries in turn and then five meals, and
  four of the bosses answer most blows with a counter.
- **Port.** Won fights stay won outside the two woods, the Gate rooms join both
  ages, Nus carry the party up and down Mount Emerald, the materials can be
  brought together, one meal finishes the bridge, five empty tower rooms are
  bypassed, and the bosses answer fewer blows. Places, bosses, gear and story
  scenes are kept. [lost-sanctum.md](lost-sanctum.md) lists every change.
- **Code.** `tools/sanctum_quests.py`, `data/lost-sanctum.json`,
  `src/bonus/sanctum.c`.
- **Test.** `tools/checks/test_sanctum_quests.py`, `tests/test_sanctum.c`.

### DIV-017: Cheers and shorter waits in the Arena of the Ages

- **Original.** The SNES has no Arena. In the DS release the player readies
  items and otherwise watches, a training trip takes ten minutes, its result is
  not shown, and every prize is a random roll.
- **Port.** Three timed cheers in each match, gauges that fill in seven tenths
  of the time, trips of three minutes that won battles shorten, a page for the
  forecast and the result of training, a view of the rival before a match, a
  message when a monster is blinded, confused or slowed, a heart over a monster
  after a good cheer, and a fixed prize for the
  first win of each tier. The Pit Boss names the Link Cable and the Wireless
  Adapter where the DS text names DS Wireless Communications.
  [arena-of-the-ages.md](arena-of-the-ages.md) has the rules, the reasons and
  the measured balance.
- **Boundaries.** Damage, criticals, obedience, ailments, rival selection, fees,
  wagers and later prizes stay those of the DS game. Cartridges with the older
  rules are refused before a link match.
- **Code.** `src/bonus/arena.c`, `src/bonus/arena_match.c`, `src/bonus/arena_wireless.c`, the
  Arena pages in `src/render/render_arena.inc`, and the lesson in
  `tools/dream_text.py`.
- **Test.** `tests/test_arena.c`, `tests/test_save.c`.

### DIV-018: Items the original never gives out

- **Original.** The Dark Saber, Pico Magnum, Graedus, Relic and Seraph Song are
  in the item data, but nothing in the game gives them out.
- **Port.** Two are sold in shops, two are dropped by bosses whose drop
  slot is empty, and the Pico Magnum lies in a museum case in 1999 A.D. that only
  Lucca can unlock. The Relic's empty record becomes Magic Defense +15, and the
  Pico Magnum's attack and critical rate rise from 20 and 20% to 85 and 40%, to suit the
  earliest visit. The Dark Saber's hit is a purple slash instead of a thin line. The
  Graedus does no damage to a boss; the original halves the HP of some.
  [restored-items.md](restored-items.md) lists every source.
- **Code.** `data/restored-items.json`, `tools/restored_items.py`,
  `enemy_drop()` in `src/battle/battle.c`, `halve_hp()` in `src/battle/battle_math.c`.
- **Test.** `tools/checks/test_restored_items.py`, `tests/test_battle_math.c`.

### DIV-019: The Wondershot's fifth and sixth digits

- **Original.** The Wondershot scales its damage by the last digit of the play
  clock's seconds. For 5 and 6 the original adds half of a work word that an
  earlier calculation left behind, so the result depends on unrelated state.
- **Port.** Digits 5 and 6 add half of the damage itself: 1.5 times.
- **Code.** `clock_damage()` in `src/battle/battle_math.c`.
- **Test.** `test_weapon_effects` in `tests/test_battle_math.c`.

### DIV-020: The bonus rooms have colours of their own

- **Original.** The SNES has none of these rooms. The DS release builds the
  Lost Sanctum and the Dimensional Vortex from SNES tile sets, mostly with the
  colours of the rooms they came from.
- **Port.** The Vortex's ice, volcano, laboratory, forest and waterfall, and the
  Sanctum's prehistoric mountain and village, fortress and tower have new
  palettes. Other Vortex rooms built from the same tile sets share them, and nine more
  have looks of their own. The ice rooms' aurora shimmers in the field and in battle. The
  gold trees by the waterfalls have a few orange leaves. Maps, collision and scripts are
  unchanged.
  [room-recolours.md](room-recolours.md) lists the rooms.
- **Code.** `data/room-recolours.json`, `tools/room_recolour.py`.
- **Test.** `tools/checks/test_room_recolour.py`.

### DIV-021: Shorter ways into the Dimensional Vortexes

- **Original.** The SNES has no Vortexes. In the DS release each entry crosses
  about five earlier rooms, chosen by one of eight rolls, before a refuge with a
  save point. Leaving repeats the crossing, some rolls hide the route's own new
  rooms and their chests, and beaten groups return when a room is entered again.
- **Port.** Every roll crosses three rooms and always shows the new ones. A
  refuge once reached can be entered directly. Fights won in the cliffs and the
  volcano stay won until the Vortex is next entered. The Alabaster Shade lowers
  its guard before its stronger turn, and Gaspar speaks of the open rifts.
  [dimensional-vortex.md](dimensional-vortex.md) gives the reasons.
- **Code.** `tools/vortex_rooms.py`, `data/dimensional-vortex.json`,
  `src/bonus/sanctum.c`, `src/bonus/dream_progress.c`.
- **Test.** `tools/checks/test_vortex_rooms.py`, `tests/test_sanctum.c`,
  `tests/test_dream.c`.

### DIV-022: One-line item descriptions

- **Original.** The SNES shows only an item's effect, and nothing for items
  without one. The DS release has a description and a separate effect text.
- **Port.** Items, Equipment and the shops show one line that joins the two.
  Items without an effect keep the DS description. [shop-ui.md](shop-ui.md)
  gives the rules.
- **Code.** `data/item-lines.json`, `item_line()` in `tools/item_details.py`.
- **Test.** `tools/checks/test_shop_assets.py`.

### DIV-023: Shop lists filtered by item type

- **Original.** The SNES shop lists its whole stock at once.
- **Port.** The shops open on the whole stock too. L and R narrow it to one item
  type, as the DS shop lists it, and the quantity limits are the DS shop's. Stock, prices and sale rounding stay those of
  the SNES.
- **Code.** `shop_item_type()` in `src/menu/shop.c`, `world_shop_tick()` in
  `src/world/world.c`, `event_shop_limit()` in `src/event/event_items.inc`.
- **Test.** `tests/test_shop.c`, `tools/checks/shop_route_test.py`.

### DIV-024: Extras guides follow the port

- **Original.** The SNES has no Extras. The DS guides list items its Lost
  Sanctum gives, and its Treasure Atlas shows every room, empty or not.
- **Port.** The Item Encyclopedia and the Treasure Atlas show where the port
  gives an item, and leave out the foods it replaces and the DS placeholder
  names. The Atlas lists only rooms that hold a treasure. The Bestiary, the Item
  Encyclopedia and the Atlas include 1999 A.D. Enemies stand in
  their battle idle loop, on the floor of the Arena of the Ages. The Dojo names
  a tech's users above its list. [extras-viewers.md](extras-viewers.md) gives the
  rules.
- **Code.** `data/item-guide.json`, `item_guide()` in
  `tools/extras_viewer_assets.py`, `port_point()` in `tools/nds_extra_views.py`,
  `src/render/render_extras.inc`.
- **Test.** `tools/checks/test_nds_extras_viewers.py`, `tools/checks/test_nds_extra_views.py`,
  `tests/test_extras.c`.

### DIV-025: A triangle marks the menus' entries

- **Original.** A pointing hand marks the entry in every menu.
- **Port.** The battle menus' small white triangle marks it in the shops, the
  field menu, the file, settings, Arena and Extras pages. It needs no gutter
  beside the text and costs far less to draw on a bitmap page. A chosen
  start-screen tab is lit instead. The Battle Mode question and the naming
  screen keep the hand.
- **Code.** `art_marker()` in `src/render/render_menu_art.inc`.
- **Test.** `tools/checks/shop_route_test.py`, `tools/checks/field_menu_route_test.py`,
  `tools/checks/extras_menu_test.py`.

### DIV-026: Damage numbers stay on the picture

- **Original.** A number rises 31 lines from its target's point. The SNES's 224
  lines show it over every enemy that stands at the top of an arena.
- **Port.** The 160-line picture would cut it off, as over Vynega in the trio.
  The highest point of the arc stays two pixels below the top of the picture,
  the panels or the message box, whichever is lowest there, and the digits stay
  between the side edges. Values, timing and the shape of the arc are unchanged.
- **Code.** `battle_popup_fit()` in `src/render/render_battle_sprites.inc`.

### DIV-027: A held direction scrolls a list

- **Original.** The SNES menus repeat a held direction at their own rates; the
  Extras are not in the SNES game.
- **Port.** Every list that can be longer than its page repeats at one rate, ten
  rows a second. [field-menus.md](field-menus.md#held-directions) lists them.
- **Code.** `held_scroll()` in `src/menu/held_scroll.c`.
- **Test.** `tests/test_field_menu.c`.

### DIV-028: Every room has a place name

- **Original.** Only rooms with an entrance label or a save-menu name have one.
- **Port.** The field menu and the Select map name the place of every room that
  can be entered (`PLACE_SCENES`). Scenes that only stage events show `???`. A
  room's own name is left out where place and room do not fit the menu's two
  lines of thirteen letters.
- **Code.** `tools/opening_content.py`.
- **Test.** `tools/checks/test_early_content.py`.

### DIV-029: A scroll bar beside the shop's shelf

- **Original.** The SNES shop shows no mark for a shelf longer than its page.
- **Port.** The scroll bar of the field menu's lists stands right of the prices
  when a shelf has more than eight rows. It is redrawn only when the page turns.
- **Code.** `shop_shelf_bar()` in `src/render/render_menu_art.inc`, `scroll_bar()` in
  `src/render/render_field_menu.inc`.

### DIV-030: Frog's sideways hurt poses are finished

- **Original.** Poses 6A and 6B end flat on eight rows, because their outline
  falls outside the 16-pixel unit.
- **Port.** The extractor adds the missing outline column. It shows in every
  fight. No other pose of a party member is changed.
- **Code.** `close_cut_outline()` in `tools/extract_opening_assets.py`.

### DIV-031: Portraits in the dialogue window

- **Original.** The SNES dialogue window has no faces.
- **Port.** The window shows who speaks and is as wide as the screen. Settings turns
  this off. The words and the typing rate are the same; the wider lines give a few
  long messages fewer pages.
  [dialogue-portraits.md](dialogue-portraits.md) has the rules.
- **Code.** `dialogue_portrait()` in `src/event/dialogue_portrait.c`,
  `src/render/render_window.inc`.
- **Test.** `tests/test_dialogue_portrait.c`.

### DIV-032: New colours for the menu portraits

- **Original.** The seven 48x48 portraits use the menu's own colours, in which
  Lucca's hair and helmet are both brown and Magus wears red.
- **Port.** They have the characters' colours, up to 32 to a portrait. The
  drawings are the ROM's. The solid backdrops are gone, so the window shows behind
  the characters.
- **Code.** `tools/portrait_colours.py`, `data/portrait-colours.json`.
- **Test.** `tools/checks/test_portrait_colours.py`.

### DIV-033: The Epoch has a portrait on its naming screen

- **Original.** The menu has seven portraits. The eighth entry of its table
  (`FF:CE70`, `FF:CE78`) names Crono's picture again with other colours.
- **Port.** The Epoch's naming screen shows the DS menu's picture of it
  (`face_07`) in its DS colours. The orange backdrop is gone, as in the other
  portraits, and the ship is centred.
- **Code.** `epoch_portrait()` in `tools/portrait_colours.py`, `naming_native()` in
  `src/render/render_menu_art.inc`.
- **Test.** `tools/checks/test_portrait_colours.py`,
  `tools/checks/test_naming_assets.py`.

### DIV-034: Each Tubster gives its Power Tab once

- **Original.** Four Tubsters (Blubber Hulks, enemy 200) stand in the Black Omen: one in
  location 316, one in 319 and a pair in 324. Charm takes a Power Tab from each. The
  fights in 316 and 319 leave no record, so they return on every visit, and the
  pair's flag (`$7F0161` bit 7) is set only by a victory, so running away brings it back.
  Charming, leaving and returning gives Power Tabs without end.
- **Port.** The save remembers each Tubster's Power Tab in native byte `system[0x2E50]`
  bits 1 to 4, at the moment Charm takes it. The fights return as before, but Charm
  finds only the ordinary drop, and then nothing. New Game+ does not carry the byte.
- **Code.** `source_divergence_charm_spent()` and `source_divergence_charm_taken()` in
  `src/core/source_divergence.c`, called from `begin` in `src/battle/battle.c` and the
  Charm result in `src/battle/battle_actions.inc`.
- **Test.** `tests/test_events.c`, "The Black Omen's Tubsters".

### DIV-035: Room lights and fogs stay on in fights

- **Original.** A fight gives BG3 to its windows' text and to the effects. The light
  or fog that a room keeps on BG3 goes out until the fight ends.
- **Port.** The room keeps the light where layers and blend settings permit it.
  A windowed tint can leave the light visible outside its mask. When a picture and
  tint need both planes, a spare palette row approximates the river in Heckran
  Cave rooms 48 and 49. Incompatible blends can still interrupt lights and fog.
  See [Room lights beside an effect](color-tint.md#room-lights-beside-an-effect).
- **Code.** `src/render/render_effect_lights.inc`, `fx_loan_pick_beside_lights()` in
  `src/render/render_effect_objects.inc`.
- **Test.** `tools/checks/test_battle_layer_preservation.py`.

### DIV-037: The false Mayoné says "..." before the fight

- **Original.** In Magus's castle (location 173) the party first meets a Juggler,
  whom the battle calls "Mayoné?". Frog asks whether he is the magician, and the fight starts
  without an answer.
- **Port.** The Juggler answers "...", with his own portrait. The line stays at least
  37 frames, 30 of them a pause after the dots, and the fight starts once it is closed;
  everything after it is unchanged.
- **Code.** `source_divergence_battle_speaker()` in `src/core/source_divergence.c`, used by
  `battle_line_read()` in `src/event/event_text.inc`; the row for scene 173 in
  `data/dialogue-portraits.json`.
- **Test.** `tests/test_events.c`, "The Juggler who poses as Mayone".

### DIV-038: Crono's jump back from the prison guard

- **Original.** In the hall before the storeroom (location 72) object 1 watches for the
  lead on column `$10` and calls object 7's function 5: Crono starts, jumps back two tiles
  and stops. The script never takes the player's control. For about 20 frames he strikes
  the startled pose while still walking, then jumps from wherever he has got to, and a held
  direction walks him out of the landing. A dash carries him into the guard's sight first.
- **Port.** The player's control is held from the start (`0297`) until the pause after the
  landing is over (`02B7`). The trigger, the poses, the jump and the guard are unchanged.
- **Code.** `source_divergence_startled()` in `src/core/source_divergence.c`, called by
  opcodes 0A and 65 in `src/event/event_opcodes.inc`.
- **Test.** `tests/test_events.c`, "Crono jumps back from the prison's guard".

### DIV-039: The doorways of the storeroom bridge

- **Original.** The bridge from the first tower to the storeroom hall (location 72's exits
  `(19,2B)` and `(0B,07)`) can catch a lead who hugs the lower edge of either doorway: he
  stops on tile `(19,2C)` or `(0C,09)`, beside the exit, until another direction is pressed.
  Exit `(19,2B)` is one tile tall, and the same doorway in the other tower is two.
- **Port.** Those two tiles lead out as the exit beside them does. The exit records are
  unchanged, so the Select map is too.
- **Code.** `source_divergence_exit_tile()` in `src/core/source_divergence.c`, used by
  `check_exit()` in `src/world/world_movement.inc`.
- **Test.** `tests/test_events.c`, "The lower edge of the storeroom bridge's doorways".

### DIV-040: Opening a menu and answering a message make a sound

- **Original.** Opening and closing the menu or the map is silent, and so are moving
  between a message's answers and giving one.
- **Port.** Each of them plays the marker's sound, `$18 $00`, as every other menu press does.
- **Code.** `field_press_heard()` in `src/menu/field_menu.c`, `world_map_page_tick()` in
  `src/world/world_pages.inc`, and the field's Start, Select and `event_tick_heard()` in
  `src/world/world.c`.
- **Test.** `tests/test_field_menu.c`, the sound of closing the menu.

### DIV-041: Fire Whirl's circle over a boss on the arena

- **Original.** The red circle colours the floor only and passes behind a body drawn on
  the arena, such as the Guardian's.
- **Port.** The circle is drawn over the body as well. The body's own hit flash is the
  original's ([color-tint.md](color-tint.md#hit-flashes)).
- **Code.** The tint's layer in `fx_window_registers_body()`,
  `src/render/render_effect_windows.inc`.

### DIV-042: An enemy's eyes before its words in a fight

- **Original.** A line spoken in a fight stands alone, without the speaker's name.
- **Port.** With Portraits on, the speaker's eyes come before the words; off, its name does.
  [dialogue-portraits.md](dialogue-portraits.md#lines-in-a-fight) has the rules.
- **Code.** `battle_spoken_words()` in `src/battle/battle.c` and `hud_spoken_line()` in
  `src/render/render_battle_hud.inc`.
- **Test.** `tests/test_battle.c`, `test_spoken_words`; `tests/test_dialogue_portrait.c`.

### DIV-043: A gift's jingle plays as its notice appears

- **Original.** Mother's 200 G allowance shows its notice first and plays the item jingle
  once it is closed (script 323, body `042D`: `BB 0D`, `CD C8 00`, `E8 B0`). So do the 300 G
  of scene 14 (script 327, `0068`) and a Mid-Ether of scenes 223 and 225 (script 345 `067C`,
  script 346 `0302`).
- **Port.** The jingle plays on the frame the notice appears. The script then passes over its
  own `E8 B0`, so it is heard once. The gift itself is still given when the notice closes.
- **Boundaries.** A gift whose script stages a gesture or a step between the notice and the
  jingle, such as Fritz's Mid-Ethers (script 330, `00E2`), keeps its order.
- **Code.** `event_notice_sound()` in `src/event/event_text.inc`, called from
  `world_notice_timeout()` in `src/world/world_pages.inc`.
- **Test.** `tests/test_events.c`, Mother's allowance.

### DIV-044: Reserve members do not cast from the menu

- **Original.** The Techs page lists the reserves too, and a press on a healing tech
  (`C2:B3E6`-`C2:B435`) tests only the tech and the MP, so a member who is not in the
  party can heal it.
- **Port.** The caster must be one of the three active members. A reserve's techs can still
  be read; choosing a healing one says why it cannot be used.
- **Code.** `field_menu_active()` and `field_menu_use_tech()` in `src/menu/field_menu.c`.
- **Test.** `tests/test_field_menu.c`, Slurp from the reserve.

### DIV-045: The sewer song's water is softer and without its ticks

- **Original.** Under song `$2F` two tracks hold a wind sample whose loop has loud ticks. They
  are heard alone for the first seconds, as a crackle.
- **Port.** The ticks are evened out, the two tracks play at 65 % of their volume, and they
  enter at two thirds of it. The melody is unchanged.
- **Code.** `data/music-song-changes.json`, `steady_loop()` and `changed_volumes()` in
  `tools/extract_music.py`; [audio.md](audio.md#changes-to-single-songs).
- **Test.** `tools/checks/test_song_changes.py`.

### DIV-046: Endings offer their completion data and lead to the title

- **Original.** Every ending holds its last picture until the power is turned off. The DS game
  asks to save completion data, into any file, and returns to the title.
- **Port.** A button at the last picture opens "Save completion data?". It adds the Ending Log
  and the other Extras to the chosen file, whose story does not change. B leads to the title.
  In the Dream Project, Save in the menu offers the same.
- **Code.** `src/event/ending_stop.c`, `completion_page_open()` in `src/core/main.c`;
  [automatic-ending-discovery.md](automatic-ending-discovery.md#completion-data).
- **Test.** `tools/checks/completion_data_test.py`, `tests/test_start_menu.c`.

### DIV-047: The menus name no elements before Spekkio does

- **Original.** The status screen shows a character's element from the start (`C2:A273`).
- **Port.** The element badges of the menu's main page, Equipment, Techs and Status appear
  with Spekkio's first lesson, which is where the party learns of elements. They then show
  for everyone, those who join later included. New Game Plus keeps the lesson and the badges.
- **Code.** `field_badge()` in `src/render/render_field_menu.inc`, on `STORY_MAGIC_TAUGHT`
  (`$7F01E0`).
- **Test.** `tools/checks/field_menu_route_test.py`.

### DIV-048: Messages take three lines, and answers can stand two to a line

- **Original.** The message window has four lines, and each answer to a question takes one
  (`C0:1FCD`). A list of answers that is a message of its own waits for A after the question.
- **Port.** The window has three lines of taller letters. A page that overflows goes on after
  a whole sentence or clause where it can. Answers stand two to a line where they would not
  fit one to a line, or in a small window of their own. The Arena of the Ages puts
  Yes/No pairs on one line and longer lists in the small window; answers that follow their
  question as a message appear under it without a press.
- **Code.** `src/render/render_window.inc`, `src/render/render_choice_window.inc`,
  `tools/dialogue_layout.py`; [ds-story-dialogue.md](ds-story-dialogue.md).
- **Test.** `tests/test_events.c`, `tools/checks/dialogue_wrap_test.py`,
  `tools/checks/dialogue_video_test.py`.

### DIV-049: Reward fanfares return to the saved BGM when they end

- **Original.** The kitchen delivery in scene 120, script 240 (`05AE..05C2`), saves the
  castle BGM with `EC 14 3D`, plays one fanfare for both gifts, and restores song `0C`
  only after the gift messages and the chef's gesture. Reading the capsule popup after
  the fanfare ends can therefore leave silence.
- **Port.** A field fanfare started with save-song command `14` or `15` becomes resumable
  when a reward banner appears. When its music voices finish, the saved BGM resumes even
  if another reward banner or the dialogue between gifts remains open. The event's later
  request for the same BGM continues it without restarting it.
- **Boundaries.** Explicit song starts, stops, fades to silence and scene entries cancel
  the handoff. A notice immediately followed by `ED`/`EE` keeps its source sound wait;
  restarting a looping BGM there would prevent the event from continuing. The saved
  song, fanfare, reward items, text and source event instructions are unchanged.
- **Code.** `audio_request()` in `src/world/world.c` and `world_reward_music()` in
  `src/world/world_pages.inc`. The three tracking bytes occupy existing `WorldState`
  padding; its size remains 90,064 bytes.
- **Tests.** `tools/checks/test_reward_music.py` executes the command handoff and the
  sound-wait boundary on ARM. [Presentation regressions](presentation-regressions.md)
  records the related camera, dialogue and audio output checks.

### DIV-050: Select shows scenery sprites alongside the live world maps

- **Original.** C2:63DF-653C samples the live BG1/BG2 maps. World scenery drawn
  with OBJ pieces, including Fiendlord's Keep, is outside that tile-map picture.
- **Port.** The Select picture also samples live world-space scenery pieces at
  the same 5/32 scale. It includes their source flips and palette rows 0-3, while
  retaining the separate blinking party marker and omitting moving wildlife.
- **Code.** `world_map_scenery()` in `src/render/render_menu_art.inc`.
- **Verification.** A scene-497 fixture shows the Keep both on the field and on
  Select. The source palette words occupy bitmap indices 128-191, below the
  title's colours. No new source data, per-scene copy or RAM buffer is stored.

### DIV-051: The forms of Lavos's shell follow each other without a walk

- **Original.** After each form's memory the party returns to scene 467 at (7, 12) with
  control. Object `0A` of script 286 waits at `0C07` until the party touches the form or
  presses A at it (`0CCB`); then it places the party and starts the fight.
- **Port.** Two seconds after control returns, that same wait ends by itself. Start still
  opens the menu in the pause, and the pause begins again once the menu has closed. Walking
  up to the form starts the fight at once, as before.
- **Boundaries.** The scripts, forms, rewards and order are unchanged. The walk into the
  opened shell after its last form stays the player's.
- **Code.** `src/event/lavos_resume.c`.
- **Test.** `tools/checks/lavos_shell_stage_test.py`.

### DIV-052: An enemy held by a wall strikes from where it stands

- **Original.** `C1:379A` turns a walk that a wall stops aside and tries again without
  end. With its top dead, Zombor's legs on Zenan Bridge choose the member with the most
  HP (`01 01 37 01`) and walk up to that member. If it is the member in the first seat,
  the rail lies between them: the legs slide along it and their turn never comes. In two
  runs of the original they had not arrived after 3,000 frames.
- **Port.** An enemy whose gauge is full and whose walk to a target has been held by a
  wall for 240 frames counts as arrived. It strikes from where it stands.
- **Boundaries.** The choice of target, the walk, the attack and its damage are
  unchanged. A wall that the walk gets around in time changes nothing.
- **Code.** `wall_wait_tick()` in `src/battle/battle_enemies.inc`.
- **Test.** `test_walled_enemy_strikes` in `tests/test_battle.c`. In random play of the
  fight with the top beaten first, 11 of 158 trials stalled before the change and none
  of 90 after it.

### DIV-053: The battle view uncovers an enemy under the panel

- **Original.** The SNES view is 224 rows high. An enemy near the top of the arena, like the
  Jugglers over the stairs of scene 176, stays visible below the battle window.
- **Port.** The panel covers 26 rows of a 160-row view. When an enemy has had fewer than 16
  rows in sight for 30 frames, the view moves toward the panel's side to show up to 32 rows
  of it, and may pass the SNES view by the height of the panel. It stays there until the
  formation moves it.
- **Boundaries.** An enemy that only crosses the panel moves nothing, and nothing moves
  during an action. The arena, positions and ranges are unchanged, and no unit is pushed
  out of sight for another.
- **Code.** `battle_uncovered_view()` in `src/world/world_battle_view.inc`.
- **Test.** `tools/checks/test_battle_pose_camera.py`. In scene 176 a Juggler that had been
  hidden for the whole fight shows 16 to 20 rows after about a second.
