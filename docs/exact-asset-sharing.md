# Exact immutable asset sharing — November 7, 2026

The playable cartridge is `build/Grandleon Advance (USA).gba`, now **31,959,660
bytes (30.48 MiB)**. The same-source baseline rebuild was 33,223,756 bytes:
**1,264,096 bytes (1.206 MiB, 3.80%) saved**, with no capacity padding in either.

The cartridge found at the start of the task was 33,223,500 bytes. Rebuilding
before enabling sharing produced a 256-byte difference. The controlled savings
above compare the two fresh builds; reduction versus the initially found file
is 1,263,840 bytes. Baselines are retained under `build/re/exact-sharing-before`
and `build/re/exact-sharing-as-found`.

## Implementation

`tools/share_exact_assets.py` generates `.shared.c` compiler inputs for the
reviewed event, shop and dissolve source units. Original extracted C remains
untouched for asset tests. Matching includes exact element type, dimensions and
bytes, with a byte comparison after hash selection. Only static, immutable,
literal unsigned integer arrays are admitted; expressions, custom attributes,
mutable data, pointers and structures are excluded.

The compiler emits aliases for duplicate arrays within the same translation
unit. Existing identifiers, dimensions, sizeof, descriptors, frame counts and
step metadata remain intact. There is no runtime lookup, decompression, cache,
allocation or additional indirection. Consumers access the same representation
as before. Event programs, dissolve frames and UI maps remain separate logical
records even where their array contents coincide. Runtime consumers were
reviewed for array-address identity dependencies. Bytecode uses byte access;
palette/order arrays preserve halfword alignment; native word maps preserve
word alignment. Recorded DMA pools and their deliberate contiguous copies are
outside this pass.

| Unit | Shared duplicate payload bytes |
| --- | ---: |
| Enemy dissolve arrays | 1,192,269 |
| Event arrays | 43,962 |
| Shop/naming arrays | 24,584 |
| Total | 1,260,815 |

There are 16,541 admitted aliases. The additional 3,281 bytes of linked savings
come from layout/alignment overhead. EWRAM remains 261,912 bytes and IWRAM
30,472 bytes. The size reporter counts aliases at the same address and extent
once so named aliases do not inflate category totals.

## Verification

- Both cartridges were built with `python tools/build.py` and the same
  normal configuration. The alias declarations compile under the existing
  warnings-as-errors settings. Repeated sharing generates identical outputs
  and leaves original extracted sources unchanged.
- Admission tests cover exact bytes, hex literals, inferred array bounds,
  different shapes, mutable arrays, expressions and out-of-range integers.
- `tools/checks/test_exact_sharing.py --before build/re/exact-sharing-before` checks
  all **16,541 linked aliases** against baseline bytes, object sizes, canonical
  addresses, required alignment and manifest hashes. It additionally verifies
  **830 unchanged audio/tile/map/mask/property objects and all nine recorded
  sequence streams** byte-for-byte. Embedded attract blocks retain their hashes.
- The **13,831 opening-route update measurements** have identical cycle peaks,
  audio peaks, VBlank gaps and recorded delay details before and after. Naming
  entry/return measurements are identical.
- The paired shop replay covers all eight designs through **2,969 displayed
  frames**. Frame pixel CRCs and update-cycle measurements are identical.
- The 110-tile enemy dissolve has identical ages 11–42, all 32 tile hashes,
  committed VRAM checks and every cycle maximum. Its peak work plus IRQ cost
  remains **261,735 cycles**, with one-VBlank updates.
- Five isolated ARM dissolve decoder cases pass, including the 110-tile enemy.
  Six shop-asset tests, sixteen battle-animation asset tests and four event-memory
  tests pass.

These observations establish no performance regression in the measured routes;
they are not a complete playthrough of every imported scene.

## Existing test limitations

The unchanged baseline and shared build both fail the strict Telepod one-VBlank
assertion, with identical detailed timing reports. Both also fail the Design 8
shop cursor assertion with the same [1,2] cadence and identical displayed frames
and cycle trace. These are existing delays, not introduced by sharing.

The older `test_storage_codec.py` has two stale expectations: linked previews
that the current field-preview policy omits, and an earlier `src/audio/audio.c` hash.
Its other four tests pass. That historical suite is not reported as fully passing;
the direct baseline comparison verifies current linked audio assets independently.
No gameplay, audio, rendering or Magus staging source was changed by this pass.

## Reproduction and identities

Build normally with `python tools/build.py`; sharing runs automatically
for normal and core-test builds. `tools/checks/test_exact_sharing.py` checks the result.

Evidence is in `build/re/exact-sharing-linked-verification.json` and
`build/re/exact-sharing-timing-verification.json`, with build/replay logs alongside.
The generated `build/generated/exact-sharing-manifest.json` records every alias.

- Baseline SHA256: `84e1a69269a98138abaa9eda68a545eb9ab142a15b89c81714609fe326a33ff7`
- Shared SHA256: `94e2807f8740ad8127a8879cef9e0e21f9cd360ca0fc5e4f1c2811df7cccf10a`
