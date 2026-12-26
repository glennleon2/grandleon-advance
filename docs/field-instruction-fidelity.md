# Field instruction and battle correction evidence

The source is the USA SNES ROM, SHA-256
`06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`.
Reference code is used for navigation; the instruction fixtures execute the
original 65816 handlers. REA disassembly is retained in `build/re/` as
`rea-port-event-semantics.json`, `rea-port-yields-transitions.json`,
`rea-port-dispatch-masks.json`, `rea-port-transition-fade.json` and
`rea-battle-wall-plane.json`.

## Restored script semantics

| Instruction family | Correction |
| --- | --- |
| Result loads, `19` / `1C` | Load a word into the actor result at `$7F0A80 + object*2`. `1C` reads a global word using a two-byte address operand and consumes three bytes. `1A` still compares the low result byte, as the ROM does. |
| Facing, `0F` / `17` / `1B` / `1D`, target variants and `A6`–`A9` | Reset the target's animation timer and end the current actor visit. Init dispatch keeps its existing no-yield convention. Invalid target handling retains the source gate. |
| Bit operations, `63`–`66` | Preserve the source mask-table index. Local operations use the full byte; global operations use the low nibble. Indexing beyond `$00FFFF` reaches the low WRAM mirror. |
| Byte right shift, `6F` | Count zero traverses the full byte counter cycle and produces zero; the adjacent high byte survives. |
| Faded destination, `E0` / `E2` | Publish the destination and source fade latch, park on the instruction, and use the existing field exit fade before loading the destination. Scene entry clears the completed fade latch so repeated rest/return transitions rearm correctly. |

The high result byte occupies existing actor padding: `EventActor` remains 48
bytes. The generic memory mapper accesses those same result bytes rather than
maintaining another array. The mask lookup stores the original 224-byte ROM
suffix once and reads the existing system buffer for the mirror. The DS script
translation and source-keyed restorations are unchanged.

## Lab 16 walls

Map property 1 bit 7 is a separate battle-wall plane. It was discarded during
extraction while property 2 bit 7, the ordinary mover-solid plane, survived.
CC:E49F combines these into `$7BFD` bits 7 and 6; C1:2926 tests them separately.
The extractor now retains the wall flag in the existing compact mover byte.
The live property cache, scripted property copies and battle collision callback
preserve both planes. Movement modes `03`, `0C` and `0F` can waive the wall plane
through the existing C0:9875 rules; ordinary mover solids remain blocking.
This applies to every extracted map rather than a Lab 16 coordinate patch.

The independent raw-ROM property decoder finds 2,077 flagged Lab 16 cells.
The replay reaches the authored encounter using ordinary controller movement.
Its arena at `(112,672)` previously had 76 mismatched cells; now all 256 grid
cells agree with the ROM-derived grid, including the boundary. A further 600
idle battle updates complete without a VM fault.

## Krawlie checkpoint

The boss checkpoint previously entered scene 341, a development enemy-test
room with jail art and test dialogue. It now enters authored sewer scene 236
(script 157) at `(584,128)`, approaches the source trigger at tile `(38,7)`,
and lets that script stage enemy 4, Krawlie. The shared approach and battle-wait
steps handle the dialogue and battle entry; no replacement boss event is added.

## Mother Brain hit flash

Mother Brain uses named enemy 190 and unnamed lower assembly 191 at the same
original anchor and palette. The renderer previously flashed only the named
actor's palette row. `battle_flash_owner` allows an unnamed visual companion
to use a flashing named actor with the same saved palette and anchor. The
existing palette cache and flash writer handle both rows. Named neighboring
targets, other palettes, displaced companions and a part's own flash remain
independent. There is no additional frame buffer or palette buffer.

The isolated visual check changes only enemy 190's flash counter and selector
in emulator RAM. Both assemblies then receive identical flash palettes; the
captured frame shows the whole body flashing while the monitors retain their
colors. This fixture checks flash rendering, not attack damage calculation.
ARM tests also cover the exclusions above.

## Cartridge, memory and timing

Measured linked cartridges:

| Measurement | Before | After | Difference |
| --- | ---: | ---: | ---: |
| Cartridge bytes | 19,965,512 | 19,970,864 | +5,352 |
| Packed collision-property bytes | 125,100 | 129,492 | +4,392 |
| EWRAM bytes | 261,452 | 261,452 | 0 |
| IWRAM bytes | 30,664 | 30,704 | +40 |
| Lab 16 scene-entry cycles | 467,372 | 475,697 | +8,325 |
| Lab 16 property expansion cycles | 103,466 | 111,866 | +8,400 |
| Peak work plus IRQ over 600 battle updates | 171,815 | 172,517 | +702 |

The preserved wall bit increases collision-packet entropy. Expansion still
writes directly into the existing property buffer, using the existing storage
packet path. There is no extra scene pass or expanded copy to remove to offset
this measured load cost. The additional cost preserves source collision data;
the sampled peak remains below the 280,896-cycle frame budget. These timing
figures cover the recorded Lab 16 encounter, not a worst-case whole-game bound.
No hot-path placement attribute changed. The cartridge remains below 32 MiB.

All 479 map raster/preview/occlusion descriptors and all 436 sprite metadata
records match the previous extraction. The storage unit suite verifies the
packed property data against its lossless expanded content on ARM.

## Verification and reproduction

- `python tools/build.py`: cartridge build with `-Wall -Wextra -Werror`.
- `python tools/build.py --tests` and
  `python tools/checks/emulator_test.py --unit`: 888,928 assertions, zero failed suites.
- `python -m unittest discover -s tools -p test_field_instruction_rom.py`:
  six original-ROM handler tests.
- `python -m unittest discover -s tools -p test_battle_wall_rom.py`:
  three original-ROM wall/property tests.
- `python -m unittest discover -s tools -p 'test_checkpoint*.py'`:
  twelve checkpoint tests.
- `python tools/checks/battle_field_regression.py --out build/port-fixes-final-battle`:
  sewer Krawlie entry, Lab 16 ROM grid and movement sample, multipart flash.
- `python tools/checks/debug_menu_route_test.py --out build/port-fixes-final-checkpoints`:
  all 663 checks pass; persistent battery data is preserved.
- `python -m ruff check`: passes.

The changed event, world and battle translation units compile with
`-Wshadow -Wmissing-prototypes` as errors. The renderer's one changed call adds
no declarations or diagnostics; its existing shadow and missing-prototype
warnings are outside this correction's scope.

The final cartridge SHA-256 is
`3b56a935af5409d0880e1957dc00580e25942ae42d89e339d5bb3fd8da64d90f`.
The unit cartridge SHA-256 is
`0f269b28f90660c71a16060f474f188bcb9a0e6863fa06eb4f7d86d981925940`.
Warning-only local renames were relinked and verified to leave the tested
cartridge bytes identical.

The renderer control is the final cartridge with only the flash-owner call
reverted. Its checkpoint replay also passes 663 checks, and all 106 captured
frames are pixel-identical to the final cartridge. Relative to the original
cartridge, 101 of 106 captures are identical: Krawlie changes rooms, and the
Magus, Ocean Palace Magus, Golem and Golem Sisters entry captures change with
restored event scheduling. These are fixed-time snapshots rather than aligned
animation phases. No Magus stage mechanics, camera or choreography are edited.

Reports and captures are retained in ignored `build/port-fixes-final-battle/`,
`build/port-fixes-final-checkpoints/`,
`build/port-fixes-renderer-control-checkpoints/` and
`build/port-fixes-final-frame-comparison.json`.
The replay utility accepts `--rom` and `--out` so comparisons can bind to a
separate cartridge with its matching ELF and symbols. These checks cover
isolated scenario entry and the sampled battles, not uninterrupted story
progression. Lighting, recorded cinematics and audio approximations are outside
this correction's scope.
