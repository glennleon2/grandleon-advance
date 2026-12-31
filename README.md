# Grandleon Advance

Grandleon Advance is a native Game Boy Advance port of a well-known Japanese
role-playing game, first released for the Super Famicom in 1995 and reissued
for the Nintendo DS in 2008 with additional content. The game logic, field and
battle engines, menus, sound driver and renderers are written in C and ARM
assembly for the GBA. No emulator is embedded in the cartridge.

The port covers the complete story and all of its endings, the content added
by the Nintendo DS release, and a number of interface changes suited to the
handheld.

This repository contains source code and build tools only. To build the
cartridge you must supply your own dumps of the two original releases.

## Required ROM dumps

Place both files in the repository folder, or in a folder named `roms` inside
it. File names do not matter. The build identifies each file by its extension
and SHA-256 hash and stops if either one is missing or different.

| Extension | Release | Size in bytes | SHA-256 |
| --- | --- | --- | --- |
| `.sfc` | Super NES cartridge, USA | 4,194,304 | `06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9` |
| `.nds` | Nintendo DS cartridge, USA | 134,217,728 | `46df8e729e5f0d67ad382ff208d803efd88154a16b39e820d318bb1a1e7549d5` |

A 512-byte copier header on the `.sfc` file is ignored.

This project does not provide these files, and requests for them will be closed.

## Setting up the environment

The build runs on Windows, Linux and macOS. All three need Python 3.12 or
later, Git and a C# compiler for the two video tools. Install these first:

<details open>
<summary>Windows 10 or 11, 64-bit</summary>

Install [Python](https://www.python.org/downloads/windows/), with the option to
add it to `PATH`, and [Git](https://git-scm.com/download/win). The C# compiler
belongs to .NET Framework 4.8, which is part of Windows.

</details>

<details>
<summary>Linux, x86-64 or Arm64</summary>

On Debian and Ubuntu:

```sh
sudo apt install python3 python3-venv git mono-mcs mono-runtime
```

Other distributions offer the same packages; Mono must include the `mcs`
compiler. To play the finished cartridge, install mGBA as well (`mgba-qt`).

</details>

<details>
<summary>macOS, Intel or Apple silicon</summary>

Install the command line tools and [Homebrew](https://brew.sh), then:

```sh
brew install python git mono
```

To play the finished cartridge, install mGBA as well (`brew install --cask mgba`).
The setup script selects the files for an Intel or an Apple silicon processor by
itself. Use a native terminal on Apple silicon, not one that runs under Rosetta.

</details>

Then, in the repository folder, install the Python packages and fetch the
toolchain. On Windows, in PowerShell:

```powershell
python -m pip install -r requirements.txt
python tools/setup_toolchain.py
```

On Linux and macOS, in a virtual environment, which makes `python` available as
a command. Activate it again in every new terminal:

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r requirements.txt
python tools/setup_toolchain.py
```

The setup script downloads the Arm GNU Toolchain, two emulator cores used while
extracting and testing, the source of a video decoder and, on Windows, the mGBA
emulator. Everything is kept inside the repository folder. `PATH` and system
settings are not changed.

The build has been tested on Windows 11 and on Ubuntu 24.04 (x86-64). The two
cartridges play the same but are not identical byte for byte, because the image
libraries round some scaled pictures in the Extras menu and one video slightly
differently. The steps for macOS and for Arm64 Linux have not been tested yet;
reports are welcome.

## Building

The commands are the same on every system. With the developer menu:

```sh
python tools/build.py
```

Without the developer menu, for ordinary play:

```sh
python tools/build.py --no-debug-menu
```

Both commands write `build/Grandleon Advance (USA).gba`.

The first build extracts and converts all assets from the two dumps, which
takes the longest because the videos are re-encoded. The results are kept in
`build/`, and later builds reuse them. An extraction step runs again only when
one of its inputs or its own code changes.

| Option | Effect |
| --- | --- |
| `--extract-only` | Extracts the assets without building the cartridge |
| `--skip-assets` | Builds from the assets already extracted |
| `--redo STEP` | Runs one extraction step again |
| `--list-steps` | Lists the extraction steps |
| `--pad` | Pads the cartridge image to a power of two |
| `--tests` | Builds the unit test cartridges |

The cartridge saves to 32 KiB of battery-backed SRAM or FRAM. On Windows,
`Play.cmd` opens the finished build in the downloaded emulator. Emulators name
the save file after the cartridge, so a save made under another file name must
be renamed to `Grandleon Advance (USA).sav`.

### Testing

```sh
python tools/build.py --tests
```

```sh
python tools/verify.py
```

The first command builds the unit test cartridges. The second compares the
extracted data with the original programs, runs the unit tests in an emulator
and replays every developer checkpoint.

## Controls

<details>
<summary>Exploration and menus</summary>

| Action | Button |
| --- | --- |
| Walk | Control Pad |
| Run | Hold B |
| Talk, examine, confirm | A |
| Cancel | B |
| Move an open message window to the other edge of the screen | L or R |
| Open the menu | Start |
| Show the area map | Select |
| Change character in the menu | L / R |
| Change the item type in a shop | L / R or Left / Right |
| Change a quantity by ten in a shop | Left / Right |
| Switch between buying and selling in a shop | Select |

</details>

<details>
<summary>Overworld</summary>

| Action | Button |
| --- | --- |
| Walk or fly | Control Pad |
| Enter a location, board or land | A |
| Open the menu | Start |
| Show the world map | Select |
| Open the time gauge aboard the time machine | R |
| Choose an era on the gauge | Control Pad |
| Travel to the chosen era | A |
| Visit 1999 A.D. from the gauge | Select |
| Close the gauge | B |

</details>

<details>
<summary>Battle</summary>

| Action | Button |
| --- | --- |
| Open the ready character's commands, confirm | A |
| Choose a command or target | Control Pad |
| Go back | B |
| Move to the previous or next ready character | L / R |
| Change between double and triple techs | L / R in the combo list |
| Escape, where permitted | Hold L + R |
| Hide or show the battle interface | Select |
| Pause | Start |

</details>

<details>
<summary>Arena of the Ages</summary>

| Action | Button |
| --- | --- |
| Open or close the item list | L or R |
| Choose an item | Up / Down |
| Ready the item | A |
| Close the item list | B |
| Cheer for the monster | A, while the gauge passes its mark |

Each match allows three cheers. A cheer given inside the mark strengthens that
turn. Two players can compete over a Game Link Cable or the Wireless Adapter.

</details>

<details>
<summary>Developer menu</summary>

| Action | Button |
| --- | --- |
| Open the checkpoint menu | Start + Select |
| Choose a checkpoint | Up / Down |
| Move six checkpoints at a time | L / R or Left / Right |
| Start the checkpoint | A |
| Restart the last checkpoint | Start |
| Return to the game | B |
| Switch between the checkpoints and the tech lab | Select |

The tech lab plays any party tech, combo, enemy tech or enemy attack in a test
battle:

| Action in the tech lab | Button |
| --- | --- |
| Choose a setting | Up / Down |
| Change the setting | Left / Right |
| Change the setting by 16 | L / R |
| Start the test battle | A |
| Repeat the action during the test battle | Select |
| Return to the checkpoints | B |

The settings are the kind of action, the action, the enemy, the number of
enemies, the target and the number of background tiles in use. Targets 0 to 2
are the party, and 3 to 5 are the enemies.

This menu is absent from a build made with `--no-debug-menu`.

</details>

## Differences from the original releases

The Super NES release determines the rules, timing and staging, apart from the
changes below. [docs/source-divergences.md](docs/source-divergences.md) records
each one with its reason and its test.

<details>
<summary>Translation changes</summary>

- Under **Settings → Translation**, choose **DS** (default) or **SNES** for the
  English story dialogue and item names. Each save keeps its choice. Both scripts
  use Gran, Leon and Grandleon. Scenes exclusive to the DS keep their DS dialogue,
  and items exclusive to it keep their names.
- Selected DS lines restore references to profanity, religion, alcohol and
  sexuality that earlier English versions removed.
- Menus use DS names for techs, enemies and places, and for items by default. The hero's
  legendary sword is the Grandleon, and its two spirits are Gran and Leon.
- In menus and DS dialogue, a few names differ from both releases.
  The Fiendlord's three generals are
  Vynega, Mayoné and Soizo, the katana Slasher is Soyabane, and Toma's drink is
  Toma's Saké.
- Item, tech and battle messages spell out words that were abbreviated to fit
  the original's fixed-width text.
- Item descriptions combine the description and the effect in one line.
- A misspelled role in the staff credits is corrected.
- Button names in the dialogue match the GBA.

</details>

<details>
<summary>Extra content changes</summary>

**Lost Sanctum**

- Battles that have been won stay won, except in the two woods.
- The gate rooms connect both ages, and the party can be carried up and down
  Mount Emerald.
- Building materials can be delivered together, and one meal completes the
  bridge.
- Bosses counterattack less often.

**Dimensional Vortex**

- Each entry crosses three earlier rooms instead of about five, and always
  includes the new rooms.
- A refuge that has been reached can be entered directly.
- Battles in the cliffs and the volcano stay won until the next visit.

**Arena of the Ages**

- The player can cheer three times in each match.
- Gauges fill faster, and training takes three minutes instead of ten.
- Training forecasts, training results and the rival's details are shown.
- The first victory in each tier has a fixed prize.

**Other additions**

- The bonus dungeons' rooms have new color palettes.
- 1999 A.D. can be explored without starting the final battle.
- Five items that could not be obtained in the original can now be found.
- The videos of the Nintendo DS release play from Extras, in the Theater, and
  do not interrupt the story.
- The castle battle against the Fiendlord is restaged with a moving camera.
- Shops sort their stock by item type.
- The Extras menu contains a music player, a bestiary, an item encyclopedia, a
  treasure atlas and an ending log.

</details>

## Repository layout

| Folder | Contents |
| --- | --- |
| `src/` | Game source, one folder for each subsystem |
| `data/` | Tables and text written for the port |
| `tools/` | Build, asset extraction and packing tools |
| `tools/checks/` | Verification tools and comparisons with the original programs |
| `tests/` | Unit tests that run on the GBA |
| `docs/` | Technical notes |
| `portraits/` | Faces for the dialogue window, made for the port |
| `scripts/` | PowerShell scripts for setup, building and debugging |

## Contributing

Contributions in these areas are welcome:

- **Bug fixes.** Describe the steps that reproduce the fault. When behavior
  differs from the Super NES release, state what the original does.
- **Interface improvements.** Color coding schemes for menus, elements and
  battle information are of particular interest.
- **Performance improvements.** Include frame timings from before and after the
  change.
- **Audio improvements.** These are especially welcome, because I have no
  experience in audio work.

Proposals for additional features and requests for a different translation will
not be considered.

Before opening a pull request, run `python -m ruff check` and
`python tools/verify.py`. [AGENTS.md](AGENTS.md) describes the code style.
Contributions must not contain ROM data, extracted assets, music or text copied
from any commercial release. By contributing, you agree to license your work
under the terms in [License](#license).

## License

Copyright (C) 2026 Grandleon Advance contributors.

The source code, tools, documentation, and the text and graphics made for this
port are free software under the
[GNU General Public License, version 3](LICENSE) or, at your option, any later
version. You may use, study, change and share them. If you distribute them or a
modified version, you must provide the complete source code under the same
license and keep the copyright notices. The software comes without any
warranty.

The files in `third_party/` and the source files that carry a third-party
notice remain under their own MIT and BSD licenses, which are included.

The license does not cover any part of the original game. It grants no rights
to the data extracted from your dumps or to a cartridge built from them.

## Legal notice

This is an unofficial, non-commercial fan project. It is not affiliated with,
endorsed by or sponsored by the publisher or developers of the original game,
or by Nintendo. All trademarks belong to their respective owners.

**What this repository contains.** It contains original source code, build
tools, and text and graphics made for this port. It contains no ROM images,
graphics, music, sound recordings, videos or source code from any release of
the original game. Data files and documentation refer to names, short phrases
and numeric values of the original where needed to identify or replace them.

**What you must supply.** Building the cartridge requires dumps made by you
from cartridges you legally own. This project does not distribute ROM images,
does not link to them, and does not support builds made from copies obtained
in any other way. The cartridge you build contains data from your own dumps.
Do not distribute it.

**Availability.** The releases used by this project, the Super NES cartridge
and the Nintendo DS cartridge, are no longer sold by their publisher. The Super
Famicom, Super NES, Nintendo DS and Game Boy Advance are also discontinued. The
game remains available on other platforms. This project uses nothing from those
versions and does not replace them. The end of a product's sale does not end
its copyright.

**No revenue.** The project is free of charge. It accepts no donations, carries
no advertising and produces no income of any kind.

**Legal basis.** The project was prepared with the following in mind:

- [17 U.S.C. § 102(b)](https://www.law.cornell.edu/uscode/text/17/102):
  copyright protection does not extend to ideas, procedures, systems or methods
  of operation.
- [17 U.S.C. § 107](https://www.law.cornell.edu/uscode/text/17/107): fair use.
  In [*Sega v. Accolade*](https://www.copyright.gov/fair-use/summaries/segaenters-accolade-9thcir1992.pdf)
  (9th Cir. 1992) and
  [*Sony v. Connectix*](https://www.copyright.gov/fair-use/summaries/sony-connectix-9thcir2000.pdf)
  (9th Cir. 2000), copying carried out during reverse engineering to reach
  unprotected functional elements was held to be fair use.
- [17 U.S.C. § 117](https://www.law.cornell.edu/uscode/text/17/117): the owner
  of a copy of a computer program may make certain adaptations and archival
  copies. Adaptations may not be transferred without the copyright owner's
  authorization.
- [17 U.S.C. § 1201(f)](https://www.law.cornell.edu/uscode/text/17/1201):
  reverse engineering for the interoperability of an independently created
  program.
- [Directive 2009/24/EC](https://eur-lex.europa.eu/eli/dir/2009/24/oj),
  Articles 5 and 6, on the lawful use and decompilation of computer programs in
  the European Union.

These references are provided for information. They are not legal advice, and
they do not guarantee that a particular use is lawful. The law differs between
countries, and you are responsible for complying with the law that applies to
you.

Rights holders with concerns about this repository are asked to open an issue.

## Credits

- [BelthasarProject](https://github.com/TemplarServant/BelthasarProject) and
  [CTViewer](https://github.com/GitExl/CTViewer), MIT license: format readers in
  `third_party/belthasar`, and the reference for several routines.
- [Adafruit GFX Library](https://github.com/adafruit/Adafruit-GFX-Library), BSD
  license: the letters of the damage numbers, place captions and staff names.
- [Misc Fixed 6x10](https://www.cl.cam.ac.uk/~mgk25/ucs-fonts.html), public domain:
  the menus' font.
- [MobiclipDecoder](https://github.com/Gericom/MobiclipDecoder): the video
  decoder fetched by the setup script and used during extraction.
- [mGBA](https://mgba.io/) and [Snes9x](https://www.snes9x.com/): emulators used
  for extraction and testing.
