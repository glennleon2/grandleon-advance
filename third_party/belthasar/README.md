# Reviewed asset codec subset

Source: [TemplarServant/BelthasarProject](https://github.com/TemplarServant/BelthasarProject/tree/9dcdf6261fa1b85ad282bfa82222350008633032), commit `9dcdf6261fa1b85ad282bfa82222350008633032` (October 20, 2026).

The imported `assets/maps.py`, `sprites.py`, `gfx.py`, `palettes.py`, `script.py`, and `text.py` were read before use. Their imports are Python standard-library modules and the local codec files. No installer, setup script, emulator core, generated ROM tables, ROM bytes, or upstream agent instructions are included or executed.

Local changes:

- `src/sequence/title_intro.c` adapts the pinned MIT title task machine and sequence interpreter from upstream `src/sequence/title_intro.c`; `src/sequence/title_intro.h` carries its native state. The local title rasterizer samples predecoded original graphics into a GBA RGB555 startup surface. Credits, general PPU/HDMA emulation and host display options are excluded. The original-ROM extractor and differential checkpoints are `tools/extract_boot_assets.py` and `tests/test_title.c`.
- Removed the upstream `ctlib.rom` dependency from maps, sprites, script, and text; extraction entry points verify the ROM first.
- Disabled their direct CLI ROM entry points.
- `maps.render_scene(..., out=None)` returns RGB pixels and geometry without writing a PNG.
- `lz.py` was rewritten around the reviewed CT LZ format with explicit input, output, segment, and back-reference bounds. It preserves overlapping copies and partial continuation semantics.
- `tools/extract_events.py` extracts untouched original opening event bytecode, object/function pointers, dictionary dialogue, movement tables, animation timings, and shop catalogues/prices into ignored local build outputs. Dialogue retains page breaks, choices, and substitution markers. The GBA interpreter executes original control flow; it faults on unsupported instructions.
- Opcode semantics in `src/event/event_vm.c` were checked against the pinned upstream `src/ct_vm.c`, `move.c`, and `menu.c`. Those large reference sources were read into ignored `build/reference/` only. New-game story seeds were checked against an unmodified original-ROM SNES9x baseline in ignored `build/oracle/`.

The upstream codec comments identify [CTViewer](https://github.com/GitExl/CTViewer) as their format/decoder basis and Michael Springer (Evil Peer) as the CT LZ reverse engineer. The applicable BelthasarProject MIT notice is in `LICENSE`; CTViewer's MIT notice is preserved in `LICENSE.CTViewer.txt`. Upstream provenance is also recorded in its [credits](https://github.com/TemplarServant/BelthasarProject/blob/9dcdf6261fa1b85ad282bfa82222350008633032/CREDITS.md).

Game assets are generated only from the user's local USA ROM into ignored `build/` directories. Neither license grants rights to Chrono Trigger's game content.

## Opening expansion

`tools/extract_opening_assets.py` builds on the reviewed codecs above. It retains
the original full-map coordinates, scroll masks, exit records, collision shapes,
planes, priorities, all animation actions, and original 8x12 dialogue font. Its
field renderer fixes the first prototype's mistaken treatment of rebased chip 0
as transparent: original chip word 0x0100 is valid graphic data.

The overworld renderer is implemented locally from the original ROM tables and
the pinned upstream `src/world/world.c` / `disasm/notes/ow_player_sprite.md` descriptions.
Unlike upstream `assets/overworld.py`'s approximation, it treats the decompressed
12,288-byte grid as two 96x64 layers, and the 4,096-byte metatile packet as two
256-definition banks. It renders the original BG2 base and BG1 structures without
invented grass/ocean fills. The exact definitions, grids and terrain properties
were compared byte-for-byte with an unmodified original-ROM SNES9x snapshot.

The miniature Crono graphics come from C6:FDF0 entry 0 (ROM 0x059A56). Its first
1,024 bytes, used by the original standing and walking frames, match live original
VRAM 0x2000..0x23FF. The original C3:E000 animation pointers and piece descriptors
provide the four facings, walking legs, offsets and durations. The original
world palette supplies its colors. No rescaled field sprite is needed.

GBA Mode4 shares one 256-color background palette between software sprites and
map pixels. The port reserves 240..255 for UI and keeps every opening actor color
exact. The northern Fair map requires 269 distinct background/actor colors before
adaptation; a deterministic weighted merge reduces rare background shades. In the
current extraction only 252 of 282,624 background pixels change, with squared
5-bit RGB error at most 5. The generated manifest records per-scene changes.
Other opening maps retain their exact original colors. Hardware OBJ rendering or
a palette chosen per visible camera window can remove this display limitation.

Both the full background bake and runtime blend tables perform color math in
native five-bit channels: add or subtract, halve when enabled, then clamp to
0..31. This follows the correction in the pinned `src/scene.c`, rather than the
older `assets/maps.py` RGB8 half-add path. Regression checks include bright
odd-channel sums and saturation before/after the half step.

`tools/checks/test_opening_assets.py` checks original bounds and transitions, native asset
sizes, palette/UI separation, every original opening actor palette, the miniature
sprite, and the independent original-core world memory comparison when those
local baseline snapshots are present.

## Music driver reference

`src/audio/audio.c` implements the original sequence semantics (events `$C4-$FF`, tempo, ties, loops, slides, modulation, fades) from the pinned upstream `src/sound/driver.c` and `disasm/notes/audio_song_data.md`, `audio_spc_driver.md`, `audio_song_selection.md` and `audio_commands.md`. These were read into ignored `build/reference/belthasar-audio/` only; no upstream file is vendored. ROM table locations used by `tools/extract_music.py` come from the same notes. They are re-checked at extraction time: the song count, the semitone table and the note-length table must match, and every header's end pointer and track pointer must fall inside its sequence.

## Native gate warp

`src/field/gate_warp.c` and `tools/extract_warp_assets.py` adapt the reviewed arithmetic
of pinned `src/seq_gwarp.c` (FD/DA00..EF22,F123) and its gate-warp dossier.
Copyright (c) 2026 The BelthasarProject contributors; MIT license preserved in
`LICENSE`. Source map, ray graphics, palettes, scales and windows are independently
checked against unmodified original-ROM captures. The renderer uses native GBA
affine backgrounds, OBJs and HBlank DMA; no upstream CPU/PPU emulator or 128 KiB
WRAM image is embedded. Full provenance and limits:`docs/gate-warp-design.md`.
