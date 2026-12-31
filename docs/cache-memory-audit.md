# Cache and shared-memory audit

All three findings are corrected; implementation and validation are recorded in
[Cache and shared-memory corrections](cache-memory-fixes.md).

The original audit found three reproducible presentation defects before any
gameplay code or assets changed. The inspected revision was
`df526dca1e44f85e76e2c653fbb8278e3762f275`; the rebuilt cartridge has SHA-256
`b3af898bce571f5bf1f4d8354875e1e60404e7efdbadfeb2489bd4f350545ac9`.

## Findings

### P2: Displayed window shades share the next frame's writable colours

`src/render/render_window_shades.inc:34` writes the next frame's colours into
`shade_faded[i]`. `window_shades_latch()` copies the `WindowShades` descriptors,
including their colour pointers, rather than their pointed-to colours
(`src/core/window_shades.c:41`). The displayed frame therefore still points at
the array being rewritten. Its VCount writes read that array at
`src/core/window_shades.c:82`.

When a fade changes, or another window occupies the same slot, an interrupt can
read next-frame colours before the corresponding frame is presented. This can
produce a window gradient that changes partway down the screen. A late frame
also lets a repeated presentation use colours prepared for a different frame.

An isolated ARM cartridge used the production shade publisher, latch, interrupt
writer and fade-buffer update. After publishing and latching colour `0x294a`,
building the next frame changed the displayed window's next write to `0x5294`
without another latch. The colour mapping leaf was supplied by the fixture;
the ownership and interrupt routines were the production implementations.

Correction: keep displayed and pending faded colours in separate storage and
exchange their ownership only at presentation. Two windows currently use 344
bytes of faded colours; a second such allocation would add 344 bytes. Capacity
and frame cost must be measured after implementation.

Reproduction: `python build/cache-audit/shades.py`.
Evidence: `build/cache-audit/shades/result.json`.

### P2: Subtraction-lighting fit omits palette and visible-row dependencies

`fx_tint_blend_fit()` in `src/render/render_effect_colours.inc:5` caches its
answer using only the tint parameters and the `video` pointer. The calculation
also reads `palette` and the palette rows returned by `field_ring_palettes()`.
The cache-hit return at line 12 occurs before either dependency is checked.

A held subtracting window tint can consequently retain the wrong solid colour
or blend weights when the scene's palette animates, an event changes colours,
or camera movement reveals a different set of palette rows. Reloading the same
scene also retains this cache's identity. This affects the fitted tint path;
the exact field-RGB paths and ordinary additive tints are separate.

An isolated ARM cartridge ran the production cache function and
`color_tint_layer()`. With tint `(8, 8, 8)`, subtraction enabled, and the same
scene and visible row, changing that row from black to white retained cached
`solid=0`, `BLDALPHA=0x0010`. A fresh calculation returned `solid=0x5ef7`,
`BLDALPHA=0x0010`. The cached path therefore made the affected white pixels black
instead of the freshly fitted grey. This reproduces the dependency error;
it does not identify every story scene that reaches the fitted fallback.

Correction: invalidate or key the fit on the participating palette contents and
visible-row mask as well as the tint and scene. The lower-level
`color_tint_layer()` already caches channel fits with their input histograms.

Reproduction: `python build/cache-audit/reproduce.py`.
Evidence: `build/cache-audit/tint-result.json`.

### P2: Developer menu overwrites a boss stage's active raster storage

`render_developer_menu()` disables DMA0 directly on entry, but leaves the
platform's latched raster pointers intact. It then clears and draws into
`menu_cache` (`src/render/render_menu_art.inc:2538`), which also holds the boss
stage's active scanline rows. If composition crosses VBlank, `restart_dma()`
re-enables the old stream from those overwritten rows and restores the old
stage's display mode. Clearing `g_video.raster` only changes pending state.

An ordinary-controller replay entered `boss-magus`, waited for battle, and
pressed Start+Select. For three sampled refreshes during menu entry, DMA0 was
enabled with control `0xa6600009`, `DISPCNT` was the stage's `0x1641`, and
`active_raster_lines` still pointed inside the repurposed menu cache. The active
source bytes changed before the next presentation commit. The menu's first
commit finally released the old stream. This can display a corrupted stage
briefly when opening the developer menu. It applies to builds with that menu.

Correction: release the latched display owner before writing its scratch, using
the platform blanking path as the ordinary bitmap-menu transition already does.

Reproduction: `python build/cache-audit/developer.py`.
Evidence: `build/cache-audit/developer/result.json` and its frame captures.

## Inspected ownership and cache paths

| Area | Checks performed |
| --- | --- |
| IWRAM frame/work banks | Linker overlay boundaries, bank selection wrappers, resident IRQ/audio code, synchronous work-bank calls, movie restart ownership |
| Platform presentation | Queued copy source lifetimes, deferred state versus active state, palette raster pages, wave pages, DMA0/DMA3 arbitration, blanking and VBlank restarts |
| Shared EWRAM | Title/battle workspace union, raster scratch and prefetch tail, audio reserve offsets, menu cache layouts, naming backup, sequence recovery and movie RAM overlays |
| Field renderer | Composite lookup keys, scene invalidation, map revision and occupancy caches, streamed map bounds, animated tile phases, field-RGB keys, wave colour dependencies, layer loans and composite pool refresh |
| Sprite renderer | Actor/effect tile key namespaces, allocation and eviction, frame/palette hints, mask ownership and reuse, dissolve/Cyclone reuse, status-icon/crossbow/Gato reuse, portrait palette lending |
| Stage/world renderer | Raster page switching, camera/shake/scroll cache inputs, stage lighting caches, overworld resource serials, light shape and window caches |
| Menus and battle logic | Bitmap artwork revisions, page ownership, naming restore, equipment preview revisions, battle command usability signature and its entry reset |
| Audio and storage | Sequencer state union, pitch caching, ready/mixed/playing page separation, reserve page ranges, packet expansion workspace and shared immutable asset aliases |
| Build caches | Asset dependency stamps and digests, decoded-scene cache keys, compiler dependency files, exact-sharing verification |

No additional defect was confirmed in those inspected paths. Several apparent
collisions are protected by explicit constraints: composite lookup is never
called for a zero front/back pair; status-icon tile codes in the ROM do not
cross their conversion palette groups; effect blocks, prefetch entries and
audio reserve pages occupy disjoint raster-scratch ranges; field-RGB wave reuse
also requires consecutive presentation serials.

## Validation and capacity

- `python tools/build.py`: passed; cartridge size 33,430,712 bytes.
- `python tools/build.py --tests`: passed for both unit cartridges.
- `python tools/verify.py`: passed, with the suite's existing skipped cases.
- ARM unit runner: 12 parts, zero failures, 2,611,757 assertions.
- Checkpoint replay: 804 checks passed. The other six required replay programs
  also passed.
- Both isolated ARM reproductions completed; the developer handoff was observed
  in the complete game with ordinary input and read-only inspection.

The linked image uses 260,808 of 262,144 EWRAM bytes and 30,720 of the linker's
30,720-byte IWRAM region. The cartridge has 123,720 bytes below its 32 MiB limit.
These are linked reservations, not a new stack-watermark or frame-performance
measurement. No renderer or storage implementation changed, so there is no
before/after pixel-equivalence claim. Passing the existing suite does not cover
the three conditions reproduced above.
