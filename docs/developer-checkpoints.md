# Developer menu and shared checkpoints

The current development cartridge includes a checkpoint menu. Press **Start +
Select together** from startup, a field, a cutscene, a normal menu or a battle.
With the supplied mGBA mapping this is **Enter + Backspace**. Release the buttons
after opening it.

| Control | Action |
| --- | --- |
| Up / Down | Select a named checkpoint; wraps at the ends |
| L / R or Left / Right | Move six entries backward / forward |
| Hold a direction | Repeat it |
| A | Load the highlighted checkpoint |
| Start | Restart the last loaded checkpoint; loads the highlighted one if none has been loaded |
| B | Resume the previous session |

Opening the menu freezes field events, battle logic and checkpoint preparation.
Press **Select** after opening it for the [battle effect lab](battle-lab.md),
which selects player techs/combos and original enemy/boss presentations on
sample targets with an exhausted BG tile allocation.
Music continues. Cancelling returns to the same session; the display resources
are rebuilt because the menu reuses field VRAM. Opening from the attract demo
returns to the title when cancelled, since that demo uses a delta display stream.

Loading a checkpoint replaces the current **unsaved session** with a fresh,
deterministic preset. It never automatically writes, erases or overwrites a
battery-save slot. The ordinary Save command remains available afterward where
the scene allows saving. Use B to inspect and leave the menu without loading.

## Catalog

`data/checkpoints.json` is the shared source for cartridge entries and Python
fixtures. It contains entry location and previous-map context, story progression,
era, collision plane, RNG seed, persistent-state patches and optional encounter
preparation steps. No second playable ROM, full world copy or save-image buffer
is allocated by the menu.

The entries cover the awake bedroom, Fair, Marle's candy stop, Telepod, Gato with Marle,
the first Blue Imp encounter, and the seven existing 600 A.D. world/residence/
market/forest/castle/queen's-chamber/cathedral fixtures.

Stable IDs are `bedroom`, `fair`, `candy`, `telepod`, `gato`, `blue-imps`, `600ad-world`,
`600ad-residence`, `600ad-market`, `guardia-forest`, `guardia-castle`,
`queens-chamber` and `cathedral`.

`opening` starts New Game's original 1000 A.D. world-map opening, which then
continues into scene 271 and Crono's room (`"intro": true`, world 0x1F0 only).
`1000ad-world` stands outside Crono's house with the clouds, seagulls and
ferries; see [world ambient](world-ambient.md).

The Cathedral entries now include `cathedral` (Crono and Lucca before Frog
joins), `cathedral-dungeon` (the three-member entrance), `cathedral-save`
(the original dungeon save point), and `yakra` (the altar). The last three
include prepared Tonics and Ethers. They are development loadouts rather than
earned progress; ordinary saves made during a route remain separate. There
are 123 named entries in the current expansion cartridge. New prepared
entries cover the present castle, trial, prison, the Guardia Forest gate
(`forest-gate`, the castle escape's last clearing before the gate scene),
Bangor Dome, the future world,
Arris Dome and its recordings, Lab 16 west, the Lab 32 jet bike race, Proto
Dome, Factory and End of Time. `lab16-west` (scene 212) starts at the world
entrance with 1000G so the rats' theft can be seen. A rat steals 500G (or a
Tonic first, if one is carried) only when the party walks into it: the touch
probe C0:9923 runs only from the eight directional movement handlers that
C0:88EE dispatches on the held direction, and the no-input entry (C0:8924)
returns at once, so a rat passing a standing party takes nothing. The
`arris-recordings` entry prepares the information-center search; walk Up and
confirm dialogue to watch both original recordings and regain field control.
`jetbike-race` stands in Lab 32 west (scene 223) at story 55, the state the
SNES oracle's events-jetbike-race movie reaches there. Walk east to (752,176)
for Johnny's challenge, then press A at the jet bike (696,120) to race.

The Lost Sanctum entries follow its quest line at story 213, with Crono, Marle and
Lucca in front. They hold the flags, materials and equipment of that point.

| Entry | Scene | Level | State |
| --- | --- | --- | --- |
| `sanctum-gate` | 653 | 40 | Prehistoric gate room, first visit |
| `sanctum-village` | 583 | 40 | the three village errands can be accepted |
| `sanctum-guardian` | 532 | 40 | foot of Mount Emerald, before the Nu Guardian |
| `sanctum-fortress` | 540 | 42 | the passage to the fortress is clear |
| `boss-archaeofangs` | 555 | 42 | the fortress throne room, before the fight |
| `sanctum-builder` | 585 | 43 | Middle Ages village with all three bridge materials |
| `sanctum-lunch` | 556 | 43 | bridge site with a Hearty Lunch in the bag |
| `sanctum-tower` | 559 | 44 | tower entrance, bridge built, endgame loadout |
| `boss-tower-spirit` | 575 | 44 | top of the tower, before the fight, endgame loadout |
| `sanctum-complete` | 585 | 45 | every quest done, both rides and the last shop open, 200,000 G |

`arena-stables` (scene 667) enters the Arena of the Ages at level 45 with a
trained Hercules Beetle of the Initiate class, two techniques, five of each
supply, 50,000 G and the first tier won. One more match opens its next class.

The Dimensional Vortex entries (`vortex-present`, `vortex-future`, `vortex-antiquity`)
stand at each route's entrance on a finished file: `$1FB` holds `45`, all three portals, and
the service byte `$2E22` holds no clear. `shade-present`, `shade-future` and
`shade-antiquity` stand where each route enters its last room, with the other two clears
set, so a win completes all three. `dream-warning` stands before Gaspar with all three
clears and stage 1 (`$2E0A`, `$2E80`), and the bucket offers Time's Eclipse once Gaspar has
spoken. `boss-dream-devourer` enters scene 592 at stage 4, which the ending's registration
requires, and presses A through the scene to the fight. All eight use level 99 and the
endgame loadout. The rooms come from the DS routes, so the catalog accepts their scenes as
well as the original ones.

The menu draws four message-box panels in the player's window colour: the
settings screen's title bar, with `cursor/count` right-aligned 4px inside
its border; a list window (y 24-93) with six entries and the menu hand; a
description window (y 94-135) with the selected entry's description and the
paging hint; and the settings screen's controls footer. The list and
description windows are `ct_developer_windows` (PORT_WINDOWS `developer` in
tools/extract_shop_assets.py). Their row tables take 1,808 bytes and their
shaded strips 193 entries, 9,264 bytes, of `ct_port_window_strips`: 11,072
bytes of cartridge, no RAM. They are drawn only when the menu redraws.
Splits of the 112px panel that reuse more existing strips (60/52: 83 new
strips) leave no room for six entries and two description lines.
These are prepared states, not an earned continuous story route.

The compiled and source `cathedral-save` approach is `(280,656)`: walk Down
into the original save tile and hold A briefly. The developer-menu test also
checks that this preset can walk away normally after loading.

To add a checkpoint for an already extracted scene, add its entry/state recipe
to the catalog and rebuild. Validation rejects unknown scene IDs, invalid
rosters, ambiguous patches and malformed input sequences before compilation.
Presets start from original character sheets and equipment; they do not inherit
the previous session's inventory, damage or progression.

## Story state, levels and party

`tools/checks/story_timeline.py` scans every original field program and writes
`data/story-timeline.json`: the persistent flag, byte and key-item writes that
share an event function with each story write (opcode 5A). Validation replays
those deltas up to a preset's `story` value; a recipe's own `global` and `system`
values win. Rerun the tool with `--check` to compare the file with the ROM.

This is a linear static scan. Transient work bytes and one alternative prison
route are excluded by name in the tool. `$1F0` is one of them: story 54's
recording sets bits 4 and 5 only for the Arris Dome globe's world load, and the
2300 A.D. world script loads the globe's grid layer whenever bit 4 is set.
Original saves after that point hold `$1F0 = 01`. Flags written outside story-advancing
functions (treasure, room progress, optional side quests) are left unset, so a
preset treats those as not yet done.

That gap broke the Cathedral-to-prison stretch. Meeting the Queen sets `$A1`
bit 0 in scene 122, outside a story function, so after Yakra the chamber guard
still said "The Queen awaits." The bridge's Dragon Tank needs `$199` bit 1
from the lower-bridge fight, and `$190` bit 0 from the office to skip the escort
replay. The rows `cathedral` through `prison-office` now carry explicit `global`
bytes copied from SNES WRAM on the first entry to each row's scene at the same
story value. The source saves and movies are `battle-yakra.ctm`
(ctsave01 slot 2), `events-cronos-trial.ctm` (cronos-trial.srm) and
`battle-dragon-tank.ctm` (ctsave02 slot 1), all from the oracle save library.
The copy skips treasure bytes `$01-$40`, the Fair verdict bytes `$54/$55` and
the per-room `$1EE`. It also clears `$A9` bit 1, which the scan took from a
later scene. `boss-yakra` and `boss-dragon-tank` take their story, era, party
and flags from `yakra` and `prison-office` (`STORY_ROW` in
`tools/checks/boss_checkpoints.py`). The Dragon Tank row walks in from the office, so
the bridge script stages the fight itself.

The downloaded SNES saves provide comparison candidates via
`tools/checks/checkpoint_save_audit.py`. Fantasyanime's ctsave01 slot 1 loads the
600 A.D. world at (440,216), story 12, with Crono alone, matching the
`600ad-world` checkpoint. Its 512 global bytes match live SNES WRAM after
loading; the checkpoint now reproduces those bytes, including ten values the
static timeline previously missed or reconstructed differently. The direct
comparison is in `tools/checks/test_checkpoint_save_audit.py`.
`tools/checks/checkpoint_snes_route_test.py` also walks from that save to the north
residence, market and Guardia Forest on SNES9x and confirms that all 512 global
bytes match their updated checkpoints. Their prepared positions differ from the
original entrance positions; the comparison covers persistent globals.

Fantasyanime's ctsave04 slot 2 loads story 90
on the 600 A.D. world map. All 512 saved global bytes matched live SNES WRAM
immediately after loading, and 66 bytes differ from the `denadoro-mts` preset.
This save is outside Denadoro Mountains while that preset is labelled Cursed
Woods. The differing bytes may include route and optional progress, so they have
not been applied blindly. A shared story counter alone is not evidence that two
checkpoint states are interchangeable.

Each preset's `story`, `party` and `reserve` follow the original story and party
opcodes (D1/D3/D4): Crono alone at the trial, Crono and Robo in the Factory, no
Crono from story 204 until the Death Peak revival at 214, and only members who
have joined by that point. Where the original lets the player choose, the catalog
fixes one valid party. Magus is included from story 213 on the spared route.

The top-level `levels` table maps story values to roster levels; a row can
override it with `level`. These targets are typical playthrough estimates, not
ROM data. `battle_stats_scale` applies the ordinary level and tech-point rewards,
so tech learning still respects the magic flags, then restores HP and MP. Levels
are applied by the developer menu only: exported FRAM fixtures keep original
sheets apart from scripted story equipment such as Frog's Grandleon.

The `gear` table equips each row by story band (`stories`: the first story value
of each band and its tier name). A tier names each member's weapon, armor, helmet
and accessory plus a stock of healing items. Tiers follow the common walkthrough
route: the best gear that the shops (C2:DACA lists), the Ioka trades and the
chests already reached offer by then. Bands: cathedral (21), present (39),
future (48), medina (73), magus (135), prehistory (141), zeal (159),
last-village (201) and endgame (214). A row may name its own tier, and its own
system patches win. The `levels` table follows the same walkthroughs
(for example level 27 in Zeal, 30 at Terra Cave and 40 at Death Peak).

Battle entries load the original field program, then feed a bounded sequence
of normal movement/interaction/dialogue inputs until its battle instruction
starts combat. The player takes over at the encounter. They do not construct a
synthetic battle or patch live actor positions, event PCs or battle state.
Unsupported or timed-out preparation opens a diagnostic menu so it can be
retried or cancelled.

An isolated checkpoint proves only that entry and the exercised behavior.
Continue to run uninterrupted story routes at milestone boundaries to verify
that progression reaches those states naturally.

### Story-legal casts

`check_cast()` in `tools/checkpoints.py` runs with the catalog validation. It
rejects a member outside the story range in `MEMBERSHIP`, a roster without a member
the story requires, and a reserve member whose `$01DF` lock bit keeps them active. Magus is allowed from story $D4, because he is the
enemy at $D3.

## Build and verify

Every build validates the catalog and generates
`build/generated/checkpoint_assets.c`, including when reusing extracted assets:

```powershell
python tools/build.py
python tools/checkpoints.py --list
python tools/checks/test_checkpoints.py
python tools/checks/debug_menu_route_test.py
```

When the shared catalog contains newer work than the current cartridge, the
controller test accepts an explicit matching snapshot:

```powershell
python tools/checks/debug_menu_route_test.py --catalog build/re/checkpoints-compiled-401d.json
```

Before running the UI, this decodes the actual ROM's `ct_checkpoint_count`,
all44-byte records, original strings, persistent patches and input sequences,
and compares them with the selected snapshot. It refuses a mismatched catalog;
the default continues to use the shared project catalog.

Host tests can also obtain a canonical native battery image directly:

```powershell
python tools/checkpoints.py --export gato
```

This writes `build/test-fixtures/checkpoint-gato.fram` and its provenance JSON.
`--output` chooses a different destination. Python callers can use
`prepare_named_save("gato")` to receive the bytes and provenance without writing
a file or needing an existing save. These exports contain fresh character
sheets, default equipment, explicit party/story state and a valid native journal.
Continue restores their field entrance; the developer launcher's automatic
encounter preparation is not serialized into a battery save.

The regular verification script includes the catalog and controller-route
checks. Native checkpoint assertions are part of `core-tests.gba`. The developer
route uses the actual mGBA video frontend, ordinary controller input and read-only
inspection; reports and screenshots are written under `build/`.

The cartridge SHA256
`401d5079377f38f3efd27c2160abf7d4442858d4ca7e1e63d20ba17dbd3bca2f`
passes159 actual-video checkpoint table, menu/entry/reset/cancel and battery
isolation checks using the matching18-entry snapshot. Its SHA256 is
`477321b5d6371920417f55528fa78688d4643696bbad554ae7f49edc00fc0147`.
The linked table has18 records of44 bytes; count and table are at ROM addresses
`094ECB84` and `094ECB88`. Every string, scalar, persistent patch and input step
matches the actual ROM. The report is `build/debug-menu-test-report.json`.

The additional movement observation confirms `cathedral-save` starts at
`(280,656)` and ordinary Up reaches `(280,648)`: `can_walk_away` is true and
the report has no known checkpoint limitations. The ordinary save-point
lifecycle passes separately, walking Down toY658 and executing original C8/40.

For a cartridge without the developer entry point:

```powershell
python tools/build.py --no-debug-menu
```

This replaces the same current playable artifact. The linker discards unused
checkpoint/menu code and data. Rebuild normally to restore the menu.

## Instrumentation

`g_developer_debug[8]` is separate from the existing stable debugger mailbox.
Its words are magic `0x4445564D`, active flag, highlighted catalog index,
last-loaded index (`0xFFFFFFFF` before the first load), checkpoint-runner status
(`0` idle, `1` preparing, `2` ready, `3` failed), catalog count, menu error
(`0` none, `1` load rejected, `2` preparation stopped), and resume boot phase.
The main mailbox uses mode `10` and the boot mailbox phase `8` while this menu
owns input. Existing modes and phases retain their values.

## Bulk expansion entries

The current catalogue appends 25 prepared starts: `medina-square`,
`heckran-cave`, `zenan-bridge`, `denadoro-mts`, `magus-lair`, `ozzies-fort`,
`keepers-dome`, `death-peak`, `geno-dome`, `sun-palace`, `mystic-mts`,
`ioka-chief`, `reptite-lair`, `dactyl-nest`, `tyrano-lair`, `enhasa`, `kajar`,
`zeal-palace`, `terra-cave`, `last-village`, `north-cape`, `prehistoric-world`,
`ice-age-world`, `zeal-world` and `last-village-world`. Original entrance
records supply the field coordinates. These are prepared development fixtures,
not earned campaign saves.

The End of Time arrival recipe now includes source global5B bit0, as the
original Proto Dome Gate does.

## Boss fights

`boss-*` rows start each boss through its own script. `tools/checks/boss_solver.py` finds the state using a probe build, `tools/checks/boss_checkpoints.py` writes the rows, and `tools/checks/boss_checkpoint_check.py` proves each one from the menu, reading the combatants. An `invoke` step calls an object's function directly when the fight sits behind a long route. These are prepared states with fixed levels, not an earned route.

Once only waits and presses of A are left in a row, the player's own A passes
through during speech, so a long opening can be read at any pace. Mother
Brain's (268) otherwise runs for about 32 seconds before the fight.

The four fights of Vynega's Fort each have a row: Super Soizo alone (184), Diva
Mayoné alone (183), the trio with Vynega the Great (180) and Vynega's last
stand (181). The solo rows clear the flag byte `$A1` that records the earlier wins, and walk
to the trigger at tile row 40.

`tools/checks/boss_checkpoints.py` writes every boss row at once and does not know the
later corrections made by hand in `data/checkpoints.json`. Merge its output row
by row.

Seven rows were traced by hand rather than solved:

- Guardian (219): activate the console, obj 9 at tile 8,19, with `$EC` bit 0 clear.
- Giga Gaia (396): activate obj 9 with `$1A0` bit 3 set (intro seen) and bit 4 clear.
- Gran & Leon (151): step on obj 11's touch tile 8,9, story below `$60`, `$F3` bit 5 clear. The chain wakes obj 12, then obj 18, then fights Gran and Leon. The merged 99 battle follows.
- Flea (173): talk to "Flea?" (obj 11) with `$DF` bit 0 clear. The solver found `$A3` = 2; the row now carries the SNES state on entering 173 at story 136 (`$A3` = 50), which reaches the same fight. The first battle is against F0, "Flea?". Flea, 9F, comes next.
- Dalton Plus (377): `$D2` = 7, the phase after Golem Twins. Obj 7's idle code fights at once.
- Lavos: both fights are in scene 467. Scenes 419-423 only stage the Ocean Palace cutscene. Scene 415 sets `$CE` = 3 and moves the party into 467, where obj 0 fn3 fights Lavos EB (story 198-201). The 1999 shell starts from `$DE` = 1, which scene 347 sets: its Dragon Tank form, CA, with DA and DB.

Guardian and Giga Gaia depend on a scroll. Their cutscenes scroll layer 0 with E6 toward the fight, beyond the scene's camera bounds. The D8 arena scan measures from the unscrolled, clamped view, so it finds no enemies. The developer-only `checkpoint_battle_window` now tries the scrolled view before it recentres.

Ordinary play does not get this. Adding the scroll to the shipped origin breaks Dragon Tank, because scene 28's bridge pan also scrolls layer 0. How the SNES camera at `$1D0A`/`$1D0E` relates to E6 is still unresolved, so both fights may start empty outside checkpoints.

## Flags from the original's own play

The story timeline replays only story-advancing writes, and the boss solver took the
lowest story value at which each arena's script fights (story 120 for 27 bosses,
whatever point of the game they belong to). Rows built that way differed from the
original's state at the same place in 54-160 global bytes: side quests, room
progress, the magic Spekkio has taught. Some had rosters the original cannot hold,
such as the Golem Sisters fight without Crono at story 198.

`data/checkpoint-snes-flags.json` now gives 51 rows an SNES source: an oracle library
movie (zdiemer/chrono-trigger-reimplemented `movies/`, revision in
`build/oracle/movies/SOURCE_REVISION`) and the frame on which its play enters the
row's scene. `tools/checks/checkpoint_snes_flags.py` replays each movie on the SNES oracle,
checks the scene and story on that frame, and stores the 512 globals and the roster
there; `--check` re-records and fails on any difference. `tools/checkpoints.py` lays
those globals over the timeline replay, below the row's own patches, and rejects the
row if its story, party or reserve differ from the SNES state. Opened treasure
`$01-$40`, the Fair verdict `$54/$55` and the per-room `$1EE` are not taken, as for
the earlier SNES copies. `tools/checks/boss_checkpoints.py` takes the story and roster from
the same file and drops the solver's shortcut flags for those fights, except Giga
Gaia's: the solver's arena is 396 and the movies fight in 397, whose script needs
`$1A0`. Rerunning that tool rewrites every boss row, so a row's tuning (the Magus walk and
items, Krawlie's sewer room, the North Cape timeout) is kept in its `ROUTE`, `ENTRY`
and `PREP` tables, not only in the catalog.

A boss row's source is the entry to its arena before that boss's battle in the
movie named for it. Other rows use the first entry to their scene at the same story,
or within two story values (`geno-dome`, `sun-palace` and `ozzies-fort` 214 to 213,
`death-peak` 213 to 212). The stories that changed: Black Tyranno 152, Slash and Flea
136, Nizbel 123, Heckran 78, Blue Mudbeast 174, Giga Gaia 180, Golem Sisters 198, the
Ocean Palace Lavos 201, Magus at North Cape 211, Lavos Inner 214, and Vilepillar,
Melphyx, Son of the Sun, Rust Tyranno, Terra Mutant, Mammon Machine, the final Queen
Zeal and the three Ozzie's Fort fights 213. All 42 boss rows still reach their fight
(`tools/checks/boss_checkpoint_check.py`).

On the cartridge, 31 of the 51 rows load with exactly the SNES globals outside the
skipped bytes. In 17 rows the port clears `$EC` bit 2 on entry once the Epoch has its
wings (DIV-002). Six rows differ in one byte that the load changes although the
compiled value matches: `$1CF` bit 7 (`prison-office`, `boss-terra-mutant`), `$1ED`
(`trial`, `boss-magus-ocean`, `boss-mammon-machine`), `$1A1` (`ozzies-fort` and its
three bosses) and `$1A3` (`boss-melphyx`); see `bug-ledger.md`.

Rows without an SNES source keep the timeline: no movie enters their scene near their
story (the 600 A.D. rows at story 12, Bangor and Arris Dome, the End of Time, the
Last Village, Mother Brain and the other arenas the movies fight elsewhere), and
`epoch-world`, whose only story-214 world-map entry is the game-over flashback.
`boss-magus` keeps its prepared state: the Magus fight is the standing exception.

Eleven library movies lose a fight on the oracle core and reset to the title before
their end (`battle-dalton`, `battle-giga-gaia`, `battle-guardian`,
`battle-magus-north-cape`, `battle-motherbrain`, `battle-tech-sweep`,
`endings-beyond-time`, `events-death-peak-ascent`, `events-death-peak`, `late-lavos`,
`late-omen-zeal`). Their states before the loss are real play. No movie reaches the
ending credits on this core.

## Ending credits

`staff-credits` used to load scene 433, the attract interlude, which shows one
interstitial staff page and then stays black. The ending's credits are elsewhere.
After the final battle, scene 479's `DF` loads scene 82, which picks the ending by
story and roster. At story 214 with Crono in the roster it plays Crono's room (271,
then 2), the fair by day (79) and Leene Square at night (80), and hands control to
the lead. The square's north exit is Leene's Bell (81). Object 9 there (tile 21,14)
holds the farewell: its activate function (body `036F`) runs the goodbyes, scene
81's `FF2B` sequence, then scenes 45, 261, 89 and 90, where `FF2E` plays the
staff credits and the ending card.

The row now starts at the bell, on the square exit's arrival tile (392,351 facing
up), and invokes object 9's activate function (`invoke` keys 73). Its globals are
the SNES state at the entry to the final battle (`late-lavos` frame 4236, scene 475,
story 214) plus the two bytes the ending's earlier scenes write before the bell:
`$6D` = 97 (scene 80 sets bit 6) and `$6E` = 3. Scene 81's object 9 and object 0
branch on `$6E` (2 sends the party to scene 86 instead). The ending's own text
pages advance with A.

Running the ending from scene 82 exposed two faults. Scene 80's entry queued 22
`8E` priority effects and 14 tile copies into the 32-entry effect queue and halted
(the `8E` priority is applied when the instruction runs, so it no longer queues an
effect). Marle's line at the bell (`BB 8D` then `ED`) ignored A, because every text
box followed by a sound poll waited for the sound; only notice pages do that now.
