# Native Lavos fall — November 8, 2026

FF24 (Lavos falling in 65,000,000 BC), the largest individual recorded sequence,
now runs original SNES-derived scripts, tasks, star projection and planet motion
with shared static graphics. Its 2,788,436-byte recorded display stream is no
longer linked into the cartridge. All other recorded sequences remain included.

## Measured storage

These are unpadded, same-source builds under `build/native-lavos-final`:

| Measurement | Recorded baseline | Native replacement | Saved |
| --- | ---: | ---: | ---: |
| ROM bytes | 33,397,524 | 30,711,836 | **2,685,688** |
| Reserved EWRAM bytes | 262,020 | 262,020 | **0** |
| Reserved IWRAM bytes | 30,512 | 30,512 | **0** |

The ROM reduction is **2.561 MiB, or 8.04%**. The native renderer borrows 35,964
bytes of the existing 38,656-byte menu/sequence arena. Its 3,200-byte fast-code
bank shares the existing 6,976-byte foreground code window; it adds no reserved
RAM. The world/sequence arena remains reserved for subsequent field use.

The verified main cartridge is **29,384,860 bytes (28.02 MiB)**, SHA256
`b3ac3607d3967aabf874078af66d2502682d3d96d451f718c3501754c01132f1`.
It also contains separate screen-map storage changes made during this work;
those additional savings are excluded from the FF24 comparison above.
Machine-readable sizes and hashes are in
`build/re/native-lavos-size-comparison.json`.

## Original behavior and retained presentation data

The source is the headerless USA SNES ROM with SHA256
`06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`.
The original overlay, loaded from ROM offset `0x31313`, supplies shared script
data and sprite lists. Native handlers implement entry4 setup `53BB`, hooks
`380B`/`5654`, star task `579B`, projection/rotation `56A9`/`56B4`, planet task
`56EB`, and motion tasks `5855`/`55F9`. Shared C3 interpreter, fade and sine
functions remain in use. BelthasarProject's MIT C reference at revision
`9dcdf6261fa1b85ad282bfa82222350008633032` provided leads; original ROM
instructions and captured state determine the implementation.

Static tiles, maps, palettes and sprite art are extracted from original FE-bank
packets and checked byte-for-byte against SNES setup VRAM. Duplicate sprite tile
blocks share one pool. The renderer uses GBA affine hardware and OAM, with
priority masking and stable sprite ordering to preserve the original result.

Two small input/presentation tables remain deliberately recorded:

* **26,436 bytes** preserve the original beam-dependent random values and carry
  bits. Initial star positions and 6,417 respawns reproduce the existing scene;
  native logic computes all subsequent motion, projection and sprite placement.
* **35,300 bytes** preserve the existing presentation's empty-scanline masks.
  The SNES/GBA affine rounding difference can otherwise expose isolated pixels
  on scanlines that the existing recording forces black. These masks use the
  existing affine/window DMA path.

There are no recorded per-frame transforms, sprite positions or tile uploads in
the new runtime. The shared sequence stream pool remains intact for other
sequences; unused FF24-only pool entries have not been reclaimed in this pass.

The host retains the caller's staged DD/DE field destination, preserves the last
sequence image before reloading the field under black, and retains the original
four-button soft reset. Scene 172's separate Magus redesign is unaffected.

## Verification

`build/re/native-lavos-comparison.json` records the main-cartridge replay:

* All **1,712 native updates** match the original SNES trace: full source OAM,
  star positions/depths, RNG state, script registers, task lists, fade and ticks.
* All **1,765 displayed frames** match the reference in order, including black
  scanlines. The first 20 field-return images match after aligning the return.
* Native duration is **1,765 refreshes**, matching the original. The former
  recorded player takes 1,769 in this fixture because of missed deadlines.
* Peak measured work plus preceding audio/video IRQ cost falls from **395,829
  to 227,441 cycles**. Native playback has **zero missed refreshes** in the
  measured live interval, below the GBA's 280,896-cycle frame budget.
* Native left/right mixer buffers match byte-for-byte until field control
  resumes, using the same real song started at the same hardware clock.
  Libretro's resampled 16-bit output is **not bit-identical**: 62 sample
  components differ over five frames near the final black interval, with a
  maximum delta of 576. Identical mixer buffers do not establish identical
  cycle-level DAC/IRQ or emulator resampling timing. No audio engine code was
  changed by this replacement.
* Four-button soft reset returns to boot without a fault. The existing native
  race still completes in the original **2,846 refreshes**; the game-over
  sequence's 2,000-frame smoke replay has no fault. Nine original-ROM race and
  ending instruction fixtures also pass.

These are emulator measurements, not a physical-cartridge timing test. The
remaining PCM distinction is explicitly outside the exact visual/mixer checks.

## Reproduction

The normal build checks/generates native resources before checking the remaining
recorded catalog. A clean extraction can regenerate the original SNES trace and
a reference-only FF24 capture; neither reference recording is linked at runtime.

```powershell
python tools/probe_lavos_fall.py
python tools/checks/test_lavos_fall_logic.py
python tools/extract_lavos_fall_assets.py --check
python tools/build.py
python tools/checks/sequence_route_test.py 0 --frames 4000 --compare-snes
python tools/checks/sequence_route_test.py 0x24 --frames 300 --keys 0x30c
```

The comparison tool uses frozen baseline/reference cartridges under
`build/native-lavos-work` and the controlled baseline under
`build/native-lavos-final`; keep those immutable artifacts with their ELF/symbol
files when reproducing this particular before/after measurement.
