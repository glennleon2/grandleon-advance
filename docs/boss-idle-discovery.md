# Music discovery outside the battle frame's critical work

Repeated Music Box discovery scans can push a busy battle update past the
foreground audio preparation window. On the integrated 42-boss cartridge,
Son of the Sun misses two display commits at observed refreshes 431 and 602.
Peak measured work plus IRQ cost is 330,822 cycles against 280,896 available.
When the audio page is not prepared in foreground time, mixing in the IRQ can
compound the next update's work. Changing the battle rules or adding waits
does not address this cost.

`extras_register_song` now retains the last native song and its DS title index.
It still writes the supplied collection on every call: clearing a collection
or loading another file while the same song plays must mark that file too.
Unmapped songs are cached as unmapped. The asset generator rejects duplicate
native song bindings; the 69 source titles have distinct native song IDs.
No sound bytecode, samples, mixing or playback deadlines change.

The frame loop performs discovery after preparing the picture and audio page.
It uses the existing presentation idle interval when at least four scanlines
remain. Otherwise it waits for the pending display commit first, then records
the song before advancing gameplay again. Every frame still records its cue;
there is no multi-frame queue to lose short songs or retain a pointer across
save-file transitions. Title Music Box previews continue to be excluded, and
the field Bestiary's music remains discoverable.

A native ARM measurement of the full unmapped 69-title scan costs 2,633 cycles;
the cached call costs 171. The four-scanline allowance is 4,928 cycles. These
measurements include timer-call overhead and a private one-shot measurement
guard. The shipping cartridge has neither the measurement code nor its array.
The cache needs two scalar bytes; alignment grows initialized EWRAM by four
bytes. BSS and resident IWRAM do not grow. In the isolated cache comparison,
the cartridge grows by 36 bytes; presentation scheduling has a separate code
cost in the integrated build.

The isolated cached lookup removes both Son of the Sun missed commits with
a 243,071-cycle peak. Moving the lookup into presentation idle time also
removes them. The integrated 3,600-frame Son sample peaks at 268,321 cycles.
All 42 non-Magus boss samples complete 138,159 observed frames without script
faults, missed commits, budget overruns or avoidable source-visible clipping.
Evidence is retained under `build/boss-golem-boss/`, including frozen source
inputs, detailed before/after Son traces and the ARM lookup timing measurement.

Runtime observations and performance checks do not certify full SNES phase
parity. See [Golem Boss](boss-golem-boss.md) for the prepared normal-program
comparison and its counter/early-kill limits.

## Reused world assets

The full ARM gate also exposed an asset consistency failure in the new 1999
rooms. The property table contained the current door blocks, but the reused
ground grid still selected an earlier block. At the first door the compiled
grid selected block 249, whose top entrance pair was zero, instead of current
block 199 with door properties 4 and 4. The native entrance latch correctly
refused it. No entrance rule or test expectation is relaxed to bypass this.

Refreshing the map and property assets together makes the isolated ARM
world-travel suite pass all 5,874 checks. `python tools/build.py` now
checks both the offline and runtime 1999 ground grids against their current
source before reusing them, and refreshes the opening assets when they differ.
`--check-world-grid` on `tools/extract_opening_assets.py` returns 2 for stale
data. The explicit `-RefreshOpeningAssets` option remains available. This is
build-time work only; it adds no cartridge data, RAM or runtime load cost.

## Refreshed cartridge verification

The synchronized playable cartridge is 32,528,624 bytes, SHA-256
`ab5f9c54b2713ed1ba460d502fe7c014b98e417d553b838de6656e3fd3f12a4c`.
Its 335 frozen source inputs match the working tree at verification. All 43
non-Magus runtime samples, including the DS Dream Devourer, cover 141,759
observed frames with no script faults, missed commits, budget overruns or
avoidable source-visible clipping. Peak work plus IRQ cost is 261,642 cycles.
The checkpoint replay passes 724 checks; only scene 172's encounter is excluded,
and its compiled catalog row is still verified.

Both 373-cast tech sweeps complete 123,764 action updates each without script
faults, missed commits or budget overruns. Peaks are 265,161 cycles normally
and 271,726 under tile pressure, below the 280,896-cycle frame budget. These
sweeps use cartridge SHA-256
`c5348136f3e6419c4927e19b904fa453e9330fc75f551f139a29194a375f6a79`;
the only source-input difference from the playable image is the regenerated
checkpoint catalog, which adds the Dream Devourer row. All 7,594 captured tech
pictures are pixel-identical to the preceding verified renderer build.

The same-source checkpoint control has 115 pictures. Of these, 113 remain
pixel-identical; two change only the menu-count digit at `[220,8,226,16]`.
The candidate adds the Golem Boss picture and removes none. The refreshed ARM
unit cartridge passes 1,246,343 assertions with zero failing suites. The 27
focused host tests and Python lint also pass. Detailed identities, measurements
and comparisons are retained in `build/boss-golem-boss/verification.json` and
`build/boss-golem-boss/final-frame-comparison.json`.

Golem Boss's matched 1,900-frame opening has identical formation, placement,
movement grid, turn order and RNG. Its passive normal program displays all 13
messages in source order and returns to scene 271; departure is two frames
earlier after aligning entry. Counter and early-kill paths remain unverified.
Runtime and tech checks do not establish full phase-by-phase SNES parity for
every boss.
