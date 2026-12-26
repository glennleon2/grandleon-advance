# Gato's song attack

The source for enemy tech `0x10` is the unchanged USA cartridge, SHA256
`06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`.
The readable C reference supplied addresses; the track bytes, pose windows,
effect pixels and timing mechanisms below were checked against the cartridge.
No captured screen is used as a runtime sprite asset.

`tools/checks/gato_song_source.py` walks this one bounded program directly from the
ROM. `build/re/gato-song-program.json` records every instruction, operand and
original handler address. REA's complete path-based observations are retained
in `build/re/rea-gato-song-animation.json` and
`build/re/rea-gato-song-mover.json`. The first observation's straight-line
Rizin disassembly does not consistently retain M8 across separately selected
entries; its raw bytes and the executed leaves are the authority for widths.

## Source action and actor poses

The seven-byte enemy configuration at `CD:5596` is
`10 C8 00 0D 0F 0F 5B`. `CD:61F0[0x10]` selects `CD:9EDA`.
Its ordinary mask is `98F8`, loading **eight** tracks: caster0, primary
victim3, remaining victims4, and musical-note objects8..12. The second mask
`8000` selects a separate one-track alternative at `CD:9F8B`; that pointer
is not a ninth concurrent track.

The ordinary caster program waits for five note objects to initialize, then
sets rendezvous10. `72 0D` faces the live primary victim; it does not mean a
literal right-facing direction. Gato holds that resulting direction after
the attack. No source instruction restores his previous facing.

`02 06` selects action window `0x18`. Gato's E4 animation index87 gives
poses `0D,0E,0F,0E,0E` and raw dwells `15,15,15,5,5`, then zero.
There are five entries and a **55 logical-frame** cycle, including the
repeated last pose. Field-idle dwell remapping through `CC:FBCE` does not
apply to this action window. The zero dwell is the terminator; limiting
every action to four entries would cut off its final five frames.

The victim's `02 09` uses window `0x24`, a held flinch with one cell:
Marle left-facing is `5B`; Crono up/down-facing is `6E`. This differs from
the generic damage window `0x14`. The victim returns through `06 03`,
the first cell of idle window `0x0C`, before the damage number appears.
There is no `69` white-flash instruction and no `1E` strike subroutine in
this song. Applying a generic impact flash and hurt pose at the damage
marker would add behavior absent from its original program.

## Notes and motion

All five objects begin at Gato's feet plus `(9,-41)`, from `33 00`,
`3A 1E 09`, `3A 1F D7`, and `1A`. These are fixed arena-coordinate offsets,
not offsets rotated toward the victim. `73 00` inserts each object in
front of Gato in the original OAM ordering.

| Note slot | Angle | Explicit pause | Final synchronization |
| --- | --- | --- | --- |
| 0 | `00` | 0 | none |
| 1 | `E0` | 30 | none |
| 2 | `20` | 60 | increment rendezvous after hiding |
| 3 | `10` | 15 | none |
| 4 | `F0` | 60 | increment rendezvous after hiding |

`09` reads **both** original speed tables: phase step1 at `CC:F4BD` and
period2 at `CC:F5BD`. `85` supplies the polar angle; `A8 30` starts a
48-pass mover. The source service `CF:F61F` first tests the current
point's arena tile, then decrements the remaining count. A count that
reaches zero marks completion without moving. Otherwise the phase advances
by1 and the point is recomputed from its original birth point, using the
signed `C0:F900` sine and integer floor division by256. X uses angle+`40`;
Y uses the angle itself. It is not a cumulative rounded velocity.

The edge test precedes count consumption: Y tile0 or14, or X tile0 or15,
ends the mover early. In the genuine source sample, the `E0` note reaches
Y15 at phase42 and stops; the other notes reach phase47. Even the
horizontal note ends46 pixels from its birth point because the source
quarter-wave magnitude peaks at255. A generic 48-pixel linear slide gives
the wrong endpoint. Arena bounds are relative to the original staged
battle-camera origin, independent of the native GBA's cropped camera.

## Original effect art

The effect configuration loads source sheets `C8..CB` and `00..01`.
The cell packet at `D1:1ED6` contains three 16x16 cells, tile codes
`E6,E8,EA`. The extractor reconstructs them from `CF:A000` tile descriptors,
`CF:E000` palette-quadrant masks and the `D0:0000` planar pool, then packs
their original pixels into GBA tiles.

`CE:C280` contains records `00 F8 F8 06`, `01 F8 F8 06`,
`02 F8 F8 06`, `21 F8 F8 06`. The end-marked `21` still displays cell1:
the loop is **0,1,2,1**, each with six logical-frame dwell. Every cell is
centered at `(-8,-8)` from the mover point. Original OAM priority is3.

The palette record at `CD:F089` is `0E02`, writing indices9..11 with
`73FF,39CE,1CE7`. Opaque pixels use indices9,11,12. Index12 is inherited
from field OBJ row0; the genuine opening-route two-member sample holds
Marle's original `1C67` there. The extracted atlas default preserves that
verified color. This does not establish a general model of field palette
slot history for every possible solo/later-party entry.

## Timing validation and scope

`tools/checks/test_gato_song_animation_rom.py` passes seven source tests. In
addition to track/pose checks, its bounded CPU executes original65816
leaves for all eleven dwell timers, the paired speed-table reads,
visibility commands, literal rendezvous assignment, and the actual mover
edge/count/phase decisions. Neither the scratch CPU nor emulated SNES RAM
is included in the GBA game.

`tools/checks/snes_gato_animation_source_test.py` restores the genuine source
battle entry `build/oracle/gato-song-source-birth.state`, supplies neutral
controller frames, and reads original WRAM/OAM/VRAM/CGRAM. Its
`build/re/gato-song-source-detail.json` confirms every byte of all three
original VRAM cells against direct ROM extraction and all used palette
words against CGRAM. It never patches the source ROM or writes game
memory. The source state hash, core identity and input scope are retained
in that report.

The retained source sample runs309 PPU frames. Gato faces the victim at41,
first publishes his song pose at44, holds the first idle pose at243,
and posts damage244. The victim flinches at42 and returns to idle223.
Actual first note OAM and first absent OAM are:

| Note slot | First visible | First absent |
| --- | --- | --- |
| 0 | 45 | 143 |
| 1 | 78 | 166 |
| 2 | 107 | 204 |
| 3 | 63 | 160 |
| 4 | 110 | 207 |

Original script draw flags become true several frames before visible
OAM. The pose upload arbiter and occasional extra PPU frame spent by the
source CPU also separate measured PPU intervals from raw logical dwells.
The native compact action retains these staged beats and original raw
pose/mover laws; it does not reproduce the global eleven-combatant SNES
upload arbiter or arbitrary CD/CE action bytecode. The same action must
still resolve damage once, clear every note at completion, and release
its effect tiles when field control returns.

The native battle crop also accounts for Gato's complete55-pixel head and
all three singing cells. Enemy idle movement can change the formation after
entry, so the crop is checked against live bounds instead of assuming the
entry camera will fit every later action. Party feet remain above the HUD.
This changes only the GBA camera: the original feet, note motion and source
arena edge tests keep their coordinates. The shorter GBA viewport can still
clip a note as it travels beyond that viewport; it does not end its mover.

The current native regression passes3,650 checks, including the subsequent
Marle crossbow palette handoff. All468 sampled combat updates advance in
one PPU frame; the measured peak including audio is204,762 of280,896 cycles,
with no overruns. The tested cartridge hash and report index are retained
in `build/re/animations-verified-20261025.json`.
