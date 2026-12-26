# Native perspective tables and sequence asset reuse

The November 8, 2026 pass replaces repeated perspective scanline recordings in
the Epoch crash (FF26) and the shared ending flight/credits branches (FF2E/FF2F)
with exact native reconstruction. It also removes unreferenced sequence graphics
pool entries. **These are partial native replacements: sprite, palette and event
commands in these scenes still use recorded streams.** The earlier FF24 Lavos
fall has a separate native controller.

All imported content, frame counts, playback strides, shared ending prefixes,
sound commands and terminal cards remain included.

## Actual storage savings

The frozen before/after builds under `build/perspective-native-work` contain the
same source and assets apart from this pass:

| Measurement | Before | After | Saved |
| --- | ---: | ---: | ---: |
| Unpadded ROM | 30,686,684 | 28,334,828 | **2,351,856 bytes** |
| Reserved EWRAM | 262,044 | 262,044 | **0** |
| Reserved IWRAM | 30,512 | 30,512 | **0** |

The reduction is **2.243 MiB (7.66%)**. Contributions before final code/alignment:

| Data | Before | After | Reduction |
| --- | ---: | ---: | ---: |
| Epoch FF26 stream | 1,837,428 | 992,304 | 845,124 |
| Shared ending FF2F stream | 1,410,724 | 177,868 | 1,232,856 |
| FF2E's separately stored branch tail | 43,120 | 43,124 | -4 |
| Shared sequence graphics pool | 862,240 | 588,352 | 273,888 |
| Other stream index re-encoding | — | — | 36 |

The common ending prefix is counted once. The larger fast-code bank changes ROM
placement by 44 bytes relative to these data totals. It grows from 1,576 to
2,680 bytes inside the existing 6,976-byte foreground code window, so reserved
RAM does not increase. Existing raster and decompression arenas are reused.

The full normal build produces **28,343,960 bytes (27.03 MiB)**, SHA256
`b3db119e1b3b7f9e594772bb4a96e77d81d0fd88d35be11778c2a7bb77a4ae21`.
It also contains other ongoing workspace changes. Its total and its RAM figures
are therefore reported separately from the controlled savings above: 262,028
bytes EWRAM and 30,512 bytes IWRAM. The previous published cartridge is not the
same-source baseline for this measurement.

Reports:

* `build/re/native-perspective-size.json`: controlled ROM/RAM sizes and hashes.
* `build/re/native-perspective-main-size.json`: exact main cartridge snapshot.
* `build/re/native-perspective-integrated.json`: main-cartridge paired replays.
* `build/perspective-arm-test/report.json`: production ARM decoder checks.

## Original-ROM derivation and exactness

The original C3 perspective routine divides signed sine/cosine products by the
line distance. Entry6's `7E:8042` patches its loop to `DEX/DEX` or `INX/INX`,
making the distance decrease or increase by two. REA inspection of the original
decompressed overlay confirms the `CACA` and `E8E8` stores into `3634`, with the
divider writes in the shared `357B` routine. The retained evidence is
`build/re/native-perspective-snes-evidence.json`; overlay SHA256 is
`458da532958508b6628ef08d3a3510a43f051baff822509a1555721bc76d7b7f`.

The extractor admits a span only when integer division and reference-point
reconstruction reproduce every original register word. It supports forward and
backward distance ramps, with steps of one or two. Unmatched effects retain
their original rows. Native expansion uses the existing exact reciprocal divide
and runs in the shared recorded-scene fast-code bank. An initial ROM-executed
candidate slightly regressed Epoch timing and was rejected; the integrated
fast-bank version passes the paired performance checks.

The conversion was verified on all commands in all 7,208 target
frames before packing, including full expanded rasters, sprite/OAM, palettes,
uploads and audio. The production ARM decoder separately checks every scanline
of all 13,407 distinct raster fixtures from these targets and existing FF2A/FF2B
endings: **2,158,527 scanlines**, using per-row word hashes against the exact
expanded reference.

Pool pruning marks every referenced tile interval across every admitted stream.
Only unreferenced entries are removed. Each upload keeps its destination and
length, and its remapped source slice is byte-compared with the original. No
additional runtime table, lookup or decompression is introduced by pruning.
Both ending branches are re-emitted together, preserving their common prefix.
The normal extractor now performs this pruning too, so a fresh build retains
the savings.

## Paired replay results

Every remaining recorded selector was replayed before and after: FF23, FF26,
FF2A, FF2B, FF2D, FF2E, FF2F and FF9B. This includes an immutable byte-identical
snapshot of the full main build, keeping unrelated build/test activity from
changing the tested input.

All comparisons have **zero visual mismatches at common playback positions,
zero native audio mixer-buffer differences, unchanged durations, and matching
field-return images**. Exact offline command checks and the ARM raster checks
also cover logical frames omitted by the older player's missed refreshes.
Terminal cards and held endings remain intact. Raw resampled emulator PCM is
not the audio equivalence criterion here.

| Scene | Peak cycles before | Peak cycles, main build | Late refreshes before → after |
| --- | ---: | ---: | ---: |
| Epoch FF26 | 433,303 | 409,156 | 852 → 264 |
| Ending return FF2F | 279,009 | 161,857 | 0 → 0 |
| Ending card FF2E | 279,111 | 161,959 | 0 → 0 |
| World after the fair FF2B | 289,454 | 213,853 | 5 → 0 |
| Full credits FF2A | 207,532 | 194,802 | 0 → 0 |

The other three scenes' peak variations are 11–16 cycles, with unchanged late
refresh counts. Epoch still has expensive unmatched effects and missed
refreshes; this pass reduces them substantially but does not establish a fully
native, consistently one-refresh Epoch scene. Measurements use mGBA, not a
physical cartridge.

## Remaining scope

There is still substantial representation overhead relative to the original
4 MiB ROM. Even after this pass, **recorded command streams alone occupy
4,843,624 bytes (4.62 MiB)**: 3,339,340 bytes for remaining sequences and
1,504,284 for the attract demo. With their static graphics pools, that is
6,147,368 bytes. Full native controllers remain a meaningful next target.

The largest remaining individual sequence streams were FF26 at 992,304 bytes
(now native: `native-epoch-crash.md`), FF2A at 988,792 bytes, and FF2D at
532,976 bytes. Native sprite/effect controllers
and original-script-driven attract playback can remove more of this overhead.
Expanded PCM audio, collision properties and renderer-specific graphics/masks
also remain in scope, with separate CPU, loading-time and content verification
needed for each representation change. This pass does not establish a 16 MiB
cartridge.

## Checks

`tools/checks/test_sequence_perspective.py 2E 2F 2B 2A` runs the cartridge's
decoder over every distinct raster of the named streams on emulated ARM.
