# Extras and Music Box

Extras appears on the title file menu after the first saved game. Select Extras,
then an occupied file. The Art Gallery is omitted by design; the other
seven sections keep the DS order, with the Theater first.
Bestiary also has an entry on the field main menu. Music Box, Item Encyclopedia
and Ending Log are title Extras entries; Settings does not expose shortcuts.

Music Box has the 69 USA DS titles. A plays the selected discovered track,
A again stops it, L/R changes pages, and B returns and restores the previous
music. Undiscovered titles display `???` and cannot play. The 65 original
tracks use the existing native GBA sequencer. The four DS-only tracks use
a native Nitro sequence player with the original SSEQ programs, instrument
banks and waveforms from the DS cartridge. Their 41 unique samples use the
same 47-tap Blackman filtering, periodic-loop treatment, 8-bit conversion
and mip selection as the existing audio pipeline, feeding the same stereo
DirectSound output. No song recordings or DS emulator are shipped.

The DS music flags occupy nine bytes at state `0x248C`. Getter `0x0202DDD4`
tests a track bit; setter `0x0202DD1C` maps a played BGM ID through the 69-word
table at ARM9 `0x558D4`. Ending presentation calls `0x0202DD00`, which fills
all nine bytes. This reconciles reports of heard-only tracks with guides
written after completing the game. Evidence is retained in
`build/re/nds/music-box-rea-evidence.json`.

The port stores its own nine-byte collection at system `0x2FF0`, inside the
existing saved span, separate from inventory and character data. Ordinary
play records heard native songs; Music Box previews do not. New Game retains
music heard at the title. Continue restores the file's flags, New Game Plus
carries them, and the verified completion event unlocks the catalog. Title
Extras reads only the selected saved flags, without entering its scene or
writing a save. Older files start with no recorded history until tracks play.

While the Bestiary is open, from the field menu or title Extras, it plays
Battle 2 (song 81, Music Box row 34). The first viewing discovers that track.
From the field menu the discovery is kept by the next ordinary save. From
title Extras it is written to the selected file at once, through the
collection-only journal transaction, and only when it is new.

Singing Mountain (song 82, row 48) is the song of six rooms of the
Dimensional Vortexes, 602 to 607, and is discovered by entering one. No scene
of the SNES game plays it.

The 83 original song numbers hold 65 of the tracks. The other 18 are not music:
number 0 is empty, and 17, 18, 25, 26, 32, 33, 34, 52, 53, 55, 58, 65, 67, 71,
74, 75 and 76 are sound beds such as wind, bells, birds and machinery. They have
no DS title and are left out. Numbers 17 and 74 of these are used by no scene.

Command `$14` saves the interrupted song, as a battle does, so closing the
Bestiary resumes the field song where it stopped and at its own fade level.
The driver holds one saved song. If a script already saved one, that song is
kept and the interrupted song starts over instead. The four DS-only songs
also start over, because the Nitro player has no saved state.
`tools/checks/extras_menu_test.py` and `tools/checks/field_menu_route_test.py` cover both
entries.

Bestiary, Item Encyclopedia and Ending Log have working discovery-gated
lists and tabbed details: 247 enemies with their idle animation, 264 items,
and 13 endings. See [the guide viewers](extras-viewers.md) for the layout,
the controls and where the texts come from.

The port-owned collection occupies `0x2F00..0x2F5D`. Encounter registration
uses native DS aliases, and item registration uses an explicit SNES-to-DS
identity map. Rewards, Charm, shops, script item grants, existing inventory
and available characters' equipment feed discovery. This span is saved and
carried into New Game Plus. The verified original Lavos completion handoff
identifies and registers the actual ending through the original scene82
dispatcher. A collection-only journal transaction preserves the selected
file's checkpoint, story and inventory. See
[automatic ending discovery](automatic-ending-discovery.md).

Dojo has116 discovery-gated tech descriptions, participant MP costs from the
SNES tables, and source-derived screenshots. Original learned-tech masks are
translated through their actual single/combo layouts; unrecruited character
templates never discover their prefilled techs. The list has the DS tabs for
single, dual and triple techs; see [the guide viewers](extras-viewers.md).

Treasure Atlas has nine discovery-gated regions and the 219 field maps that
hold a treasure, with markers and labels. The DS also shows 268 empty rooms,
because its overview is walked from room to room. The GBA browser uses era
lists in place of DS world-overview navigation. The DS graph determines which
maps belong in the guide; unreachable internal records are excluded. Region
unlocks require the exact DS boss/item collection milestones, not era visits.
New view flags occupy22 bytes at`0x2F60`; the complete port-owned256-byte
collection area is retained by completion and New Game Plus.
The ninth region, 1999 A.D., is the port's own. It opens once a Tree Frog is recorded
(bit 15 of the movies' two bytes, which the ten movies leave free). Its five rooms
reuse the Atlas pictures of the scenes whose maps they borrow (`VISIT_MAPS` in
`tools/nds_extra_views.py`).

Discovery is silent. Music, art, movies and every other Extras entry simply
appear in the menus; nothing announces them during play or in Extras.

## Theater

The Theater lists the ten DS movies in the DS order, with the DS captions
(`ex_illust.msg` rows 30-39, by movie number). A plays the selected movie; B or
START ends it early. Both ways lead back to the same row of the list. Movies play only here: no scene, boot step or ending
starts one. See [movie playback](movie-playback.md) for the player.

The DS discovers a movie when its story presents it. This port's story does not,
so a movie appears once the file's story counter (`$7F:0000`) has passed the
scene the movie illustrates:

| Row | Movie | Discovered |
| --- | --- | --- |
| Reflections | `op_ds` | always |
| Robo in Disrepair | `m1_ds` | story 60, Robo repaired |
| The Mighty Ayla | `m2_ds` | story 117, Ayla met |
| The Grandleon Unsheathed | `m3_ds` | story 135, the way to the Fiendlord's Keep opened |
| Before the Fiendlord | `m4_ds` | story 141, after the fight with Magus |
| Flight of the Dactyls | `m5_ds` | story 142, arrival at the Tyrano Lair |
| The Epoch's Maiden Flight | `m6_ds` | story 174, the Epoch flown |
| Prophecy Fulfilled | `m7_ds` | story 205, after the Ocean Palace |
| What Comes to Pass | `enosp1_ds` | the Beyond Time ending |
| Misfortune Falls | `enosp2_ds` | the Dream's Epilogue ending |

A file with any ending has every story movie, so New Game Plus files that have
returned to an early story value keep them. Saving stores the bits at `0x2F60`.
The rows and their movie numbers follow the tables in DS overlays 9 and 17.

The Art Gallery has no visible entry in this build. Its source
discovery metadata remains available for DS-compatible Atlas predicates.
The thirteenth ending guide remains present, but Dream's Epilogue cannot be
automatically awarded until its genuine bonus fight/ending handoff exists.

Online menu research and conflicting guide claims are recorded in
[DS Extras research](nds-extras-research.md). The native music predicates
above supersede the unresolved music conclusions in that initial report.

## A fully unlocked file

`python tools/checks/extras_save.py --file 2` replaces one file of the cartridge's save
(`build/Grandleon Advance (USA).sav`) with a New Game file whose collection
records are all filled in, so every Extras entry opens. The other two files are
kept, and the earlier save is copied to `*.before-extras.sav` first. Close the
emulator before running it. `tools/checks/extras_menu_test.py` and
`tools/checks/theater_test.py` use the same prepared file.
