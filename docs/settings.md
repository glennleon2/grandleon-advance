# Settings

Start opens the field menu; **Settings** sits under **Save**. Up/Down choose an
option and Left/Right change it at once. B returns. The screen is drawn in the
chosen window colour, so Window Color previews itself. The footer holds
only the highlighted option's help, one centred line of the menu font
(`field_footer_line`).

## Storage

Every option lives where the original Config menu keeps it, in the persistent
system block that each save file already carries. No new save format is needed.

| Byte | Bits | Option | Values (as listed) |
| --- | --- | --- | --- |
| `$2990` | 0-2 | Battle Speed | 1-8 (stored 0-7; 1 is fastest) |
| `$2990` | 3 | Sound | Stereo (0) / Mono (1) |
| `$2990` | 4 | Auto-run | Off (default) / On. Hold B to reverse the field movement speed. |
| `$2990` | 5 | Menu Cursor memory | Off / On |
| `$2990` | 6 | Battle Mode | Active (1) / Wait (0) |
| `$2990` | 7 | Tech/Item Info | Off / On |
| `$2991` | 0-2 | Window Color | 1-8 |
| `$2991` | 3-5 | Battle Messages (speed) | 1-8 |
| `$2991` | 6 | Battle Cursor memory | Off / On |
| `$2991` | 7 | Tech/Item Cursor memory | Off / On |
| `$2992` | 0-1 | Battle Gauge | On (1; a stored 2 also reads On) / Off (0) |
| `$2992` | 2 | Enable 3D Bosses (GBA addition) | On (0) / Off (1) |
| `$2992` | 3 | Translation of dialogue, item, tech and enemy names | DS (0) / SNES (1) |
| `$2992` | 4-5 | Text Speed (GBA addition) | Normal 0, Fast 1, Instant 2, Slow 3 |
| `$2992` | 6 | Portraits (GBA addition) | On (0) / Off (1) |
| `$2992` | 7 | Settings has changed an option (GBA addition) | not shown |

New Game sets the original values `$2990=$C4` (`$84` for Wait), `$2991=$A0`,
`$2992=$01`. Files saved before the port stored `$2991/$2992` have both at zero
and load with those defaults (`settings_loaded`). `$2992` alone is not enough to
tell: Battle Gauge Off with Text Speed Normal leaves it zero too, and such files
used to lose their window colour, message speed and gauge choice when loaded. Bit 7
keeps a file with every option at its zero value from looking like an old one. `src/menu/settings.c` owns the layout; `tests/test_settings.c` checks it.

## What each option does

- **Battle Mode, Battle Speed**: as before (`docs/battle-runtime.md`); speed
  applies from the next battle, as on the SNES.
- **Battle Messages**: each victory message stays `47 + 32 x stored value`
  frames (175 at the default 5); A still closes it early and the next
  opens 20 frames later. Measured on the original canyon fight at all eight
  values; other battle messages arrive with later combat work.
- **Battle Gauge**: On shows each panel's ATB gauge; Off hides the gauge
  (frame, trough and fill), and the ready member's flashing gold rim alone
  shows whose turn it is. The original's 1 and 2 only moved the SNES name
  column, which the DS-style panels do not have, so both read as On; Off is
  the original's 0. Applies from the next battle.
- **Text Speed**: not an SNES option (the original always types one character
  a frame). Slow types every other frame, Normal is the SNES rate, Fast two a
  frame, Instant the whole page.
- **Portraits**: not an SNES option. The speaker's face in a dialogue window as wide
  as the screen ([dialogue-portraits.md](dialogue-portraits.md)). Off, the window is
  192 pixels wide and has no face.
- **Enable 3D Bosses**: On by default, including older saves. The help reads
  "Key boss fights are in pseudo-3D." Off uses the regular Magus, Dream Devourer
  and Lavos battles. Magus also uses the regular transition, palette services,
  effect timing and battle framing. Left/Right or A toggles the option. The
  fourteenth row scrolls into the existing twelve-row list. Each file saves it
  in the unused bit 2 of `$2992`; no save-version change is needed.
- **Auto-run** defaults to Off. A or Left/Right toggles the field speed.
  Holding B reverses that choice for manual field movement only. Button
  prompts, vehicles, scripted walks and the overworld retain their own rules.
- **Translation** selects the item, tech and enemy names as well as the story.
  SNES uses the expanded CC table names, Masa, Mune, Masamune and Mastermune.
  The Theater uses the selected file's setting for the second ending caption.
- **Sound**: Mono centres every voice in the mixer, as the driver's mono mode
  does.
- **Window Color**: the eight original window styles. The dialogue window, the
  menu screens and the battle HUD all use the chosen one.
- **Battle Cursor / Tech/Item Cursor**: per character, across battles: an
  opened action menu starts on the member's last command, and the Tech and
  Item lists on their last row. Off, they start at the top.
- **Menu Cursor**: keeps the field menu and Settings cursors between visits.
- **Tech/Item Info** (the original Skill/Item Info): while a Tech or Item list
  is open, the highlighted entry's original description shows in a window at
  the top, wrapped onto two lines when long. The texts are the original
  dictionary-coded strings behind CC-bank pointer tables indexed by item ID
  (`CC:2EB1`, loaded by the menu at `C2:F317`) and tech ID (`CC:3A09`,
  loaded at `C2:BE63` and by the battle window at `CD:0322`), extracted by
  `tools/extract_battle_assets.py` (e.g. Tonic: "Restores 50 HP", Cyclone:
  "Spin-cut nearby enemies").

Not offered: **Control Pad** (the GBA mapping follows the project's control
guide).

## Evidence

The original Config screen was driven in the SNES oracle from
`bedroom-free.state` (X, the fourth menu icon). Changing each option and
diffing WRAM after leaving the menu gave the bit layout above; the menu edits a
working copy and commits on exit. `CC:E391` reads `$2992` as an index into
`CC:FBC5` {0, 2, 1} for battle variable `$9F20`, which the battle-window
routines at `C1:02AD-08EC` test.

The canyon menu is locked, so a scratch run wrote `$2992` and `$2991` directly
(equivalent to choosing the option) to observe the gauge layouts and time the
victory messages. Those runs are not project evidence tooling, which stays
read-only.

The window colours are 20 tiles each at `FF:9E10 + 0x280 * n` with colours at
`FF:B210 + 0x10 * n` (`gba_video.menu_art`). The field dialogue window is those
tiles brightened by colour math: +8 RGB5 on the window's first line, one step
less every 5 lines. Rebuilt that way, 782 of 800 sampled edge pixels of the
original Mother dialogue window match exactly; the rest are the speaker's text.
The GBA window is 40 lines, so the ramp is compressed to +8 at the top and
-3 at the bottom (`gba_video.WINDOW_RAMP_END`) rather than cut off after its
first half; the bottom stays lighter than the original's black. The ramp is
baked in and each half of the canvas gets 12 colours. Colours whose
decorative line sits inside the outer edge are composed larger and cropped
(`gba_video.WINDOW_CROPS`) so every border lies on the edge; colour 1, the
SNES default, keeps its original bevel.

Window 7's original frame is the deepest of the eight: six pixels on the
left, ending in a faint blue rectangle inside the border, against five for
window 1 and one to three for the others. The port draws it two pixels deep
by leaving out the other lines of the frame (`gba_video.WINDOW_CUTS`). The
light line, the shade beside it and the corner notches are the original
pixels, and every window that uses the style is composed from the same frame.
