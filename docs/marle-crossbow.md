# Marle physical attacks

The supplied USA cartridge is the authority: SHA-256
`06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`.
The C reconstruction supplied useful addresses, but its planted close attack
and static crossbow spark approximations were contradicted by original-ROM
execution and were not carried over.

`build/re/marle-crossbow-rea.json` and
`build/re/marle-crossbow-effect-groups-rea.json` retain path-based REA/Rizin observations of
the cartridge's selectors, physical scripts, effect-sheet decoder and pose
tables. `tools/checks/snes_crossbow_test.py` replays three ordinary controller recipes
from `build/oracle/crossbow-gato-approach.state`, a genuine story-route state
reached from `route-marle-joins.state`. It restores that state through SNES9x's
serialization API and reads the resulting RAM/OAM/VRAM. It never writes game
memory, changes RNG, or patches the ROM. The current run passes 789 checks.

The reproducible source reports and complete frame traces are
`build/re/snes-crossbow-test-report.json` and
`build/re/marle-crossbow-source-{normal,critical,close}-trace.json`. Original
captures have distinct `build/oracle/marle-crossbow-{profile}-{frame}` names.
The report records source-state and ROM hashes, core identity and pad recipes.

## Selection and movement

`C1:49FF/2AE3` measures squared distance between live feet against `0x0640`
(40 pixels, inclusive). The Marle entries at `CD:4007`, `CD:4000` and
`CD:400E` select close normal `03`, far normal `02`, and critical `0F`.

The far normal and critical keep Marle's formation foot fixed. Her crossbow is
already embedded in the original Marle assembly frames; it is not a generic
melee animation with an arrow drawn over it.

The close normal calls the original engage subroutine before striking with the
crossbow stock. Its cardinal arena-cell movement preserves the other axis and
the formation's sub-cell offset. In the original sample, Marle moves from
`(176,110)` to `(160,110)` in eight 2-pixel steps, then faces up toward Gato at
`(145,87)`. Copying the target's Y would produce the wrong arrival and facing.
The close script snaps her back home after recovery; the far scripts do not
perform a run-in or a return walk.

## Original observed action frames

Frames are relative to the observed rising edge of `$A013` in each original
capture. Pose values are original assembly IDs, before native GBA tile packing.

| Source profile | Published Marle poses | Victim hurt | Home return | Source action span |
| --- | --- | --- | --- | --- |
| Far normal `02` | `37` at 23, `8C` at 33, `8D` at 43, `D9` at 60 | 62 | Already home | 138 |
| Critical `0F` | `37` at 28, `8C` at 41, `8D` at 51, `D9` at 68 | 70 | Already home | 147 |
| Close normal `03` | Run `24/25` at 23/29; stock `2D/90/91` at 34/49/59; recovery `6F` at 79; idle `D9` at 84 | 54 | 81 | 132 |

The original pose publisher arbitrates one upload every other frame across
combatants, and the action close also runs on a service phase. The native
compact driver preserves the observed action ordering and nominal boundaries:
far normal 137, critical 146, and close arrival+101. Original service contention
can add a frame at close or delay a pose publish. The current implementation is
not a complete replacement for every original multi-track action script.

## Projectile and impact assets

Bow17's `CD:4114` record selects effect sheets `0A..0F`. The extractor
reconstructs those sheets from `CF:A000` descriptors, `CF:E000` quadrant masks,
and the `D0:0000` two-/three-plane tile pool using the original
`CD:1368/1488/152E` laws, then packs the pixels into GBA 4bpp tiles.

The `D1:02E2` cell packet and `CE:8910` direction groups contain vertical
projectile `12E`, horizontal projectile `12C`, and impact cells `108/10C/10E`.
Down flips the vertical cell; right flips the horizontal cell. Projectile
orientation is measured from caster center to victim center, independently of
the actor's foot-facing. In the far normal sample Marle faces left while the
projectile points up at Gato's raised center.

Each projectile slide uses the original 8.8 unit vector, 16 pixels per frame,
and truncated step count. The normal snaps its impact to the victim center.
The critical restores the caster point and fires a second slide, then keeps
the final mover residue for its impact. It still produces one damage event.
The source effect uses one 16x16 OBJ at a time, source priority3, with two-frame
impact-cell dwells. The direct SNES tests compare the extracted cell pixels
and palette words against actual original VRAM/CGRAM and verify their OAM
positions, rather than inferring motion from screenshots.

The native renderer streams one selected four-tile cell into its reserved OBJ
slot. Five possible cell rasters occupy 640 bytes in cartridge ROM; the
palette-bank table chooses the two original three-color palettes. The actor
feet, damage and event state remain native GBA data structures.
