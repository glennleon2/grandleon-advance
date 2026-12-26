# DS Extras discovery and access

`tools/nds_extras_unlocks.py` binds these rules to the decoded USA ARM9 and
Extras overlay SHA-256 identities. Its output is
`build/generated/nds/extras-unlocks.json`. Focused Ghidra ARM listings are
retained under `build/re/nds/extras-*.txt`; they are generated pseudocode and
assembly from the shipped program. The current Windows REA provider rejects
raw ARM targets, so these questions use the already bundled Ghidra directly.

Only Bestiary has an in-game menu route. All eight sections are title Extras
entries for an occupied selected save. The native Extras initializer at
`0x021232E4` enables a section when it has discovered content. The home button
renderer at `0x02124E2C` displays `???` for a disabled section, rather than its
name. The initializer registers the introduction movie, making Theater usable.

Theater has ten display rows. They use source movie bits
`0,3,4,5,6,7,8,9,1,2`; ending index 0 additionally registers movie bit 1,
and ending index 12 registers bit 2. These flags occupy DS state
`0x2486..0x2487`. Opening a movie in Theater is distinct from recording its
original story presentation.

The Gallery has **30 selectable illustrations**, using four flag bytes at
DS state `0x2488`. The 40 captions in `ex_illust.msg` include ten movie captions
at indices 30–39. Image 030 is not a thirty-first selectable gallery entry.
Native first character registration at `0x0202A70C` sets gallery bit 0–6.
The completion method at `0x02122AC4` always grants sketches 16–22 and then
illustration 15. If bit 15 was already present before this completion, it also
grants 23–30; only 23–29 are gallery rows. Thus the second completion unlocks
additional gallery illustrations.

Other gallery illustrations are collection milestones checked when opening
Extras. These are native conditions; the online guide's story-based guesses
do not override them:

| Gallery bit | Requirement |
| --- | --- |
| 7 / 11 | Music discovery reaches 30% / 60% of 69 |
| 9 / 13 | Tech discovery reaches 30% / 60% of 116 |
| 8 | Bestiary reaches 30% of 246 and movie bit 4 |
| 12 | Bestiary reaches 60% of 246 |
| 10 | Items reach 30% of 347 and movie bit 7 |
| 14 | Items reach 60% of 347 and movie bit 8 |

The percentage comparisons use the exact ratios. The Bestiary rounds only
values greater than 99% upward before integer conversion; this does not
affect its 30% or 60% unlock boundaries.

Dojo has 116 entries, with 15 discovery bytes at DS state `0x2495`. Single-tech
registration at `0x0202C798` uses `character * 8 + techIndex` for the character's
known-tech bits. Native tech IDs 1–116 correspond to discovery indices 0–115;
normal Attack is excluded. Image filenames are not a sortable tech identity:
the exact 116 pair bindings come from overlay table `0x021522BC`. The Gallery's
30 image pairs come from `0x0214EF30`.

Treasure Atlas discovery is based on collection milestones, **not visiting an
era**. It stores eight persistent region bits at DS state `0x24D2`:

| Region | Requirement |
| --- | --- |
| Prehistory | Azala and Black Tyranno discovered |
| Antiquity | Magus discovered or Magus gallery illustration unlocked |
| Middle Ages | Vynega the Great, Melphyx, Rust Tyranno and upgraded Grandleon discovered |
| Present | Rainbow and Green Dream discovered |
| Future | Mother Brain and Sunglasses discovered |
| End of Time | Lavos Core discovered |
| Black Omen | Queen Zeal discovered |
| Bonus Areas | Dream Devourer discovered |

The script records the exact DS enemy and linear item identities. The port
must translate original inventory identities through its existing explicit
mapping; these are not original SNES item indices.

Atlas geometry reader `0x02138EDC` walks 523 variable records starting at
`0x02141BB4`. Its header supplies the type, world classification, displayed
width/height, and source width in 128-pixel blocks. Three separately counted
child arrays follow. The bitmap width includes padding; it need not equal
the visible width. The image loader at `0x0213BB98` uses the 523 ten-byte
binding records at `0x02148854`. Treating every bitmap as 256 pixels wide
scrambles its tile rows.

The eight era buttons at `0x0213AEC8` use caption indices `42 + menuIndex`.
Selected indices map through the halfwords at `0x02149CC4` to native world
classes `0,1,4,5,6,7,8,9`. Thus class 0 is Prehistory and class 5 is Present.
The world-root lookup at `0x02139264` uses the fifteen halfwords at
`0x02141B94`, giving initial era roots `78,280,116,0,217,349,352,383`.
Antiquity additionally has world classes 2 and 3; Bonus Areas use 9–14.

The B/C child records hold exits as six halfwords: kind, destination atlas
index, x, y, arrival x, arrival y. Traversing their nonzero entries from all
fifteen roots reaches 492 records. All six records naming absent NCG files
are outside this graph. This is an explicit traversal boundary, rather than
an inference that every numeric filename is a selectable map.

The first child array holds treasure markers as kind, source index, x, y.
The coordinates are pixels. For atlas indices 0–383, kinds 1 and 2 select
`ex_item.msg` directly. For later bonus maps, their indices are packed DS item
identities mapped to `itemname.msg`, with special rewards `0x4021` and `0x4022`
using `ex_item` 248 and 249. Kind 3 displays a gold amount; values over 9,999
use `ex_item` 252, the 100,000 G label. The consumer is `0x0213C6E8`.
