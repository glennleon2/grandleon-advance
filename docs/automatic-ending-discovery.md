# Automatic ending discovery

The original cartridge has exactly one field `FF9F` instruction, in script298
at body offset43, used by scene479 after the Lavos victory. The port registers
the earned Ending Log identity there. It then uses a collection-only journal
transaction to retain that progress in the active saved file without changing
its saved location, story, inventory, party, or play time. An interrupted
transaction retains the previous valid bank. Existing collection bits merge
with newly earned bits. A missing saved file is not replaced with an invented
checkpoint.

## Completion data

The DS asks "Save game completion data?" after an ending and adds its Extras to the file
the player picks, which keeps its story position. All twelve original endings instead stop on
their last picture until the power is turned off. The port keeps that picture and then offers
the DS's page (DIV-046):

- Earning an ending sets a flag in RAM (`save_completion_offer()`), which the title clears.
- Once the last picture has been up for five seconds, A, B or Start opens the save page as
  "Save completion data?". Any file with data can be chosen, as often as wanted.
- The chosen file keeps its place, party and play time. Its collection gains what this
  playthrough has recorded and loses nothing, where the DS replaces it.
- B leads to the title. Without any saved file the press leads there at once.
- The active file still receives the ending at the moment it is earned.

`ending_stopped()` in `src/event/ending_stop.c` knows the last picture of the endings that
are field scenes. They visit their last scene up to six times, so it looks for what only the
last visit has: the shown "THE END" sprite `$D1`, or the instruction that one object rests on.
`sequence_host_ended()` does the same for the recorded sequences: `$0A20` holds `$9314` in
FF2A and FF2E, and `$944D` in FF2D.

Dream's Epilogue returns to the title by itself, and the page comes before it. The Dream
Project has no end: its rooms stay open, and Save in the field menu offers the page instead of
an ordinary save, which would replace a file's story with the ending's.

`tools/checks/completion_data_test.py` plays each ending to its last picture, adds it to the
second of two files and compares both files afterwards.

## Which ending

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
