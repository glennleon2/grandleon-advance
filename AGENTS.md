# Instructions for all agents

These apply to every agent working in this repository, whatever the tool.

## The SNES ROM is the source of truth

The original SNES ROM decides the game's rules, values, timing and staging. Verify
them in the ROM; reference code is only a lead. DS conventions apply to presentation
only.

Native battle scheduling may approximate incidental SNES CPU stalls, graphics
preparation and interrupt/upload delays at a reasonable GBA CPU cost. These
need not match refresh for refresh. Preserve programmed waits, movement rules,
AI decisions, event order and staging. A timing-only comparison failure does
not justify recreating source hardware slowdowns or blocking a gameplay fix.
Keep the measured differences visible and verify GBA frame performance.

The dialogue translation is an intentional presentation divergence: use the
English DS script with the source-keyed restorations in
`data/dialogue-restorations.json`, including the exact item name `Toma's Saké`.
The element label remains `Light`, as in the DS release.
Keep renameable characters as runtime name tokens. Do not restore the SNES
wording or remove the restorations during accuracy work. See DIV-005 in
`docs/source-divergences.md` and `docs/ds-story-dialogue.md` for scope and evidence.

**The one exception is the Magus fight (scene 172, the stage in `src/battle/battle_stage.c`).**
This fight does not have to match the ROM in mechanics. It is deliberately redesigned
as an HD-2D style fight, and its staging, camera,
positions and rules may depart from the SNES when the user asks. For this fight:

- Do not "correct" it back to the ROM, and do not report differences as bugs.
- Do not extend the exception to any other fight or scene, except as follows.
- Keep using the original room art where it can serve. See `docs/battle-stage.md`.

The Dream Devourer's scene (592), both its fight and the scenes around it, is shown
on the same stage code. There the exception covers staging and camera only: its
rules, AI, timing, positions and music stay those of the DS game.

The Lavos fight of 1999 A.D. is shown on the same stage code in all three of its rooms:
the shell (467), the inner body (475) and the core (479). There too the exception covers
staging and camera only; rules, AI, timing, effects, colours and music follow the ROM. The
Ocean Palace's fight in scene 467 is not part of it and stays the flat room.

## Code style, structure and linting

These rules apply to code written or edited from now on. Older code is brought
in line when it is touched for another reason, not in bulk rewrites.

### Comments and history

- Code and comments describe the program: what it does, why, and which ROM
  address or original routine it follows. Nothing else belongs in them.
- Never mention a conversation, a request, a person asking, an agent, a
  session, a tool that wrote the code, or these instruction files. Write
  "the stage opens on the wide shot", not "the user chose the wide shot".
- No dated diary notes in code ("2026-10-07: measured ..."). Measurements and
  history go in `docs/`, stated as facts about the program.
- The same holds for generated files, manifests, test names and messages.

### Readable C (pokeemerald is the model)

- One statement per line, four-space indentation, a space around binary
  operators and after commas, braces on every multi-line body.
- Names say what a thing is: `scene_entry_cost`, not `sec`. Constants are
  named `enum` values or `#define`s, not bare numbers; a ROM address in a
  comment is the exception.
- Functions are short enough to read in one screen. Split a long function at
  its natural steps and give each step a name.
- Every non-static function has a prototype in a header with a one-line
  contract. Everything else is `static`.
- Hot-path attributes (`IWRAM`, `STAGE_HOT`, `optimize("O2")`) stay on the
  function they were measured on. Do not add or remove one without measuring.

### Don't repeat yourself

- One implementation per job. Before writing a helper, search for the
  existing one (codecs in `src/storage/`, copies in `src/core/platform.c`,
  packers in `tools/pack_*.py`, C-array parsing in `tools/c_source.py`, ARM test
  programs in `tools/checks/arm_program.py`).
- SNES scenes and DS bonus scenes share one scene format, one loader and one
  renderer path. A new scene source feeds those; it does not get its own.
- A special case needs a reason that is specific to it, stated in a comment.
  The Magus fight is the standing example.

### File organisation

- `src/` has one folder per area: `core` (start-up, frame loop, platform,
  saves), `event`, `field`, `world`, `battle`, `menu`, `render`, `sequence`
  (cutscenes), `movie`, `audio`, `storage` and `bonus` (DS rooms, Arena).
- `tools/` holds what a build runs; `tools/checks/` holds tests and
  measurements. `tools/cartridge.py` lists every source file, its flags and the
  cartridge definitions; `tools/asset_build.py` lists the extraction steps with
  the files each one reads and writes.
- One subsystem per file, named for the subsystem. A file past roughly 1,500
  lines is due for a split along its section headers.
- The renderer is one translation unit, because its sections share static
  state and IWRAM placement: `src/render/render.c` (field layers, actors, battle
  effects, the frame) includes `src/render/render_*.inc` (world ambient, dialogue
  window, battle HUD, menu pages, boss stage) and `src/render/field_rgb.inc`. New
  renderer code goes in the section it belongs to, or in a new `.inc`.
  Turning a section into its own `.c` file needs its shared statics given
  an owner and a header first.
- `src/battle/battle.c`, `src/event/event_vm.c`, `src/world/world.c`,
  `src/world/world_ambient.c`, `src/battle/battle_script.c` and
  `src/audio/audio.c` are split the same way, for the same reason: each
  includes its sections as `.inc` files beside it, in the order they had.
- Moving code between files is done alone, with a build that proves the
  cartridge bytes did not change.
- Generated C lives in `build/generated/` and is never edited by hand; change
  the tool that writes it.
- New extraction steps are added to `tools/asset_build.py` with their inputs and
  outputs, and described in `docs/`.

### Cartridge and RAM budget

The cartridge limit is 32 MiB and EWRAM and IWRAM are nearly full, so storage
decisions are part of every change. See `docs/rom-size.md` and
`docs/console-memory-techniques.md`.

- Store reusable source data once and refer to it: shared tile dictionaries,
  shared arrays, metatiles. Do not store a prepared copy per scene.
- Cold data that is copied into RAM anyway is stored as a
  `src/storage/storage_packet.h` packet and expanded into the buffer that already
  exists. Do not add a buffer to hold expanded data. Data bound for
  word-aligned RAM uses the word packet, which the IWRAM expander reads.
- Work done on every scene entry is measured in `g_scene_load_profile`. A
  change that adds to it removes at least as much elsewhere on that path, or
  records why it could not.
- Data read while drawing or mixing a frame stays directly readable. Never
  decompress inside a frame's hot path.
- A packer may only rewrite an array when nothing else refers to it. The
  extractors alias identical arrays, so check every reference, not the name.
- Audio samples and sequences are never requantised, resampled or trimmed to
  save space.
- Code that runs every frame and is slow from the cartridge goes in IWRAM or
  one of the `gba.ld` overlay banks. Choose the frame's bank before loading
  one (`platform_frame_bank`), so a frame copies at most one bank.
- Any storage change records its measured bytes and its measured frame or
  load cost in `docs/`, and proves the result lossless on the cartridge.

### Linting and verification

- C must build with the flags in `tools/cartridge.py` (`-Wall -Wextra -Werror`) and
  is formatted with clang-format (`.clang-format`).
  New code should also be clean under `-Wshadow -Wmissing-prototypes`.
- Python must pass `python -m ruff check` and `python -m ruff format --check`
  (configuration in `ruff.toml`).
  Do not remove an import another tool re-imports; mark it `# noqa: F401`
  with the reason.
- Files use LF line endings (`.gitattributes`).
- Before reporting work as done: build the cartridge and its tests
  (`python tools/build.py`, then `python tools/build.py --tests`) and run
  `python tools/verify.py`, which runs the source comparisons, the ARM unit
  cartridges and the checkpoint replay. For a storage or renderer change, also
  compare the replay's captured frames with a build from before the change;
  they must be identical.
