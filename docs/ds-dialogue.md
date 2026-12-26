# DS dialogue conversion

The main-story conversion and intentional uncensorship edits are documented in
[DS story dialogue](ds-story-dialogue.md). The catalog below describes the DS
bonus-scene banks, including original-story banks shared with those scenes.

The 15 message banks used by the compiled bonus scenes now contain 3,713
converted messages and zero rejected messages. This recovers the remaining
88 messages from the preceding 3,625-message catalog. The count includes
shared original-story banks used by those scenes. Conversion coverage does
not establish that every quest or dialogue branch has executed.

## Source bindings

All ARM9 addresses below use RAM base `02000000`. The ROM file offset is
`4000`; the earlier saved `dialogue-native-controls.txt` disassembly used
that file offset as an extra load displacement. Its displayed addresses
must be reduced by `4000`. The decoded image remains SHA-256
`4c5b89f97ef65ff14f0da9b3b27412857f875e8b2f9bd4b29233ce2379dddfb5`.
The extractor verifies this image and the source message-bank hashes.

ARM9 `0203D800` reads variable-width message glyphs: `C680` becomes glyph
`0180`. The handler at `02038614` calls `02039614` to center the remaining
line. The port retains its existing centered notice prefix and compact
Arena stats heading. The handler at `02038278` skips the formatting glyphs
`018A` through `0194`; their labels remain visible and choices use the
existing cursor, including fourth choices.

## Dynamic names and numbers

`C688` reads the name pointer at dialogue context offset `64`
(ARM9 `02038C50`). Initializer `0202E880` binds ten name slots. English
defaults at `020552B8` give slots 0 and 8 the same name, Crono. Overlay12
routine `02125F14` copies the first six English characters to slot 8 when
Crono is renamed. The existing port allows six characters, so both tokens
use its current Crono name without an extra name buffer. The Epoch token
also uses its existing renamed name, falling back to Epoch when blank.

`C5AF` reads all three bytes of the first numeric parameter. Overlay00
`02106F94` combines the SYS200 bytes and forwards the value through ARM9
`0203B8EC`. The existing full-width numeric token preserves that value.

`C681` uses the source item-name stream, separate from the generic SNES
local-item token. Overlay00 `021073B0` selects the packed item name even
when inventory is full. ARM9 `02040204` converts category-local IDs to the
linear item-name index, and overlay00 `021083F8` selects that string through
ARM9 `0203B8B8`. The port records the last nonzero DS award selector before
capacity checks and looks up the existing shared guide name catalog. It
does not duplicate the item names or add an expanded text buffer. Unsupported
quest inventory operations remain separate from text conversion.

## Timing, pages and glyphs

`C695` through `C696` enclose a hexadecimal delay. ARM9 `02038588` and
`0203858C` convert the count to 32-frame units. A distinct pause marker in
the existing window preserves those units; SNES marker 03 still uses
15-frame units. Both the typewriter and centered notice lifetime use the
shared pause calculation.

`C697` and nonterminal `C698` use the existing automatic page control.
Terminal `C698` uses automatic close. This retains every repeated timed
page in kmes2 row 5, including its final manual Glenn page.

The source font confirms that glyphs 38, 3E, 70, 75, 76, 7A, 7E and 7F
are blank spacing. They use native spaces. Glyph 62 is a musical note and
uses the note already present at ASCII 96 in the port font. Unknown controls
and malformed delay sequences continue to reject rather than invent text.

[Button bindings](ds-dialogue-buttons.md) documents the source action labels
and the bounded Epoch instruction adaptations. The existing A, R, Control
Pad and B controls are reused. The rat's original L+R+A instruction remains.

## Evidence and checks

Static observations are retained in `build/re/nds/remaining-dialogue-rea-evidence.json`,
`remaining-text-controls-rea-evidence.json` and `remaining-buttons-rea-evidence.json`.
The earlier centering/format evidence remains in `dialogue-format-rea-evidence.json`.
These are shipped-code observations, not DS runtime replays.

The 27 focused Python tests check source payloads, native name bindings,
full numeric parameters, delay instructions, glyphs, action bindings,
malformed input and the complete manifest. ARM tests exercise the generated
messages through the production event pager, including renamed Crono,
24-bit numbers, item notices, full inventory name selection, repeated timed
pages and notice detection. Complete dungeon traversal and every Arena
branch remain separate verification work.

## Cartridge and load budget

The matched current-source baseline is 24,487,888 bytes; the updated cartridge
is 24,494,064 bytes (+6,176). The union of the reachable dialogue table and
null-terminated strings grows from 191,857 to 197,733 bytes (+5,876), counting
shared strings once. All 3,713 linked messages match the generated bytes.
Names reuse the existing shared item catalog; its category index adds 24
read-only bytes. Both builds use 250,320 EWRAM bytes and 29,328 IWRAM bytes.
The selector fits existing structure padding. There is no new expanded
buffer, frame-time decompression or scene-entry decoding step.

The same Arena title fixture and controller sequence measures 467,985 total
scene-load cycles before and 468,049 after (+64, about 0.014%). The increase
is within the actor initialization phase (263,517 to 263,581 cycles), with
213 event instructions on both sides; all other measured phases match.
The required DS award-name selection remains in the shared VM, so this pass
retains that measured cost rather than introducing a separate scene path or
removing source behavior to compensate. These measurements describe this
fixture, not every scene.

Both cartridges pass 663 checkpoint checks; all 106 captured PNGs are
byte-identical. The frozen verification workspace is `build/ds-dialogue-verify`.
Its `build/ds-dialogue-verification.json` binds the cartridge hashes, linked
text checks and frame comparison. `build/dialogue-entry-profile.json` records
the load measurements.

The full ARM unit cartridge passes 494,173 assertions with zero failed suites
through `tools/checks/emulator_test.py --unit` in mGBA 0.10.5 Qt. Its immutable ROM
SHA-256 is `b9f5000e80b8264086016428e03af1b6b4d795f775a821da0110a4b802e9707e`.
The unit report is `build/ds-dialogue-verify/build/core-tests-test-report.json`.

The existing Arena shop controller replay passes all 12 checks on the final
cartridge. Final readability edits produce identical playable cartridge bytes.
