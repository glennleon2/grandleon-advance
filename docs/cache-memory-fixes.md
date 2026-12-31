# Cache and shared-memory corrections

The three defects in [the audit](cache-memory-audit.md) are corrected. Field,
battle and event rules, programmed waits, dialogue and source assets are unchanged.

## Ownership and invalidation

The window renderer holds two faded-colour pages. The shade subsystem exposes
the pending page and exchanges it only in `window_shades_latch()`, alongside
the window descriptors. Repeated VBlanks retain the displayed page. Clearing
the display also resets the page owner. No colour copying is added to the
VBlank handler.

The subtraction fit retains an exact copy of its background-palette input. A
cache hit requires matching tint parameters, scene graphics, layer layout,
layer count, map revision, visible ring bounds and scene-load serial, as well
as identical palette contents. The scene-load serial distinguishes repeated
loads whose map revisions happen to coincide. While physical field maps are
borrowed, their palette rows are rescanned; the first frame after release
also invalidates the fit. The existing `field_rgb_same()` implements the input
comparison, and `color_tint_layer()` still owns the histogram-based fitting.

Developer-menu entry calls `platform_video_blank()` before repurposing
`menu_cache`. This releases the platform's latched raster pointers as well as
stopping the current DMA. VBlank therefore cannot restart the previous stage's
stream while the menu is composed.

## Regression coverage

`tools/checks/test_render_memory_ownership.py` runs two small ARM cartridges and
one complete-game replay:

- Two windows retain their displayed colours while another fade is prepared,
  including repeated preparation, repeated VBlanks, sorting, latching and clearing.
  The test uses the production ARM palette mapper and shade interrupt routines.
- The subtraction fit follows palette changes, map revisions, camera bounds,
  scene reloads, layer-layout changes and borrowed-map ownership. Unchanged
  inputs retain the cached fit.
- Ordinary Start+Select input opens the developer menu during the Magus fight.
  Its active raster must be released, and cancelling must restore the stage.

All three checks failed against the original implementations and pass after
the corrections. The ARM fixtures compile with `-Wall -Wextra -Werror -Wshadow
-Wmissing-prototypes`. The existing effect-cache ownership test also has its
Python line wrapping brought into the repository's formatter convention.

## Cartridge and RAM

| Linked reservation | Before | After | Change |
| --- | ---: | ---: | ---: |
| Cartridge | 33,430,712 | 33,431,132 | +420 bytes |
| EWRAM | 260,808 | 261,760 | +952 bytes |
| IWRAM, including overlay reservations | 30,720 | 30,720 | 0 bytes |

The cartridge has 123,300 bytes below its 32 MiB limit; EWRAM has 384 bytes
remaining. The extra faded-colour page accounts for 344 bytes. The remaining
increase is the fit's input snapshot, view metadata, scene serial and page
ownership, including alignment. No compressed storage layout or generated
asset changed, and no decompression was added to a frame.

The baseline cartridge SHA-256 is
`b3af898bce571f5bf1f4d8354875e1e60404e7efdbadfeb2489bd4f350545ac9`.
The corrected cartridge SHA-256 is
`b0f0117d6b25ffc25a16ccf26f2da78fc583a1aba03a449dbdd7fb33115d6a0e`.
Both cartridges, ELF files, symbol files and memory reports are preserved under
`build/cache-fixes/before/` and `build/cache-fixes/after/`.

## Frame comparisons

The checkpoint replay is run separately on the preserved baseline and corrected
cartridges, with 804 checks passing on each. Of 130 captured frames, 129 are
pixel-identical. The one intentional difference is `emulator-debug-telepod.png`:
3,720 pixels differ, all inside the dialogue window at
`x=0..239, y=128..151`. Every pixel outside that window is identical. This
capture exercises the corrected shade ownership; retaining its former pixels
would retain the defect.

The other captured replay frames also match: all three Arris Dome switch
captures, all four race-finish captures and the Lavos shell menu capture are
pixel-identical. Across these standard replay captures, 137 of 138 frames
are identical, with only the corrected Telepod dialogue window differing.

A second replay records 16 corresponding refreshes when opening the developer
menu over the Magus stage. Twelve frames are identical. Refreshes 1 through 4
deliberately show black during composition instead of redisplaying the old stage
with overwritten scanline rows. The initial stage and settled menu match.
Read-only memory inspection confirms that the corrected menu never retains the
old raster pointer after its buffer is repurposed.

The pixel counts and bounding boxes are in
`build/cache-fixes/frame-comparison.json`; the captures and raster-state traces
are beside each cartridge in `replay/previews/` and `transition/`.

## Performance

A 4,000-refresh ordinary-input Magus battle completes 4,000 updates on both
cartridges, with zero late frames, zero over-budget frames and zero damaged
IWRAM-bank bytes. Both runs retain a measured 344-byte stack margin. Median
render work changes from 72,362 to 72,403 cycles; maximum render work changes
from 144,984 to 145,024 cycles. These runs do not establish a worst-case bound
for every scene or every subtraction effect.

An isolated ARM probe uses the production visible-ring scan, palette comparator
and fitting implementation over four 31-by-21-cell layers. With unchanged
subtraction inputs, the corrected cache takes 5,926 cycles per call, compared
with 128 cycles for the incomplete original key. Recalculating the entire fit
path every frame took 129,407 cycles in the same probe; the input snapshot
avoids that repeated work. Scene/view/palette changes and borrowed physical maps
still require a fresh row scan and fitting as appropriate.

Timing reports are in `build/cache-fixes/tint-cost.json` and the two
`magus-pacing.json` files.

## Final verification

- `python tools/build.py`: passed with the required warning flags.
- `python tools/build.py --tests`: both ARM unit cartridges built.
- `python tools/verify.py`: every source, unit and replay group passed, with
  the suite's existing skipped cases. The unit runner passed 2,611,757
  assertions in 12 parts; the checkpoint replay passed 804 checks. All six
  other required replay programs passed.
- `python -m ruff check` and `python -m ruff format --check`: passed for all
  454 Python files; `git diff --check` passed.
- The shade core and the extracted new renderer routines passed the additional
  `-Wshadow -Wmissing-prototypes` checks. Applying `-Wshadow -Werror` to the
  entire renderer still reports existing shadowed names in unrelated renderer
  functions; the normal cartridge build remains warning-clean under its
  required flags.

Final verification logs and the comparison summary are preserved under
`build/cache-fixes/after/verification/` and `build/cache-fixes/`.

## Follow-up on raster, palette and effect ownership

Blanking cancels the HBlank and VCount triggers and drops the active and
pending wave, register and palette sources. Otherwise an interrupt or a
repeated VBlank can restart transfers after the scratch space changes hands.
Stage entry, the time gauge and sequence transitions share this operation.
The Magus and Lavos stages reuse affine rows for a scroll change only when
the destination page has both the current camera and the current shake.

The palette renderer compares the actual fades, all five bits of each tint
channel, colour arithmetic, targets and palette owners. A change invalidates
the cached transform plan even when the program serial and fade count stay
the same. Backdrop coverage follows the full source scroll, layout, map
revision and load. A one-pixel scroll and a whole 256-pixel ring advance
could both alias the old key. The coverage scan reads the field's own maps
while an effect occupies the physical screens.

### Returning from the developer menu during a battle effect

On the Magus checkpoint, interrupting effect `0x42` at script frame 52
left menu graphics in 13,218 of 16,384 tile bytes and 8,184 of 8,192 map
bytes. They persisted through the sample 45 refreshes after closing the
menu. The renderer now tracks the block number in each of four quadrants.
While blank it rebuilds the completed sheets and those blocks with the
existing decoder and restores the palette. The next requested block still
uses the normal VBlank queue. No second copy of the graphics is kept.

With the same inputs, the tile and map bytes matched the interrupted effect
at the first sample and every five refreshes through refresh 45. Restoring
the effect cost one extra refresh on this transition. The ARM and emulator
checks in `test_render_memory_ownership.py` cover the affected paths.

### Measurements against `5ad192a`

In isolation the follow-up increased ROM use by 504 bytes to 33,431,636 and
EWRAM by 48 bytes to 261,808. IWRAM stayed at 30,720 bytes. The 138 replay
captures and 4,000 consecutive Magus frames matched pixel for pixel. In a
separate 4,000-refresh Magus run with ordinary inputs, median render work
went from 72,403 to 72,636 cycles and peak work from 145,024 to 145,271.
Neither run missed a refresh or damaged an overlay bank. Both retained a
344-byte stack margin.

The [courtroom measurements](camera-panning.md#a-lead-outside-the-view)
cover the SNES visible area and the camera handoff separately.

With the enemy reaction changes through `af793d9`, the cartridge occupies
33,431,588 bytes, leaving 122,844 bytes of ROM and 336 bytes of EWRAM.
IWRAM use is unchanged. The same 4,000 consecutive frames still matched.
The paced run completed 4,000 updates with no late frames, budget overruns
or bank damage. Median and peak render work were 68,043 and 170,890 cycles.
This run has a different action schedule and does not isolate renderer cost.

The combined build passed `python tools/verify.py` with 2,611,892 ARM
assertions, 804 checkpoint checks and all six other replay programs.
Six source test files reported existing skips. All 138 captured images
matched the baseline. The comparison reports, courtroom traces and timing
measurements are under `build/cache-pass2/`, with the combined build's
results under `combined/`.
