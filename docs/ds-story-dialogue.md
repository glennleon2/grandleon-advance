# DS story dialogue and restored wording

The main story defaults to the English DS script extracted from the verified local
`Chrono Trigger (USA).nds`. The GameFAQs [DS transcript](https://gamefaqs.gamespot.com/ds/950181-chrono-trigger/faqs/55424)
is a reading reference. It is not parsed into the cartridge: the ROM supplies
optional branches, message identities, substitutions and page controls that a
linear transcript cannot establish.

This is an intentional presentation divergence, DIV-005. Do not replace these
messages with the SNES translation when auditing original-game accuracy.
The DS script uses Grandleon, Gran and Leon.

## Translation setting

Settings → Translation selects DS or SNES in each save. Bit 3 of $2992 is
clear for DS, including new games and existing saves. Left, Right or A switches
the script. The next field message uses the selected translation. DS-only
scenes and the added 1999 A.D. rooms have one script.

Item names follow the setting too. `shop_item_name` gives the name for the bag,
equipment, shops, battle lists and messages, Arena prizes and wagers, and the item
in a found or received message. SNES item names come from CC:0B5E. The Extras pages hold DS names in fixed text (Drop and Charm rows,
treasure labels, item titles), so `extras_expand` replaces each one with
`shop_snes_name_at` as it draws a line. The Extras menu reads the setting of the
selected file, and the field menu's Bestiary that of the game in play. Items that
only the DS has keep their names, as do item names written into the dialogue of
DS-only scenes. SNES tech and enemy names come from CC:15C4 and CC:6500.
The extractor expands compressed spacing and abbreviations for display.
Battle lists, targeting, learned-tech notices and the Dojo share the tech table.
The sword, spirits and final triple tech read Masamune, Masa, Mune and Mastermune
in SNES mode. Places and most descriptions remain shared.

For SNES, the B8 table and message index select the original string through
the bank-relative pointer at C2:57E7. The extractor keeps the original pauses,
numeric and name markers, and item names from CC:0B5E. The Factory, Epoch,
party menu and automatic window placement have handheld control instructions.
Speaker captions in capitals use the same portraits as the DS captions.

The source line indent is removed before reflow. The renderer indents
continuations and wraps the substituted words across three rows. The 179
choice messages carry their original first and last answer rows. Logical
row advances keep the result values intact when a prompt fits on fewer
lines or its answers move to a new window.

## Bindings and runtime behavior

`tools/story_text.py` binds all 26 original dialogue tables to their DS banks
using matching Atel script IDs and B8 bank-selection instructions. The extractor
checks script and message payload hashes, rejects ambiguous bindings and unknown
controls, and supplies a DS alternative for each of the 4,341 original messages. The generated
`build/generated/nds/story-text.json` records each binding and its script witnesses.

The original 489 SNES event programs, function pointers, branch conditions,
inventory operations and result values remain intact. DS page boundaries and
32-frame text delays are presentation choices; event wait instructions still
come from the SNES. Ordinary DS prose line endings become spaces so the renderer
wraps whole words using the actual proportional glyph widths. The text area is
178 pixels, with 168 pixels after speaker or choice indentation, and at most three
rows per displayed page. Lists, blank lines, speaker changes, lyrics and explicit
page controls retain their structure. Prose beside them still flows: a line joins
the one before it when that one ends mid-sentence or fills its row
(`_flow_structured`, `tools/dialogue_layout.py`). Renameable names expand before layout.

A page that needs more than three rows breaks after its last whole sentence
(`dialogue_cut_page`, `src/render/render_window.inc`; `page_windows` in the layout tool
follows the same rule). A lower-case word after a quoted "!" goes on with the sentence.
Without a whole sentence the page breaks after its last comma or semicolon, and without one
of those its whole third row opens the next window. What closes in the first half of the
first row does not count, since it would leave a window with a few words. When the last words of
such a page and the page after it fit one window with any names, the extractor joins
them, so no window opens for a line that had room (`_join_overflow`).

DS prompts retain the SNES choice-result line numbers through zero-height logical
row advances instead of empty displayed lines. A question and its answers share the message
window: one answer to a line where the three lines suffice, else two to a line in level
columns, where Left and Right change the column (`dialogue_arrange_answers`). Answers too
long for that use a small window in the screen's lower right corner, or the upper one while
the box is at the bottom (`src/render/render_choice_window.inc`). In the Arena of the Ages
a pair of answers shares one line under its question; the tiers and the kinds of battle use
the small window. Of the 229 other questions, 34 need it without
portraits and 30 with them. Its tiles are composed for its own
height, with the whole brightness ramp, by `tools/make_answer_window.py` (28 KB). Answers
that are a message of their own follow their question by themselves and join it in the open
box (`event_dialogue_answers_follow`).
Option order and option counts are checked.
The three-line window and measured glyph advances follow the established approach
in [pokeemerald's text renderer](https://github.com/pret/pokeemerald/blob/master/src/text.c):
its explicit newline/page controls and placeholder expansion remain distinct from
glyph measurement. This port additionally flows DS prose at extraction and wraps
it to the handheld window at runtime.
Item substitutions use the SNES inventory selector; numeric substitutions retain
the original parameter widths. Bonus scenes keep their DS inventory selectors.
The window-position tutorial describes automatic placement instead of offering
the DS Y-button override, which the handheld renderer does not implement. Epoch
instructions retain the existing R-button and Control Pad adaptations.

Every renameable character and the Epoch use the shared runtime name markers.
Restoration entries may use `{Crono}`, `{Marle}`, `{Lucca}`, `{Robo}`, `{Frog}`,
`{Ayla}`, `{Magus}` or `{Epoch}`; these are converted to markers at extraction.
Literal default character names in the DS dialogue are converted too. Frog King
remains a fixed monster name, and the Chrono Trigger item keeps its fixed title.
So do the techs and items named after a character's kind (Frog Squash, Robo Tackle).

Text outside the event machine holds a renameable name as one letter, `0x13` to `0x19`
for the characters and `0x1A` for the Epoch, which `src/event/name_letters.c` expands: battle
messages, the enemy Magus's name, overworld and save labels, and the Extras guides.
Their widths are checked with the widest names a player can type.

## Restorations

`data/dialogue-restorations.json` contains 27 source-keyed edits and shared label
restorations. Each edit identifies a DS bank and message index, requires its
matched wording exactly once and records a subject. A source mismatch fails the
build. `tools/dialogue_restoration.py` applies the same catalog to original-story
and shared bonus-scene dialogue.

The coverage follows the specific examples in the Chronicles
[censorship listing](https://scalar.usc.edu/works/chronicles/censorship-snes):

- [Profanity](https://scalar.usc.edu/works/chronicles/profanity-snes): the bridge
  soldier, Vynega's outburst, the complaint about Vynega VIII, Dalton's guard duty,
  the prison guard, Janus's description of the Queen, the Chancellor's accusation
  and Frog's relief after Crono's return.
- [Sexuality](https://scalar.usc.edu/works/chronicles/sexuality-snes): Flea's
  affectionate greeting, hearts and big-sister persona, Spekkio's description of Ayla,
  Lucca's response to Ayla, and the breastfeeding conversation. DS wording already
  conveys Ayla's attraction to both men and women and Flea's gender exchange, so
  those passages keep their DS wording. The garment labels are **Mayoné's Bra**
  (マヨネーのブラ), **Vynega's Undies** (ビネガーパンツ) and **Alluring Bra**. Vynega,
  Mayoné and Soizo are named after the Japanese script (DIV-003). The SNES descriptions, `???` for the undies and
  `Magic Defense +12` for the bra, have the same content as the Japanese text according to the
  [Kajar retranslation port](https://github.com/rsc-pl/Chrono-Trigger-DS-KWhazit-Fan-Translation-Port),
  so they are unchanged.
- [Religion](https://scalar.usc.edu/works/chronicles/religion-snes): Lavos's divinity,
  Zeal's divine light, Robo's holy relic and Fiona's Temple. The element keeps the DS name
  **Light**, with narrower rounded badge lettering and a softer border. **Shining** replaces
  Luminaire and its description specifies holy damage. The DS script already
  identifies the planet in Gaspar's final speech. The speculative identity of the
  being behind the Gates is kept ambiguous.
- [Alcohol](https://scalar.usc.edu/works/chronicles/alcohol-snes): the fair's beer
  contest, Taban's festival drink, Toma's order and grave offering, Marle's tipsy
  dancing, and the tavern patron's drinking. Existing DS intoxication, skull-smash
  and tavern dialogue remains. Cafe labels become Tavern.

The item is **Toma's Saké**, including the acute accent. It must not regress to
Toma's Pop, Toma's Spirits, or an unaccented spelling. Shared item catalogs,
inventory messages and Extras use that name. The English game font represents
`é` as byte E9, with an added glyph in every font; C compilation uses
`-fexec-charset=ISO-8859-1`. The small font is generated into
`build/generated/ui_font_small.c` by `tools/make_small_font.py` during every build.

These edits adapt the listing's examples to the DS translation. They are not a
complete new translation of Japanese dialogue. Visual censorship and combat
mechanics are outside this text conversion.

## Lines reworded for the window

The `wording` list changes a DS line for the message window. The Pit Boss's "You want to
enter in Tier 1?" (`comu0` 43-48) is short enough for its answers to fit under it one to a
line. The note at Melchior's shop (`kmes0` 108) is signed "-Melchior": the window does not
set the name apart at the right, and Taban's note is signed the same way.

## Speeches timed to music

The `timing` list in the same file changes page breaks and holds, not wording.
It has one use: Magus's three speeches before his fight (`mest1` 90-92, SNES
`374AE0:5A-5C`) use holds near the SNES ones, and "Very well." follows the black winds in
one window. The DS holds are about twice as long and made his poses miss the
entrance of his theme. See
[battle-stage.md](battle-stage.md#the-music-before-the-fight).

## Verification and budget

`tools/checks/test_story_text.py` checks bank coverage, every restoration source,
choice reflow, runtime name markers, inventory selectors and the accented label.
ARM tests render restored names through the production event pager and check the
actual compiled item string. `tools/checks/test_dream_text.py`,
`tools/checks/test_ds_dialogue_source.py` and `tools/checks/test_ds_button_bindings.py` retain
coverage of native DS controls. `tools/checks/dialogue_wrap_test.py` also compares the windows
of every message in the running cartridge with the layout tool's.

The conversion adds no dialogue buffer or runtime decompression. The accent
adds one glyph to each font and one entry to the renderer's glyph cache.
Final cartridge, RAM and checkpoint measurements are recorded with the
verification artifacts in `build/`.

The developer Magus checkpoint holds Up and periodically presses A until battle
entry, accommodating the longer DS conversation. Only its replay inputs change;
the original event program, actors and battle trigger remain intact.

The final cartridge is 24,413,800 bytes (80,264 fewer than the preserved baseline),
with EWRAM at 250,384 bytes (+64) and IWRAM at 29,328 (unchanged).
`build/story-dialogue-verification.json` proves the linked 4,341 strings match
extraction, all 489 original programs and combat banks remain identical, and
existing ASCII glyph bytes are unchanged. The checkpoint replay passes 663
checks: 95 of 106 captures are identical; eleven battle captures differ in
animation or palette phase following DS conversations. Their paired frames
were visually inspected; these timing-dependent captures do not establish a
change in the battle rules or room art.

The full ARM suite passes 494,187 assertions. The focused Python suite passes
71 tests, the native-video asset suite passes ten, and the final corpus wrapping
check passes after extraction. `tools/checks/dialogue_video_test.py` checks 21 actual
Magus, Golem and Gato pages, including three occupied rows, pixel bounds and whole-word
utilization. `build/previews/dialogue-three-lines.png` is native GBA output.
`tools/checks/dialogue_wrap_test.py` lays out every distinct story page in the running
cartridge and checks where each row starts, with constructed messages whose
first, second or third row has no room for the space after its last word.
Such a space ends the row undrawn, so the next row starts at the text edge or the
speaker indent.
The native inventory/Status captures show the accented item name and Light
badge with a renamed character. Scene/frame measurements and their small cache
cost are recorded in [rom-size.md](rom-size.md#ds-dialogue-and-seamless-cloud-presentation).

Line ends before a page's closing wait are dropped when text is laid out, so they cannot
fill an empty page. `tools/checks/test_story_text.py` checks every page.
