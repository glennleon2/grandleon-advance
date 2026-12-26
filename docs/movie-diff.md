# Movie differential replay

`tools/checks/movie_diff.py` checks a stretch of the game against the original by
playing one of the oracle library's controller movies on both machines and
comparing their game state, not their pixels.

Pixel or VRAM comparison does not work well for this port. The GBA shows a
240x160 crop of the 256x224 view with its own camera, packs tiles and palettes
differently, and draws some scenes (the Magus stage) on purpose in another
way. The port does keep the original memory layout for game state, however:
`EventVm.system` mirrors `$7E:0000-3FFF` (location words, control `$11F`,
battle `$117`, inventory `$2400`, party `$2980`, gold `$2C53`) and
`EventVm.global` mirrors `$7F:0000-01FF`. Those can be compared byte for byte.

## How a run works

1. The SNES oracle powers on with the movie's battery image (matched by the
   `# sram crc32` header against `build/reference-saves/oracle/saves`) and
   plays the movie's own title inputs, so the original loader restores the
   save.
2. At the first visible frame with field control, that WRAM becomes a native
   GBA save: location, `$0105-$0109`, `$01F8`, the 512 globals, the names from
   `$2C23` and `$7E:2000-2FFF`. The GBA loads it through its ordinary title
   Continue. Neither game's memory is written after this point.
3. Every movie frame is then given to both machines in lockstep. A boundary
   is the first visible frame after the SNES has held field control (no
   dialogue, no battle) for eight frames. If the GBA is not free by then it
   continues alone, pulsing A for dialogue and the battle menu, until it is
   free for eight frames in any scene.
4. At each boundary the scene, leader position (16-pixel tolerance), story
   counter, globals, inventory, gold and party are compared. Differences are
   written to `build/movie-diff/<movie>/report.json` with screenshots and
   savestates of both machines (`NNN-snes.state`, `NNN-gba.state`; the GBA
   state is valid only for the same build). `gba_free_early` gives the pacing
   difference: frames the GBA regained control before the SNES.

```powershell
python tools/checks/movie_diff.py build/oracle/movies/events-keepers-dome.ctm
```

`--trace FROM:TO` prints both machines' scene, leader position, control and
dialogue state every frame in that SNES frame range, to find the frame where
a divergence starts.

The movies are downloaded to `build/oracle/movies/` with the source revision
in `SOURCE_REVISION` (the library keeps them under `movies/` and
`movies/hand/`). `tools/snes_movie.py` reads the `.ctm` format and plays
a movie on the SNES oracle.

## Reading the result

The first divergence is the one to read. Later ones often follow from it.
A difference is a lead: the port's battle menus and dialogue timing are its
own, so the GBA's battles are fought with the default command and its choices
take the default answer. A movie that picks a non-default dialogue choice or
uses the field menu will diverge there without a port bug.

The method follows the trace-replay practice of other reimplementations
(record the original, replay the same inputs, report the first divergence)
and never forces the port's state back to the original's values, which would
hide bugs.

## Sound requests

The battle and field sound effects are compared as data, not by listening.
`snes_movie.start_oracle(movie, sound_trace=True)` redirects the original
driver's command entry C7:0004 through a stub in unused ROM (CD:FB00) that
logs every `$1E00-$1E03` command to `$7F:1880`; the ROM is patched in memory
only (`SnesOracle(patches=...)`). Developer cartridges keep the last 16
requests the frame loop forwards in `g_audio_trace` (`src/core/platform.h`).
Command `18`/`19` carry the effect id and pan.

## Tech traces

`tools/checks/tech_diff.py` compares `snes_tech_timing.py` and `port_tech_timing.py`
recordings: the 16 script track cursors and the units' feet every frame. The
first address where a track's path differs is where the interpreter went
another way. Both recordings must start from the same arrangement: the two
tools currently reach the Blue Imps from different spots, so area techs hit a
different number of enemies and target tracks differ for that reason alone.

## Tech sweeps

`tools/checks/snes_tech_sweep.py` records every action of a battle movie on the SNES
(default: `battle-tech-sweep-spekkio.ctm`, which casts each single, double and
triple tech of Lucca, Robo and Ayla against Spekkio). It keeps the action
record ($AE91 actor, $AE92 command, $AE93 id, $AE97 partner) and, per frame,
the 16 track cursors, the units' feet and the sound commands.

`tools/checks/tech_sweep_diff.py` then starts the port from the same save, anchored
at the last minute of free field control before the battle (field steps the
port's controls do not mirror, such as the End of Time party exchange, are
already in the save), replays the movie's field inputs, and chooses each
party action through the developer hook `g_battle_choice` (`src/battle/battle.c`),
which commits it with the menu's own `queue_choice`. Each port action is
compared with `tools/checks/tech_diff.py`: the path of every track (aligned on the
first shared address, ignoring a final cursor that rests on an end op), the
units' motion and the sound commands. `--rediff` recompares the saved port
traces without running the emulator.

The sweep aims each action at the SNES's own target ($AECB count, $AECC
seats) and casts items (command 3) through the Item menu. On the Spekkio
sweep and the Crono, Marle and Lucca sweep (`battle-tech-sweep.ctm`) every
party action runs the SNES script path with the same motion and sounds,
except where the dice differ (a hit on one machine and a miss on the
other). The remaining timing differences come from the SNES itself: during
heavy effects its battle loop skips about one frame in four, so a 32-frame
pause takes 43 real frames there (Crono's tech 7 closes 37 frames earlier
on the port). The port does not copy that slowdown.

## Found with it

- Scene 30 (execution chamber): the executioners stood upright after Lucca
  knocks them down. Their `AC 19` pose lies outside the sprite's action
  table, and the extractor kept only action-table frames. See the bug ledger.
- Scenes 333, 361, 411, 414, 416 and 418 faulted the event VM on entry
  (Ocean Palace): a counted wait in the entry hook was taken for a stall.
- Plain attacks had no sound: they used a native choreography instead of
  the weapon's ROM script.
- Op 18 (walk to a target) slid to 16 px beside the target. It now follows
  C1/4A71's cell route and stops when the target is one or two cells ahead.
- The engine's effect stop at the end of every action (C1/40D3, `18 FF`)
  was missing, so a looping effect could outlast its animation.
- After story 54 every checkpoint's 2300 A.D. world showed the recording
  globe's grid ($1F0, see developer checkpoints).
- Charm showed no result message and played no sound; the system message
  window (CD/01B3) was missing.
- Rock Throw's miss animation (the header's second track set) was missing.
- The op 18 walker took no diagonal steps.
- Effect-program techs started 20 frames late.
