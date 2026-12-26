# Deathcreeper's native AI entry

The shipped `PS_BIN/MonActTable/MonAct_264.bin` has a legal native normal-entry
path despite falling outside the ordinary four-byte-record parser. The native
planner starts at byte 0, dispatches two condition slots at offsets 0 and 4,
and selects the action group at offset 6. No source byte is removed or repaired.

This conclusion is derived from static ARM control/data flow. It has not been
replayed in a DS emulator, and assumes the normal planner path without the
confusion/berserk script override.

## Exact artifacts

| Artifact | SHA-256 |
| --- | --- |
| NDS ROM | `46df8e729e5f0d67ad382ff208d803efd88154a16b39e820d318bb1a1e7549d5` |
| Decoded overlay 03, loaded at `0x021216E0` | `82658380dfe96179f1b2b344a46f770edea263dd64a7116d57482166278721be` |
| Decoded ARM9, loaded at `0x02000000` | `4c5b89f97ef65ff14f0da9b3b27412857f875e8b2f9bd4b29233ce2379dddfb5` |
| `MonAct_264.bin`, 61 bytes, ROM offset `0x05091A00` | `ef52756fc4f65a824451127d5e6a5863fe18f164ed74a378daa9fe323dc85895` |

The file begins:

```text
offset  00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D
bytes   FE 00 00 00 00 FE 02 5A 00 05 00 00 00 00
```

## Native path

1. The loader at `0x02131670` copies the complete resource. The ID lookup at
   `0x0213170C` returns its concatenated-buffer base unchanged. The normal
   planner root at `0x02135164` calls initializer `0x02141CD0`, which stores
   that base as the original condition base and current cursor.
2. `0x02141D70` reads byte `base+4`, which is `00`. The comparison with `FE`
   and branch at `0x02141D8C` set state byte `+0x42E` to 1 when the byte is
   **not** `FE`. Thus Deathcreeper enables the second condition slot.
3. The first opcode is `FE`. ARM9 helper `0x020302E8` shifts a byte left,
   truncating to eight bits; the initializer then shifts right by one at
   `0x02141E10`. The effective index is
   `((0xFE << 1) & 0xFF) >> 1 = 0x7E`. It exceeds the highest condition
   index `0x28`, so `0x02141E20` branches to default address `0x0214200C`
   without calling a condition handler.
4. The default path tests state `+0x42E` and proceeds to the enabled second
   slot. `0x0214203C` adds 4 to the original base and `0x02142054` stores
   the resulting current cursor. `0x02142074` reads byte 4, opcode `00`.
   Dispatch case `0x02142148` calls unconditional commit helper `0x02135294`.
   This handler reads no condition operands.
5. The commit helper loads current cursor 4 at `0x0213530C`. The scan
   **increments before reading**: `0x0213532C` advances to 5 and
   `0x02135344` reads `FE` at 5. It does not scan the `FE` at byte 0.
   `0x02135364` increments once more and `0x0213537C` stores action pointer
   6 in state `+0x4D4`.

The second slot's nominal span is 4..7, but only byte 4 is read as its opcode.
Byte 5 is the delimiter, and bytes 6/7 are the first action's opcode and low
tech-ID byte. The JSON separates nominal slot spans from actual reads and uses
one ordered source-token stream:

| Stored token | File offsets | Native role |
| --- | --- | --- |
| `condition_default` | 0..3 | Reads opcode at 0; dispatch index `0x7E`, no handler |
| `condition` | 4 | Reads opcode `00`; nominal slot width 4, no operand reads |
| `conditions_end` | 5 | Commit scan's delimiter read |
| First `action` | 6..13 | Tech `0x5A`, target selector 5, announcement ID 0 |

This layout is enabled only by explicit profile `monact_264_native_entry_v1`
and the exact full-payload SHA-256 above. Arbitrary leading-`FE` programs and
changed copies of this file continue to fail the ordinary parser or the
profile's identity check.

## Decoded action records

The first section has tech records at offsets 6, 14, and 22, with IDs `0x5A`,
`0x1B`, and `0x9C`, followed by a physical-attack record at 30. The `0x9C`
record references announcement `0x5E`; the matching announcement row reads
`Grudge`. These IDs are separate namespaces; announcement rows must not be
looked up using tech IDs.

The first section ends at `FF` offset 35. The second section starts at 36,
with a party-member-count-at-least-three condition and a non-attack record,
then an unconditional block containing tech `0x31` at offset 51. Target
selectors and the full battle scheduling/state behavior remain partially
decoded; the output does not equate listed records with one emulator-observed
turn sequence.

## Retained proof and verification

The REA observations are exported in
`build/re/nds/ai-prefix-rea-evidence.json`. The focused records are:

| Observation | Evidence ID |
| --- | --- |
| Normal planner root | `ev_c00456593584c037f874bafc0b2efdd5699b999ddcbdbd02dd4abbe3bd35ea53` |
| ARM9 byte-shift helper | `ev_8eeeffedbff49ea3a1d0d4ff6d24a78a75d5de86d7eb6fa90a445e911a1eb213` |
| Raw loader and condition flag | `ev_b78496e64faec57a07b63e96585f64701f1b5234cc9b1b641adbdea74c11e27d` |
| First/second dispatch and commit scan | `ev_cfb714e20a9c230b0b082fa5d96809e179df49b2561bd2f2d428b20c1b0b3fbe` |
| Default-to-second-slot path and commit guard | `ev_dabd82144a87440522a88f7d716139bccacfbe443c5731f771a88727c301d326` |

`python -m unittest discover -s tools -p test_nds_ai.py -v` passes eight tests.
They check all 333 slots, full token-to-source byte reconstruction, the exact
native read/scan offsets, profile hash rejection, widened real boss IDs,
embedded delimiter operands, four-way choices, stat pairs, and malformed
input bounds. Structural coverage is 329 nonempty programs, including all
40 added DS programs; 328 use the ordinary layout and one uses this profile.
