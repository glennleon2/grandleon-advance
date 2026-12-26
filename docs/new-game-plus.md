# New Game+ carryover

The native title menu now offers the original two-stage New Game+ flow after
the committed cartridge completion marker exists: select New Game+, choose
an occupied file, then continue through the battle-mode and Crono-name prompts
to the original opening. B cancels the donor selection. Empty files are skipped,
and the selected donor is read without rewriting any FRAM byte.

The source is the unchanged USA ROM, SHA256
`06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`.
`build/re/rea-new-game-plus.json`, Evidence
`ev_05847662af48763302c11ed94f8ae7c361c422e2912dd5e8dd994d11fce5b40d`,
records FF:FAED and its FF:FBC1 copy table. Rizin's linear disassembly loses
alignment at MVN; the retained raw bytes and original-instruction fixtures
resolve those spans. C2:E6D8 calls this service after selecting a donor.

The two source copy records retain inventory, character sheets and tech
progress (`$2400..297F`), names and gold (`$2C23..2C55`), and the selected
file's magic-unlock byte (`$7F01E0`). The native six-letter names use the
existing eight-byte records; no original five-letter truncation is introduced.
Story flags, roster, location, configuration and elapsed time restart through
the ordinary New Game path. `$7F01CF` becomes `$10`, enabling the original
New Game+ event branches.

FF:FB47 restores each character's equipment from the original CC:0000
template in weapon/accessory/armor/helmet order. The previous pieces return
to inventory under the original bag capacity and 99-count rules, and held
template pieces are spent. Ayla retains her current fist instead of receiving
her opening weapon. HP and MP recover through C2:8D05/8D45. FF:FBA0 then
removes items whose original metadata has bit `$10`, including story equipment
such as the Grandleon; this is a flag check, not a guessed key-item ID range.
The native scan retains the original `$F2`-slot boundary.

`python tools/checks/test_new_game_plus_rom.py` passes four source suites: exact
copy-table selection, per-file magic bits, all 241 nonzero item flags and the
scan boundary, and all seven characters' template equipment/HP/MP leaves.
These execute original instructions in isolated scratch memory and never
patch the source ROM or a live game.

The native save tests exercise completion gating, selected-file validation,
rejection of damaged donors before live-state mutation, full stat/tech/name/gold
carryover, story/roster/time reset, equipment return, story-equipment removal,
Ayla's retained fist, recovery, and an unchanged complete FRAM digest. Menu
tests cover donor selection, empty-file skipping, wrapping and cancellation.
Their ARM result is part of the current combined verification run; passing
source tests alone do not establish title/controller behavior.

The final controller route now passes 123 checks through donor selection,
cancellation, file3 carryover, both setup prompts, the original world opening
and waking in Crono's bedroom. It preserves every FRAM byte and observes a
984/1536-byte application/audio stack high-water mark. Its completion marker
and donor files are explicit prepared fixtures. The exact cartridge identity
and combined ARM result are recorded in
`build/re/remaining-port-verified-20261028.json`.

The completion marker is still written only by an ending handoff. Ordinary
late-story saves cannot unlock New Game+ by chapter number. This work does
not establish an earned New Game-to-ending playthrough, complete endings,
or physical GBA validation.
