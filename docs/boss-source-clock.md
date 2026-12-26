# Original action loader and script clocks

Native scheduling follows [DIV-008](source-divergences.md#div-008-bounded-native-battle-scheduling):
incidental source CPU stalls and upload delays need not be reproduced exactly.
The measurements below remain diagnostic evidence, not a requirement to add
hardware-work emulation to the GBA. Programmed waits, movement rules, AI and
staging retain their separate accuracy obligations. The current fixes and
frame-cost checks are in [practical boss staging](boss-practical-parity.md).


The remaining opening mismatches include asset-dependent preparation work and
main-loop visits lost to original CPU work. They cannot be corrected by one
common frame subtraction. No additional gameplay timing change is accepted by
these measurements; the eight strict opening comparisons remain failing.

## Clock capture

`tools/checks/snes_cpu_clock_trace.py` observes the pinned Windows x64 SNES9x
interpreter's opcode dispatch. A reversible process-local hook records the
original PC, scanline, master-cycle position and selected registers. The hook
does not add emulated instructions, patch the ROM, change combat RAM or modify
the core DLL file. It verifies the core hash and the displaced native
instructions before installation and restores those instructions on close.

Each capture also runs an uninstrumented control from the same original state.
Acceptance requires identical WRAM, video, emulated CPU state and registers on
every refresh, plus identical complete serialized machine state at the end.
This matters because inserting a probe into the original ROM would itself
consume CPU time and could move a script visit across VBlank.

The eight 1,000-refresh captures in `build/boss-entry-next/source-clocks/`
all satisfy those conditions: Guardian, Heckran, Rust Tyranno, Son of the Sun,
Dragon Tank, unarmed Slash, Giga Gaia and Lavos Inner. Magus is excluded.
The source ROM SHA-256 is
`06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`;
the core SHA-256 is
`94ea280e5740ef2def437e8b8a01dc0c840a51db20caae7823bdf92df5471e20`.

## Preparation stages

The shared original loader starts at C1:4833. Its boundaries are C1:4841
(sheets returned), C1:485B (effect preparation returned), C1:4864 (palette
preparation returned), C1:488D (frame-data decompression returned), then
C1:40B0 (first main-loop wait). C1:4BBE is the interpreter visit itself.
These are instruction boundaries, rather than inferred pointer transitions:
an initial parking or pose-wait opcode need not advance a track pointer.

The table gives refresh offsets from C1:4833 for the first captured action,
and the subsequent effect actions where they expose a different cost. It
does not prescribe frame delays for the port.

| Opening action | Sheets returned | Effect returned | First interpreter visit |
| --- | ---: | ---: | ---: |
| Guardian, first | 8 | 9 | 21 |
| Heckran, first | 8 | 9 | 21 |
| Rust Tyranno, first | 11 | 12 | 24 |
| Son of the Sun, first | 9 | 10 | 22 |
| Son of the Sun, second | 12 | 13 | 25 |
| Dragon Tank, first | 9 | 10 | 22 |
| Slash, first | 11 | 39 | 51 |
| Giga Gaia, first | 8 | 9 | 21 |
| Giga Gaia, second | 8 | 22 | 34 |
| Lavos Inner, first | 8 | 9 | 21 |
| Lavos Inner, second | 11 | 34 | 46 |

Even repeated effects need not have equal sheet preparation: Giga Gaia's
second and fourth captured actions reach C1:4841 at offsets 8 and 9 while
both reach the first interpreter visit at offset 34. Preparation work can
consume a different fraction of the refresh before reaching the same wait.
Thus an independent rounded duration for every substage also loses phase.

The native loader still uses a fixed lead with effect/display additions.
Replacing that constant requires preserving source work phase across stages,
including the original DMA chunk waits and CPU work. A boss-specific delay
table would not establish that behavior for different actions or prior states.

## Missed main-loop visits

During Giga Gaia's second captured action, the source has 37 refreshes between
interpreter visits over the portion observed. This count describes gaps in
C1:4BBE visits, rather than an independently measured opcode wait. It must not
be added indiscriminately to each script's delay.

At raw capture refresh 221, the selected seat is 7 at C1:4283. Its assembly 2
copy enters C1:1C4A at scanline 94, cycle 476 and returns to C1:430A at
scanline 202, cycle 474. No NMI or IRQ starts between those boundaries.
The elapsed time is 147,310 master cycles, approximately 108 scanlines.
The subsequent interpreter visit starts at scanline 224, cycle 410. The
following main-loop wait is reached on the next refresh.

C1:1C4A first tests the seat kind and assembly cache. On a cache miss it
copies the selected sprite assembly. C1:1CF6 distinguishes empty, plain and
horizontally flipped tile cells; the flipped path uses the C0:FD00 bit-reversal
table. Work therefore depends on the requested assembly and cache state.
The fast native sprite path avoids that original CPU cost. It must retain its
rendering performance while a source scheduling model accounts for the work.

`battle_script_tick` currently services effect programs, movers, poses and
track interpretation together. Skipping the entire function to imitate a
missed interpreter visit would also skip those other services. Their original
scheduling domains must be preserved when implementing the shared clock.

## Entry staging and acceptance

The clock evidence does not establish a new entry-coordinate correction.
The Rust Tyranno source and checkpoint reach the same D9 destination tiles
with different sub-tile endpoints. Its boss's interrupted event movement
also needs matched entry history before a rule change is justified. Heckran's
follower offsets and Slash's history-dependent follower-centering flags
remain separate entry obligations. No source coordinates, checkpoint positions,
comparison alignment or error tolerances were changed by this analysis.

The original Rust Tyranno controller movie also reproduces the full field
approach, with final WRAM identical to the retained encounter fixture. At
movie frame 3590 all three party objects start at (128, 975), while the native
checkpoint starts them at (128, 671). The source boss moves upward beginning
at frame 3732 and finishes its downward return to y=639 by frame 4039, before
the party's scripted staging at frame 4483. Its source entry therefore includes
a completed idle movement cycle that the checkpoint does not reproduce. At
battle request frame 4698, the source third member is (159, 705). These are
controller-earned field-history differences; directly changing the boss's
position would conceal the unmatched approach. The recording and its fixture
WRAM identity are retained in
`build/boss-miss-loader/rust-source-entry-history.json`.

`tools/checks/boss_source_clock_analysis.py` emits action-local stage boundaries,
interpreter-visit gaps and pose-copy intervals from accepted captures. It
rejects captures with differing control state or patched source data. It only
quotes an exact uninterrupted copy duration within one field when the interval
does not cross the alternating short scanline; interrupted and cross-field
intervals retain their boundary positions without claiming an exact CPU cost.

Reproduction:

```powershell
python tools/checks/snes_cpu_clock_trace.py --reference build/boss-snes-reference/battle-giga-gaia/encounter-00.state --frames 1000 --out build/boss-entry-next/source-clocks/giga-gaia.json
python tools/checks/boss_source_clock_analysis.py build/boss-entry-next/source-clocks/giga-gaia.json --out build/boss-entry-next/giga-clock-analysis.json
python -m unittest discover -s tools -p test_snes_cpu_clock_trace.py -v
python -m unittest discover -s tools -p test_boss_source_clock_analysis.py -v
python -m ruff check
```

The two live clock-capture tests and four analysis tests pass, as does Ruff.
These tools do not participate in the cartridge build. The native control for
this clock investigation was the validated post-effect restoration build,
SHA-256 `5a0bae26088d72e6579efeb3ddaee8cba5a74d1ca5f2388d30da041450876eeb`.
Its ARM, replay and performance results are recorded in
[post-effect restoration](boss-effect-recovery.md). Subsequent accepted
[entry approaches](boss-entry-approaches.md) and
[missed-effect loading](boss-missed-effect-loader.md) have separate evidence;
the shared source work clock and full-phase parity remain open.

## Measured sheet work and scanline accounting

`tools/checks/boss_sheet_work.py` executes the original CD:1368 sheet builder for
all 256 sheet IDs in the bounded 65816 leaf. Each execution must produce the
same 1,024 decoded bytes as `object_effect_sheet`. Its instruction work ranges
from 94,324 to 208,898 master cycles; equal output sizes do not imply equal
preparation durations. The leaf now supports the original ORA absolute,Y
instruction reached by this builder.

Nine independently controlled source windows cover the eight failing
non-Magus openings, including both Son of the Sun sheet configurations.
They observe 425 refreshes per instrumented/control run. Every observed
refresh has identical WRAM, video, CPU clocks and registers, and each final
serialized machine is identical. The ROM and core DLL files are unchanged.
The reports retain the original ROM/core hashes and the control evidence.

All 280 reached instruction forms have a measured minimum matching the work
model. These forms cover every path reached across all 256 sheets, with no
unmeasured forms. The measured minimum excludes hardware stalls; it is not a
rounded per-sheet frame duration.

The optional `--sheet-work` recorder reads the live eight-channel DMA layout
and WRAM HDMA descriptors at CD:1368. End-of-refresh DMA snapshots cannot
replace this observation: channel 7 changes between the window/color HDMA
table and queued VRAM transfers. Substituting its VRAM layout undercounts 16
master cycles on an ordinary active scanline. The extra recorder data lives
only in host memory, and its log is reused after each observed refresh.

The scanline calendar accounts for DRAM refresh, each enabled indirect HDMA
channel's transfer width, descriptor repeats, reloads and termination. The
pinned core's serialization and channel accounting can be inspected in
[its DMA implementation](https://github.com/libretro/snes9x/blob/fae2fea/dma.cpp)
and [snapshot layout](https://github.com/libretro/snes9x/blob/fae2fea/snapshot.cpp).
These are leads for decoding the captured machine; the original ROM paths,
live tables and measured completion boundaries verify the result.

All 31 uninterrupted sheet builds complete at the exact predicted scanline
and master-cycle position: zero master-cycle error. For example, Guardian
sheet C4 takes 117,700 instruction-work cycles but 143,134 elapsed cycles,
including the source hardware stalls. This distinction matters near an
upload boundary and cannot be replaced by an independently rounded frame
count per sheet.

The other 23 recorded builds cross original interrupt work, including
D1:FE97's upload service. They are explicitly classified as interrupted;
the model does not certify their completion durations. Queued transfers,
interrupt CPU work, the BG3 builder and assembly-copy scheduling still need
integration before this work can replace the native lead. The current
native scheduler and all eight strict parity failures remain unchanged.
This is source-clock verification, not a new gameplay or performance pass.

Reproduction from the retained original encounter fixtures:

```powershell
python tools/checks/boss_sheet_work.py --capture build/boss-source-work/final-captures --out build/boss-source-work/verified-work.json
python -m unittest discover -s tools -p test_boss_sheet_work.py -v
python -m unittest discover -s tools -p test_snes_cpu_clock_trace.py -v
python -m unittest discover -s tools -p test_battle_math_rom.py -v
python -m unittest discover -s tools -p test_boss_source_clock_analysis.py -v
python -m ruff check
```

The new three-test sheet suite, two recorder tests, thirteen original battle
leaf tests and four clock-analysis tests pass. All-nine-window capture and
work verification also pass. No cartridge source, renderer, checkpoint,
comparison alignment or tolerance changes as part of this measurement.
