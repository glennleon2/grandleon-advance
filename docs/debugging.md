# Native GBA debugging

For ordinary iteration, press **Start + Select** (mGBA: **Enter + Backspace**)
to open the [developer checkpoint menu](developer-checkpoints.md). Named scene
and battle presets share `data/checkpoints.json` with the Python fixtures.
Opening/cancelling freezes and resumes the current session; A loads a preset,
and Start restarts the last one. No battery-save slot is automatically written.

The tested environment is mGBA 0.10.5 Qt, the built-in BIOS replacement, software rendering and the pinned Arm GNU compiler. The ELF and symbol map describe the same linked program as the current cartridge. The ROM header is finalized without moving linked instructions; `tools/checks/test_header.py` guards that invariant.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/run-emulator.ps1 -Debug
& tools/bin/arm-none-eabi-gdb.exe "build/Grandleon Advance (USA).elf"
```

In GDB:

```text
target remote 127.0.0.1:2345
break debug_frame
continue
print g_world
x/32wx 0x02000000
info registers
```

The breakpoint executes after a complete frame has been presented. `g_world` contains the original event VM, mutable map planes, player and party trail. `g_debug` starts at the fixed address `0x02000000`, and exposes this version-1 mailbox of 32 little-endian words:

| Word / byte offset | Meaning |
| --- | --- |
| 0 / `0x00` | Magic `0x43544144` |
| 1 / `0x04` | Mailbox schema version, 1 |
| 2 / `0x08` | Input/simulation frame count |
| 3 / `0x0C` | Input override: 0 hardware, 1 constant mask, 2 mask pulsed once every eight simulation ticks |
| 4 / `0x10` | Active-high injected GBA key mask |
| 5 / `0x14` | Mode: field 0, dialogue 1, menu 2, map 3, paused 4, battle 5, title/demo 6, Battle Mode 7, startup naming 8, file selection 9, developer checkpoint menu 10 |
| 6, 7 / `0x18`, `0x1C` | Original global map foot X/Y, not screen coordinates |
| 8 / `0x20` | Selected party-slot index, input foundation only |
| 9 / `0x24` | Last action; enum in `src/core/game.h` |
| 10 / `0x28` | Successful movement-tick count |
| 11 / `0x2C` | Presented-frame count |
| 12 / `0x30` | Static EWRAM bytes including mailbox |
| 13 / `0x34` | Linked cartridge payload bytes, before padding |
| 14 / `0x38` | Failed suite count, test cartridge only |
| 15 / `0x3C` | ROM-derived art present |
| 16 / `0x40` | Displayed Mode4 menu page bit (0 or `0x10`); 0 on tile-mode field frames |
| 17 / `0x44` | Last update/render cost in emulated CPU cycles |
| 18 / `0x48` | Update/render start timer value |
| 19 / `0x4C` | Peak update/render cost since startup preparation |
| 20, 21 / `0x50`, `0x54` | Assertion count and first failing C line, test cartridge only |
| 22 / `0x58` | Test-complete signature `0x54455354`, test cartridge only |
| 23 / `0x5C` | IWRAM code bytes, playable cartridge |
| 24 / `0x60` | Debugger batch countdown; continue N frames before breaking |
| 25 / `0x64` | Current original scene ID |
| 26 / `0x68` | VM fault flag, opcode in bits8-15, actor in bits16-23 |
| 27 / `0x6C` | Pointer to `g_opening_debug[64]` |
| 28 / `0x70` | Player lock, dialogue active, choice, special modal: one byte each; dialogue byte bit 1 is set while the window opens or types a page |
| 29 / `0x74` | Fault script PC |
| 30 / `0x78` | Scene transition occurred this frame |
| 31 / `0x7C` | Executed original instruction count |

`g_opening_debug` records scene/story/flags, gold/party, plane, camera, player
actor, current dialogue, VM pointer and the first 32 actor positions. The VM
supports 64 actors; word17 reports the complete actor count. Its layout is in
`src/core/main.c`. `g_render_profile` (cycles) is: 0 map streaming, 1 whole
render, 2 actors/OAM, 3 text window; then 4 OAM entries used, 5 actor frames
resident in OBJ VRAM, 6 frames uploaded this frame, and 7 the original
brightness. `g_actor_profile` records the cost of each actor the last time it
was drawn. `g_video` is the register shadow the last VBlank applied (DISPCNT,
BG0-3CNT, scroll, BLDCNT, BLDALPHA, BLDY); scroll and BLDY are write-only in
hardware. See [rendering and performance](performance.md).

Startup exposes `g_boot_debug[16]`: word0 is `BOOT` (`0x544F4F42`), word1 is
phase (0 loader,1 music setup,2 title animation,3 Battle Mode,4 Crono naming,
5 gameplay,6 attract demo,7 New Game/file selection), word2 is total simulation ticks, word3 the title
animation tick, word4 its original graphics mode, word5 brightness, word6
script PC, word7 Active/Wait choice, word8 the native title-state pointer,
word9 the saved original configuration byte, word10/11 title logic and render
cycles, word12 VBlanks consumed, word13 the attract stream frame, word14 the
valid-file bitmask (bits0-2 are files1-3), and word15 the start-menu cursor
(0 New Game,1-3 files1-3,4 New Game+ when unlocked). Empty files remain visible
and selectable, but cannot be continued. Before
the field exists, scene word25 is `0xFFFF` and mode word5 is6; Battle Mode and
startup naming use modes7 and8; file selection uses mode9. Startup and the demo do not execute field
events; `g_world` is constructed when starting or continuing a game. The title and
demo advance from the VBlank clock, preserving music timing when a frame takes
longer. `g_attract_debug` holds the last demo decode's cycles (net of VBlank),
chunk-upload runs and raster segments. Interface and field rendering keep their
existing display paths.

Music state is in the separate symbol `g_audio_debug` (24 words; address in `build/Grandleon Advance (USA).sym`):

| Word | Meaning |
| --- | --- |
| 0 | Magic `0x4F445541` |
| 1 | Current song id (`0xFF` none); 2 playing-track mask; 3 sequencer ticks |
| 4, 5 | Last and peak audio mixing cost in cycles. Words 16, 17, 18, 23 give ticks, voice mixing, output conversion and note parsing. |
| 7 | Active voices; 15 keyed-track mask |
| 8, 9 | Left and right DMA buffers, each with three pages of 224 signed bytes. |
| 10 | DMA page number in the low byte and the committed page number in the next byte. Bit 16 marks the explicit page format; bit 17, a committed page that plays at half volume with samples of twice the level. |
| 11 | VBlank frames mixed; 12 soft-curved samples |
| 13 | Debugger sound test: write song id + 1; the next VBlank starts it, and the game's own sound requests are ignored until reset |
| 14 | Survey: output energy (sum of absolute samples) since the last debugger command |
| 19 | Last end-of-track record for music track 0: event, sequence offset << 8, tick << 24 |
| 20 | Survey: VBlanks an effect held its voices since the last debugger command |
| 21 | Survey: VBlank countdown; reaching zero calls `audio_survey_stop` (a breakpoint target) |
| 22 | Debugger command: `0xEF << 24 | command << 16 | byte 2 << 8 | byte 1`, e.g. `$18` effect, `$70` effect set |

`tools/checks/audio_capture.py` uses these to record the cartridge's real output to `build/audio/*.wav`.

For example, write 1 at `0x0200000C` and 18 at `0x02000010` to hold Right+B through the next frame. Clear the override word before returning control to the keyboard. This is developer instrumentation; normal play reads real GBA input.

`tools/checks/emulator_test.py` launches its own hidden mGBA process, speaks the GDB remote protocol, breaks once per frame, injects those masks, and reads resulting game RAM. All logic and graphics execute on the emulated ARM. The harness stops only the process it launched. Builds and automated replays share a lock so the ROM, assets and ELF symbols stay together. Port availability is checked without connecting to another debugger. The run snapshots its symbols and launch-time ROM hash; the report records whether that hash still matches the current file. A failed breakpoint wait captures registers and the mailbox to distinguish an ARM fault from an assertion failure.

The integration replay writes `build/previews/emulator-*.png`, including the
sleeping pose, bedroom, curtain states, downstairs, Truce and Fair entry. For
field frames it reads VRAM, OAM, palettes and `g_video`, and composes the
text BGs, OBJs, WIN0 scanline masking and alpha blending the way mGBA does, including OBJ priority
order. An `.oam.txt` listing beside each preview shows the OBJs. Mode4 menu
frames are read from the displayed page with the renderer's brightness, since
BLDY is write-only. JSON reports identify assertions,
emulator and observed RAM/timing values. The automated cartridge at
`build/tests/core-tests.gba` contains the original data needed by its tests.

Run the whole verification sequence with `python tools/verify.py` after building the game and its tests. Close other debugger sessions before running it. Close a playable ROM before rebuilding that same file; keep one current playable artifact.

For field changes, `python tools/checks/emulator_test.py --skip-title` takes ordinary
Start/confirm inputs through startup and still replays the complete house/Fair/
Telepod route. The default run watches the full title. `--capture-only` accepts
comma-separated checkpoint labels to limit PNG reads while keeping every
gameplay assertion; JSON checkpoints are always recorded.

`g_gate_debug[8]` records the standalone time tunnel: active flag, native state
pointer, stage frames, original counter, window selector, displayed radius,
next radius and brightness. `g_video.affine_window` is at byte 44 after the
stable debugger prefix and field-window pointer. It points to 161 rows of nine
32-bit words for DMA0, starting at BG2PA and ending at WIN0H/WIN1H.

The GDB preview compositor covers text backgrounds and ordinary field OBJs.
It deliberately skips affine raster PNGs. For real rendered pixels, run:

```powershell
python tools/checks/gba_route_test.py
```

The libretro frontend renders the current ROM in memory. The Windows x64
fixture DLL at `tools/oracle/mgba_libretro.dll` is mGBA revision `7a12d6d`
with the [Timer 0 patch](../tools/mgba-timer0.patch). Its SHA-256 is
`9d35d0cba9a664a9c203da154500625b73bde209e5b31fde07a9e3a0a3f4b078`.
The patch also keeps a DMA logging macro compatible with MSVC. The
nightly ZIP contains the original upstream DLL.

To rebuild the fixture, apply the patch to the
[upstream source archive](https://codeload.github.com/mgba-emu/mgba/tar.gz/7a12d6d).
Its SHA-256 is
`5cb77b7f45ce7cd4d6c1bc657daafd881ad3b68bee38c13dd479bfe774afffcb3`.
Configure the source with CMake's Visual Studio 2022 x64 generator,
`BUILD_LIBRETRO=ON`, `LIBMGBA_ONLY=ON`, `SKIP_LIBRARY=ON`, and SDL,
Qt, OpenGL and epoxy disabled. Build the Release `mgba_libretro` target
and install the resulting DLL at the fixture path.
Memory descriptors arrive after the first real core frame. Actual video is
copied from the video callback; reads of live VM/shadow-video memory can already
describe the next prepared update. Nonzero ordinary input calls add one neutral
update to flush their final movement into the returned snapshot; the report
counts those updates. Zero-input tunnel steps keep exact update counts.

`tools/checks/early_scene_test.py` uses explicitly prepared native FRAM files to
inspect isolated new locations. Its seed is an ordinary bedroom save; only
serialized entrance metadata and the storyline byte are changed, with the
journal checksum recomputed. Each fixture is mounted through the frontend's
battery-save API before boot, then Continue and ordinary buttons run the
original scene scripts. The tool never patches gameplay WRAM, actors, event
PCs or VRAM. Its report and `emulator-early-*.png` captures are separate from
the uninterrupted opening replay; they do not establish natural travel through
the canyon or the complete castle quest.

Audio captures share the same build/replay lock, symbol snapshot and launch-ROM
hash check. All replay tools stop only their own emulator. The full verification
script now runs both Qt debugger checks and the actual-video comparison.

Field frames use GBA tile mode: hardware BGs streamed from the original maps, hardware OBJ actors and an OBJ text window, with every register, OAM, palette and tile change applied at VBlank ([details](performance.md)). Full-screen menus use two Mode4 pages. Hot code is copied into IWRAM at boot. Frame measurements come from cascaded hardware timers and include DMA stalls, but exclude the subsequent VBlank wait and startup preparation. Music mixing runs in the VBlank interrupt (see [music](audio.md)), so it is outside the update/render span unless a frame overruns into a VBlank. The integration replay records frame costs and audio counters per checkpoint.

## Combat inspection

The battle, field and boot state words the tools read (`g_battle_debug`, `g_battle_trace`,
`g_battle_view`, `g_opening_debug`, `g_boot_debug[0..9]` and the scene words of `g_debug`)
are written only in a build with the developer menu. A `--no-debug-menu` build leaves them
out; it keeps the frame, sound and drawing counters.

`g_battle_debug[32]` is separate from the stable opening mailbox. Word0 is
`BATL` (`4C544142`),1 phase (0off,1intro,2running,3victory,4defeat,
5unsupported),2 render updates,3/4 PC/enemy actions,5 selected seat,6 menu,
7 target,8 action active,9 damage/heal popup,10 present mask,11/12/13
XP/gold/TP totals,14 unsupported instruction,15 RNG cursor. Words16..26
encode each combatant's HP in the low16 bits, ATB remaining in bits16..23,
and ATB phase in bits24..31. Word27 is pause,28 UI revision,29 state size,
30 last attacker/target/miss/critical bytes,31 cursor/choice count/message/
escaped bytes. Main and critical RNG cursors are separate inside the state.

The expanded opening replay imports `tools/checks/battle_route_test.py`. It uses
ordinary controller buttons and read-only memory inspection, recording
`build/battle-profile.json` even on failure. At libretro's visible-frame
boundary, the battle vector can describe the next prepared update while the
main mailbox still describes the previous one; a neutral update commits the
victory snapshot before gold/flag assertions. Held L+R uses physical `run`
frames to avoid the ordinary `tick` method's intentional neutral input flush.

The profile separates native update, renderer and music costs and checks
their observed sum against280896cycles. It also checks PPU/IRQ VBlank deltas,
with loading frames outside the active encounter reported separately. Source
65816 damage/item/growth fixtures run with
`python tools/checks/test_battle_math_rom.py`; that bounded host test executor is
never linked into the cartridge.

`g_battle_anim_debug[16]` records `ANIM` (`4D494E41`), kind, stage, elapsed
frame, attacker/victim slots, original assembly/facing/window, total strike
and completion counts, dying mask, active corpse slot/age, hurt mask and
per-update event bits (1strike,2complete,4critical visual beat).
`tools/checks/battle_route_test.py` reads it after every update.
The verified actual-video animation PNGs are preserved under
`build/previews/battle-video/`, with their launch-hash/profile reports, so a
later Qt compositor capture does not overwrite the original video evidence.

