# Original interstitial staff credits

The native host now implements sequence-table entry1, selected by original
FF01/FF61 instructions. Its five staff pages use the original name/role text,
starting positions and text colour, in the port's own fonts. This is the interstitial staff sequence;
it does not implement the remaining full ending or credits overlays.

`tools/extract_credits_assets.py` reads the verified USA ROM, decompresses the
original C3:1313 overlay and decodes its ten text streams. The pinned read-only
SNES9x oracle executes the original idle attract until page1, confirms its
complete BG map and PPU OAM, resolves the static font graphics and records the
105 original brightness/counter visits. The extractor writes immutable GBA
tiles, maps and palette levels to `build/generated/credits_assets.c`.
No video, CPU emulator or SNES working-memory image enters the cartridge.

The native pages are a 240x160 crop at (8,32), with names in the 5x7 caption letters
(`third_party/adafruit-gfx/caption_font.c`) and roles in the window font (`tools/make_small_font.py`),
with even gaps between the letters' ink instead of the source's 8-pixel name
cells and 5-pixel role pitch, `DIRECTOR` for the source's `DIRECTER` and `GRAPHICS` for its `GRAPHIC`
([DIV-009](source-divergences.md)). Names and roles share one background; no
sprites are used. Each page's visible map and tiles are one deflate packet
(`src/storage/storage_packet.h`), expanded into the render scratch while the field is
black and copied to VRAM at the next VBlank. A page uploads at most 3,840
bytes, against 6,144 for the source maps, OAM and fonts, and needs no RAM of
its own.

The extractor draws the letters into each page's tiles; the cartridge holds no
separate credits font. The SNES letters, which the DS carries in
`special/screen/60_font4__ncg.bin` and `staffroll/StaffrollFont_ncg.bin`, are
not used. The DS has the same page text and positions in `PS_BIN/SpecialEvent.bin`.

RGB555 brightness uses the same per-channel rounding as the existing native
title renderer. The renderer allocates
no static RAM buffer; `CtCredits` uses six bytes of retained state.

## Lifecycle and return ownership

The original common overlay reset preserves `$0382`. Each invocation advances
that page counter1→2→3→4→5→1. The first15 visits raise brightness, visit90
replaces the hold task with the fade task, and visits91–105 lower brightness.
The NMI displays the previous visit's brightness. Completion forces black in
the same frame, before the next visible scan. No input shortens the page and
the page itself posts no music change.

FF01/61 leaves the field scheduler permanently; its instruction pointer parks.
On completion the original overlay jumps to C0:0000. That reloads the scene
already held in `$0100` (including a destination staged by DD/DE) and starts
its event initialization from the top. It must not advance or resume the old
FF instruction. The shared host owns rebuilding the field display and event
state. This sequence does not write a completion marker or unlock New Game+.

## Verification and source evidence

Run `python tools/extract_credits_assets.py`, then
`python tools/checks/test_credits_assets.py`. The three source suites pass. One measures
the gaps between letters and lines; another
uses ordinary untouched idle-attract execution to reach all five original
pages and compares every page's complete tilemap/OAM, common fonts and all105
brightness/counter visits. These source checks do not establish native ARM
execution; `tests/test_credits.c` supplies the native lifecycle/page-wrap tests
for the integrated test cartridge.

`tools/checks/credits_route_test.py` lets the title idle into the native demo on the
cartridge, compares all five pages' tiles and map in VRAM with the stored
packets and captures each page.

The generated manifest binds the source ROM SHA256
`06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`,
the pinned core and decompressed-overlay identity. Native page/timing arithmetic
was checked against the pinned MIT reference `src/sequence/title_intro.c`, revision
`9dcdf6261fa1b85ad282bfa82222350008633032`; its notice remains in
`third_party/belthasar/LICENSE`.

The retained read-only REA byte observation in
`build/re/rea-staff-credits-20261029.json` is Evidence
`ev_f215dd84f578c7df29c3b708f0ffe5a7f396d511cfbf2d4d222df2ab025c56bb`.
It binds the extracted original overlay and covers the fade tasks, staff setup,
hold task and pointer/text bytes. Static byte inspection and original-core
execution are separate evidence types. No physical GBA validation is claimed.
