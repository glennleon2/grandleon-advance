# Translating SNES-addressed memory into native state

Several parts of the cartridge still keep original work-RAM bytes at their
original addresses, and whole original ROM banks beside them. Code that reads
`system[0x2980 + i]` or `rd(0x1BA6)` is correct, but it holds RAM for bytes
nothing reaches, hides what a value means, and makes the compiler load every
field through a byte address. This document lists what is left, in the order
worth doing, and gives the steps for translating one piece.

`python tools/checks/snes_memory_census.py` prints the current state: every page of
each mirror that C code or a field event operand reaches. Run it before
starting and after finishing a piece; `--out` writes the full list as JSON.
`python tools/world_script_walk.py` does the same for the overworld object
scripts: the addresses, native routines and bank C2 bytes they reach.

## Done: the overworld engine

`WorldAmbient.ram`, 5,632 bytes mirroring `$0000-$02FF` and `$0900-$1BFF`, is
gone. It is the worked example for the steps below.

- Every register the engine uses has a name in `src/world/world_registers.h`
  (`OW_EPOCH_FLAGS`, `OW_BG3_SCROLL_X`), with its address and meaning. The 570
  literal addresses in `src/world/world_ambient.c` and `src/world/world_vehicle.inc` use
  the names. The rename alone left the cartridge byte for byte the same.
- The registers live in four blocks of `WorldAmbient`: the direct page, the
  location bytes, the party and vehicle bytes, and `WorldEngineBlock` (palette
  staging, object records, globals; contiguous, as in the original, so one
  range test finds any of it). `world_ambient_register` resolves an address a
  script names; a literal address folds to the field. The 448 bytes between
  the blocks belonged to parts of C2 the port does not run: the script walk
  finds no operand there, and no replay reached one.
- The 512-byte RAM copy of each era's property blocks is gone. Op 07 writes
  map layers 1 and 2 only, so the blocks are read from the cartridge.
- `ct_world_native_bank` holds `C2:2E00-6FFF` instead of the whole bank. The
  scripts and tables the engine reads are 668 bytes inside it, and
  `tools/extract_world_ambient.py` refuses to write the array if the walk
  finds a read outside.

Measured on the linked cartridge: EWRAM 960 bytes smaller, the cartridge
44,576 bytes smaller. The logic tick's median cost is unchanged within 1%
(opening 23,175 to 23,321 cycles; Epoch flight 30,420 to 30,432; Dactyl
flight 31,472 to 30,291).

What is still address-indexed there, and why: the object scripts are ROM data
and name registers by address, so the direct page and the blocks stay byte
arrays that an address can reach. `src/world/world_vehicle.inc` is still a
line-by-line translation of the C2 vehicle routines over those registers. Its
registers now have names, which is the precondition for rewriting a routine
as ordinary C: do that a routine at a time, with the replay below.

## Done: names for the story bytes and save variables

`src/core/story_state.h` names every byte of `EventVm.global` that C code reads or
writes by a fixed number (`STORY_CHAPTER`, `STORY_PARTY_LOCKS`), the bits and
chapter values it tests, and the bytes of the saved block that the menus, shops
and battles share (`SAVED_PARTY`, `SAVED_ITEM_IDS`, `SAVED_GOLD`). Each name
carries the scenes or the ROM routine that show its meaning. `STORY_BYTE_19A`
keeps its address in its name because its bits serve unrelated scenes.

- The arrays stay byte arrays. The field scripts address them by number, so a
  name is an index, and nothing moved.
- The rename changes no code or data: the cartridge and the unit cartridge,
  linked without debug sections, are byte for byte the same before and after.
  With `-g3` the two links differ in the order of the linker's interworking
  stubs, because the linker sorts them by section number and a new header adds
  debug sections. Compare a rename with `-g0`.
- Still numbered: the display and engine bytes at `$0100-$01FF`, the port's own
  bytes from `$2E00` that have names in their subsystem headers, a few single
  bytes of the character sheets, and `src/render/render_stage.inc`.

## What is left

### RAM images

| Mirror | Original range | Bytes held | Reached | Owner |
| --- | --- | --- | --- | --- |
| `EventVm.system` | `$7E:0000-$2FFF`, then private scratch to `0x3FFF` | 16,384 | 35 of 64 pages | `src/event/event_vm.h` |
| `EventVm.global`, `.local` | `$7F:0000-$03FF` | 1,024 | story flags and locals, by design | `src/event/event_vm.h` |
| `WorldAmbient` blocks | `$0000-$00FF`, `$0100-$010F`, `$0270-$02BF`, `$0920-$1BFF` | 5,184 | named registers, see above | `src/world/world_ambient.h` |
| Sequence `low` | `$0000-$FFFF` | 65,536, borrowed over `g_world` | whole image | `src/sequence/sequence_core.h` |

- `EventVm.system` is reached three ways: by C with a literal address (about
  600 sites in 20 files), by the event opcodes 48-4E with a 24-bit operand
  (`memory()` in `src/event/event_vm.c`, regions in `data/event-memory.json`), and by
  the save code, which writes `system + 0x2000` for 4,096 bytes as one block.
  Pages `$0600-$0AFF`, `$0E00`, `$1200-$15FF`, `$1F00`, `$2B00`, `$2D00-$2E00`
  and most of the scratch above `0x3200` are never reached. The per-actor
  arrays between `$0F00` and `$1C81` use 128 bytes of each 256-byte page.
- The overworld engine keeps a second copy of bytes `EventVm.system` also
  holds: the location at `$0100-$0104`, the vehicle bytes at `$027E-$02AD`
  (copied in by `world_ambient_vehicle_load` and back by `_store`) and the
  story mirrors at `$1BA6-$1BB6` (copied back in `src/world/world.c`). Binding
  these to their owner removes the copies.
- The sequence hosts (race, ending, Lavos fall) run translated C3 code over a
  64 KiB image laid over `g_world` (`sequence_host.c`: `low = (uint8_t *)w`).
  `EventVm.system` is the first field of `WorldState`, so the first 16 KiB of
  that image is the field's own low RAM, and `restore_field` copies the first
  8,192 bytes back. Any change to where `system` lives or how it is laid out
  must keep this handoff working, or replace it with named fields first.

### ROM images

| Array | Original bank | Bytes | Read for |
| --- | --- | --- | --- |
| `ct_world_native_bank` | C2:2E00-6FFF | 16,896 | vehicle scripts from `$31A8`, box and gauge tables to `$6CC0`; 668 bytes are read |
| `ct_battle_bank_cc` | CC | 65,536 | stat, item, tech and AI tables (`src/battle/battle_data.h` names most) |
| `ct_battle_bank_cd`, `_ce` | CD, CE | 131,072 | animation scripts and their tables |
| `ct_battle_bank_cf`, `_d1` | CF, D1 | 131,072 | effect graphics tables and effect programs |
| `ct_battle_e4_animation`, `_records` | E4:2600-D05F, E4:F600-FFFF | 43,616 | pose and dwell rows with their pointer words; the enemy sprite records |
| `ct_sequence_rom_pages`, `ct_sequence_overlay` | C3 and others | page list | translated sequence code's data |

Bank D0 is not stored: nothing in the cartridge reads it. Bank E4 is
stored as the two spans it is read in; `tools/extract_battle_assets.py`
proves every address its pose readers can form lies in the first (see
[ROM storage](rom-size.md#battle-banks-d0-and-e4)).

A whole bank is stored where a few tables and scripts are read. Each can be
cut to the spans that are read once those reads go through named tables
instead of `bank[address]`. The C2 bank was cut to a quarter this way; storing
only its 668 read bytes needs the vehicle tables named first.

## Order of work

1. **The vehicle routines in `src/world/world_vehicle.inc`.** Rewrite one routine
   at a time as ordinary C over the named registers, and bind the bytes it
   shares with `EventVm.system` to that owner. Then name the C2 tables
   (`native_word(0x4899 + dir * 4)` becomes a table) so the extractor can store
   the reachable scripts and those tables only.
2. **The direct page.** Scripts name about 50 of its 256 bytes. Give the
   display shadows fields and keep a small temporaries block.
3. **`EventVm.system` per-actor arrays (`$0F00-$1C81`).** Most duplicate
   `EventActor` fields. Give each a field or drop it, and add a region to
   `data/event-memory.json` for the few bytes scripts read literally.
4. **`EventVm.system` party and inventory (`$2400-$2FFF`).** The largest named
   block. It is the save payload, so the save format changes with it; keep a
   reader for the existing payload.
5. **The rest of `EventVm.system`,** then shrink the array to the private
   scratch it still needs.
6. **Battle banks,** a table at a time, starting with `ct_battle_bank_cc`
   whose tables `src/battle/battle_data.h` already names.
7. **The sequence image.** It is the only mirror that costs no RAM of its own,
   so it comes last; each sequence is replaced whole by native logic, as the
   Lavos fall display was.

## Translating one piece

1. **Census.** Run `tools/checks/snes_memory_census.py`. For the piece you chose,
   list every address: the literal ones the tool prints, the indexed ones
   (`system[0x1100 + o * 2]`), and the ones scripts name. For field events,
   `tools/checks/event_audit.py` reports each literal operand with its region; for the
   overworld scripts, walk the script from its entry with the op lengths in
   `op()` of `src/world/world_ambient_ops.inc`.
2. **Name each byte from the ROM.** Find the routine that writes it (REA or
   the Ghidra SNES project, see `docs/reverse-engineering.md`), and confirm
   the meaning on the oracle with a WRAM watch. The name states what the value
   is (`boarding_state`, not `byte_027C`). Keep the address in the field's
   comment: `uint8_t boarding_state; /* $027C */`.
3. **Give it an owner.** A value that another native structure already holds
   (an actor's position, the party order, the camera) is deleted, not copied:
   point the readers at the owner. A value with no owner becomes a field of
   the subsystem's state structure, with its natural type (`int16_t` for a
   position, not two bytes).
4. **Keep script operands working.** A script that names the address still
   has to reach the field. Add the address to the subsystem's region table
   (`data/event-memory.json` for field events) so the interpreter resolves it
   to the field. An address no script names needs no entry. Never widen a
   region to cover a neighbour "in case": an unmapped access must stay a fault
   (`memory_fault`, `WorldAmbient.skipped`).
5. **Rewrite the C sites** to the field. Do this with exact replacements a
   file at a time.
6. **Remove the bytes.** Shrink or delete the mirror range and let
   `_Static_assert`s on the structure size record the new figure.
7. **Persisted bytes.** If the range is saved (`src/core/save.c`,
   `CT_SAVE_SYSTEM_OFFSET`), write the fields into the payload in the old
   order, or add a payload version and keep reading the old one.
8. **Verify.**
   - A rename is proved by the cartridge: build before and after and compare
     the files byte for byte. Do the rename alone, before any layout change.
   - A layout change is proved by replay. `tools/checks/world_engine_replay.py`
     plays every world-map checkpoint with a seeded input stream and hashes
     each presented frame; `--compare` reports the first frame that differs.
     Inputs follow the game's own update counter, so a cartridge that runs
     at a different speed still sees the same inputs. One scanline may
     differ on the frame a field scene loads (a register write lands on
     another line when timing moves); a difference that persists is a bug.
     Write the same kind of replay for the subsystem you change.
   - A replay proves nothing where presentation advances per drawn frame
     rather than per update, as on the Magus stage: two builds of different
     speed then differ from the first late frame. Check the replay reached
     what it claims to test (it cannot walk a checkpoint that runs its own
     input steps), and for such code compare the output against a reference
     implementation inside a self-check build (docs/battle-stage.md,
     "Proving a stage change").
   - Build the cartridge and the unit cartridge, run `tools/checks/emulator_test.py
     --unit` and `tools/checks/debug_menu_route_test.py`.
   - Check the stack: `tools/checks/stage_pacing.py` reports the application
     stack's low-water mark. A new out-of-line helper deepens it.
   - State diff against the SNES for the subsystem: `tools/checks/movie_diff.py` for
     field events, `tools/checks/battle_trace.py --check` for battles, the object
     probe in `docs/world-ambient.md` for the overworld.
   - Frame diff: the checkpoint replay's captured frames must equal those of a
     cartridge built before the change.
9. **Record** the bytes of RAM and ROM before and after in `docs/rom-size.md`
   and update the tables above.

## Rules that keep a translation honest

- The ROM decides the meaning. Reference code names are a lead only.
- One piece per change, with a build and replay that pass before the next.
- A translated field is never also kept in the mirror. Two copies drift.
- Hot paths read fields directly. Do not put a lookup table between the
  per-frame object pass and its own state.
- The Magus stage keeps its own rules (`AGENTS.md`); nothing here applies to
  correcting it.
