# Native world map operations

The October 28 implementation extends the original bank-C2 object VM. The host
binds two mutable 96x64 metatile grids using its existing field-map allocation.
Original `07` writes and `4F` copies modify these grids, mark changed rectangles,
and update the native renderer. Collision looks up the current BG2 metatile's
packed properties, including edits to the 512-byte property-block table.

The `4F` implementation preserves the source forward walk for overlapping copies,
cross-layer selection, and byte-sized zero-width/height counters. Record `44`/`45`
operations change bit 7 at their original 7/3/3-byte strides; the travel host
retains the remaining immutable record bytes in ROM. These are bounds-checked
native resources, without a full SNES RAM image.

Mosaic `2A`/`2B` run original C2:21F8/2194 objects and low-byte timing. Their size
and layer selection reach GBA MOSAIC/BGCNT registers at VBlank. Single-layer `51`
pans retain BG2's relative offset through native-camera updates. The object VM
can execute its original C2-bank scripts as well as 7F world programs, including
the inherited-bank operands of fade/mosaic children.

`tools/checks/test_world_operations_rom.py` executes five source suites. Native tests
execute original world 0 program 0511: its 18x14 BG2 rectangle copy and source
tile patches, property changes, a C2-bank fade lifetime, both mosaic directions
and a world 5 independent-layer pan. A separate original event 113F regression
pins party-script wait progression and event completion ownership. These are
prepared engine tests; they do
not establish those scenes' earned story reachability.

Original map-to-VRAM `50` and general DMA/resource transfers still require native
display equivalents. Unsupported routines retain diagnostic counts. Vehicle
and specialized transition hosts remain separate work.
