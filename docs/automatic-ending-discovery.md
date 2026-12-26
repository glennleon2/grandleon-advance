# Automatic ending discovery

The original cartridge has exactly one field `FF9F` instruction, in script298
at body offset43, used by scene479 after the Lavos victory. The port registers
the earned Ending Log identity there. It then uses a collection-only journal
transaction to retain that progress in the active saved file without changing
its saved location, story, inventory, party, or play time. An interrupted
transaction retains the previous valid bank. Existing collection bits merge
with newly earned bits. A missing saved file is not replaced with an invented
checkpoint.

The identity comes from original scene82/script9, which follows that victory.
The original Ocean Palace flag, `7F00DD` bit1, selects The Dream Project before
any story comparison. Otherwise, story byte `7F0000` selects the following
one-based DS presentation numbers:

| Story range | Ending |
| --- | --- |
| 00–26 | 3, The Dream Project |
| 27–2C | 4, The Successor of Guardia |
| 2D–53 | 5, Good Night |
| 54–65 | 6, The Legendary Hero |
| 66–74 | 7, The Unknown Past |
| 75–83 | 8, People of the Times |
| 84–89 | 9, The Oath |
| 8A–98 | 10, Dino Age |
| 99–A1, AB–D3 | 11, What the Prophet Seeks |
| A2–AA | 12, Memory Lane |
| D4–FF | 1, Beyond Time, when Crono is in the nine-entry roster; otherwise 2, Reunion |

The tests follow original conditional/jump bytes to the authored destination
for every story value, Ocean Palace state, Crono roster state and Epoch state:
2,048 combinations. `build/re/ending-discovery-router.json` retains the ROM and
program hashes and those routing results. This is isolated source analysis,
not a complete earned playthrough. Native tests additionally execute the
actual scene479 completion instruction, test all original range boundaries,
and exhaust every interrupted collection-write boundary.

DS ending presentation grants gallery bits16–22. It grants bits23–30 only
when bit15 was already present on entry, and sets bit15 last. Music becomes
fully discovered. Beyond Time unlocks Theater movie bit1; Dream's Epilogue
unlocks movie bit2. The port uses its own collection addresses, rather than
copying the DS state offsets. New Game Plus carries the full256-byte port
collection area. A scan of all513 original script packets finds no literal
source address access overlapping `7E2F00..7E2FFF`; native sequence hosts
preserve the existing entire4096-byte saved system span across borrowed-arena
playback.

`event_register_ending` accepts the thirteen source identities for explicit,
verified ending handoffs. Dream's Epilogue has no native Dream Devourer fight
or ending script integration yet, so the port does not award its bit for a
different victory or for viewing the guide. It remains undiscovered until
that genuine handoff is implemented.
