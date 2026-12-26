# Nintendo DS Extras and Music Box: external cross-check

Compared with DS-specific guides and the extracted USA ROM text, this note separates external claims from behavior established by executable code. It does not establish Music Box unlock logic.

## Findings and confidence

| Question | Conclusion | Evidence and limits |
| --- | --- | --- |
| Where is Music Box? | Under the title-screen **Extras** menu. | Seferaga's DS guide places Extras at the title menu and includes Music Box. ROM `start.msg` row 51 explicitly announces title-screen Extras; `extra.msg` row 11 names Music Box. |
| Must the player finish the game to see Extras? | The best-supported external answer is **no: make one normal save**. | Devin Morgan explicitly gives the first-save condition. The ROM announcement agrees with a separate unlock event, but text alone does not establish its caller. Deathborn's contrary post-clear description should not override a traced condition. |
| Does title Extras select a save? | A DS player reports **Extras → choose save**, including a new playthrough. | Firsthand report in the Steam discussion, comment #134. The ROM has a file-selection prompt, but that shared text alone does not prove the Extras path. Verify with the title overlay before implementing this flow. |
| Are all tracks immediately playable, or only heard tracks? | **Unresolved from external sources.** | Deathborn says all tracks are available once Music Box opens after clearing the game, including unheard tracks. MostSeriousness says tracks unlock as heard. These are directly incompatible claims. |
| How many named Music Box tracks? | **69** in this USA ROM. | `bgm.msg` has 69 rows; Seferaga's Music Box list independently contains 69 entries. Use the ROM's titles and order. |
| Is the Bestiary available during play? | **Yes**, as well as through Extras. | Deathborn explicitly equates the Extras Bestiary with the one in the play menu. `menu.msg` rows 152 and 178 provide the field-menu Bestiary description. |
| Is Music Box an in-game Settings option? | No supporting DS source found. | The positive evidence places it under title Extras. Absence of a field-menu label is corroboration, not sufficient proof of all routing conditions. |

## Source details

- [Devin Morgan, DS FAQ/Walkthrough](https://gamefaqs.gamespot.com/ds/950181-chrono-trigger/faqs/55027), version 1.35, 2012-04-06: section “Unlock New DS Content” explicitly associates Extras with starting a game and saving once. Lists all eight Extras categories. Separately describes New Game + after the credits.
- [Seferaga, DS FAQ/Walkthrough](https://gamefaqs.gamespot.com/ds/950181-chrono-trigger/faqs/55583), version 1.6, 2009-03-05: “Extras & Goodies” places Extras on the title menu; “Music Box” lists 001–069. It does not settle track unlock conditions.
- [Deathborn_668, DS FAQ/Walkthrough](https://gamefaqs.gamespot.com/ds/950181-chrono-trigger/faqs/55964), section 12C: explicitly describes post-clear Music Box access with all music available, even unheard tracks. Section 6 describes the field Bestiary and Extras Bestiary as equivalent. Its access claim conflicts with Devin Morgan's first-save statement.
- [MostSeriousness, DS Changes List](https://gamefaqs.gamespot.com/ds/950181-chrono-trigger/faqs/55361), section VIII: instead associates Music Box availability with music already heard and completion of the optional dungeons. This is a secondary guide, not proof of a heard-song bitset.
- [TehLostOne's firsthand DS check, Steam discussion, comment #134](https://steamcommunity.com/app/613830/discussions/0/1693788384146335678/?ctp=9), 2018-02-28: explicitly says they booted the DS version, selected Extras, then selected a save. Reports that a new playthrough is accepted and endings/Treasure Atlas can show question marks. This is corroboration, not a controlled fresh-cartridge test; older system completion data could affect the result.

## ROM text cross-check

The local primary source is `build/generated/nds/messages/`:

- `start.json`: row 4 “Extras”; row 17 file selection; row 21 system-data save; row 51 announces Arena/Extras title-screen access; row 94 clear count; row 97 newly added Extras option; rows 46 and 99 completion-data save.
- `extra.json`: rows 9–16 are **Theater, Art Gallery, Music Box, Dojo, Bestiary, Item Encyclopedia, Ending Log, Treasure Atlas**. Row 53 describes listening to music; row 61 selects music.
- `bgm.json`: 69 named entries, from **A Premonition** to **Time to Rest - After the Battle**. The USA ROM uses **Morning Glow** for entry 003. Avoid replacing it with a title from another release or soundtrack translation.
- `menu.json`: rows 152 and 178 describe the Bestiary during play.

These strings establish names and advertised placement. They do not identify which clear flags, system records, or track-discovery bits a menu checks.

## Rules that should remain pending executable evidence

Before matching DS behavior in the GBA menus, resolve the separate conditions for title Extras visibility, Music Box row visibility/enabling, and individual song visibility/playability. Also resolve whether the chosen save or shared system completion record controls each condition. Do not treat the existence of 69 song records as proof that all 69 are immediately selectable.

PlayStation “System File” rules and the 2018 PC Extras patch describe different releases. Their unlock behavior must not be imported into the DS implementation.
