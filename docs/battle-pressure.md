# Dense-field battle effects

## Reachable tile pressure

The DS Mount Emerald rooms use 910 resident field tiles in scene 532 and 912
in scene 536. Those are real scene graphics counts, not developer reservations.
The original SNES field ceiling is 893. The earlier 896-tile audit therefore
did not cover the complete DS field inventory. The lab now exposes a separate
912-tile setting while preserving the existing settings' indices.

## Can the counts be reduced?

`gba_video.TileBank.add` already shares identical tiles and horizontal/vertical
mirrors within a scene. All 910/912 resident tiles have a reference in the
graphics definitions or prepared layer-composite results; there is no simple
unreferenced-tail or duplicate-tile deletion.

The initial map planes reference 521 tile IDs in each room. The prepared
composite results reference 298 IDs in scene 532 and 300 in scene 536. These
sets can overlap. Some definitions are absent from the initial maps, but their
removal requires checking every reachable event-driven map change and every
composite dependency. View-based tile streaming is another possible reduction,
with additional streaming work and tile ownership rules. Cartridge dictionary
sharing alone does not reduce the resident VRAM slot count.

The repair keeps all scene art, palettes, definitions and tile counts. It
handles the existing reachable pressure without a storage transformation.

## Allocation and preparation

The tint map uses screen block 15. Ordinary effect loans use lower screen
blocks while those leave room for their composite tiles. At the dense boundary
(832 tiles when both effects show, 896 for a single effect), a loan now borrows
the physical ring of the field layer it replaces. Its source ring remains in
the existing field-wave scratch, as in the exhausted-allocation path.

This fixes an intermediate-allocation gap: the merged tint layer was skipped
when its screen block did not fit, even though physical map borrowing was
already available above 960 tiles. It also reserves screen 15 while a combined
effect prepares a later tint, permits ahead-of-time loan preparation in dense
rooms, and retains a valid borrowed tint loan between updates. Ending and
rebuilding that loan every frame defeats the preparation.

No expanded buffer, IWRAM attribute, battle rule, programmed wait, AI choice or
source asset changes. The work occurs during effect rendering, not scene entry.
The Magus stage keeps its separate presentation path.

## Measurements

The final cartridge is `2ad6007f30826c8e5cc55eb46c6e437b4ef570afa1be9085615863e46e477141`. It occupies
31,662,680 bytes, 88 bytes
above the same-assets control `9081676df13a1f10fa63e030d5c44d4eb7178af16838ce5a76d15cb5e787c522`. EWRAM remains
259,864 bytes and allocated IWRAM remains 30,680 bytes.
The renderer correction adds 72 bytes; the DS-peak lab setting adds 16.

Each complete sweep covers all 116 player techs and all 256 enemy-tech records.
A smoke case repeats, giving 373 casts and 372 distinct paired traces. All
casts complete with zero script faults or unsupported boundaries.

| Allocation | Casts | Late commits | Over-budget commits | Peak cycles |
| --- | ---: | ---: | ---: | ---: |
| final-native | 373 | 0 | 0 | 264,297 |
| final-896 | 373 | 0 | 0 | 264,296 |
| final-912 | 373 | 0 | 0 | 264,296 |

The GBA budget is 280,896 cycles. Both dense sweeps match native allocation in
every paired picture, planned palette, layer/blend priority, OAM, field tile and
sound comparison. The Shock, Super Volt and Frog Flare strips are gone. All
checked source cells are preserved without approximated cells.

The raw live-state comparisons retain 21 action diagnostics at 896 and 22 at
912; the strict all-state comparator therefore still exits nonzero. Libretro
sampling may read the next update's live VM state while retaining the completed
video callback. These are retained diagnostics, not a claim of instruction-boundary
or SNES timing equivalence. The new automated regression explicitly gates
picture/render equality, completion and frame budget.

The regression rejects the exact pre-fix control at 896 with four failures:
three picture mismatches and one late-commit check. It passes on the final
cartridge at native, 896 and 912 allocation.

## Ordinary room and required checks

A prepared Robo/Crono/Lucca file loads through Continue into scene 532. Normal
movement and interaction with the Nu start its ordinary encounter; the renderer
reports 910 field tiles. Shock and Super Volt complete in 514 and 712 updates
on the control and first repair, without late frames or IWRAM corruption. Their
ordinary-room pictures are unchanged. This encounter's selected effects need
no merged map in that view, so it confirms real tile residency and normal-room
compatibility; the allocation regression establishes the missing-merge fix.

The game and test cartridges build with `-Wall -Wextra -Werror`.
`python tools/verify.py` passes source comparisons, the new allocation check,
2,591,969 ARM assertions in 12 parts, and 802 checkpoint checks. All 129 replay
captures are byte-identical to the pre-fix renderer. Repository Ruff lint and
format checks pass. Extra `-Wshadow -Wmissing-prototypes` compilation finds no
diagnostic in the edited code; untouched renderer includes retain existing
shadow warnings, recorded separately in the strict-build log.

```powershell
python tools/checks/test_battle_pressure_allocation.py
python tools/checks/battle_lab_test.py --sweep --enemy-techs --tiles 912 --trace --settle 8 --verify-layers --require-smooth --out build/pressure-fix/final-912
```

Measured cartridges, logs, comparison diagnostics and per-update traces are
under `build/pressure-fix/`. The aggregate evidence is
[summary.json](../build/pressure-fix/summary.json). This repair does not close
the separate SNES/DS timing, formation and full-phase coverage gaps in the
[tech audit](battle-tech-stress-audit.md).
