# Arena of the Ages

## GBA integration

**Arena** on the title file screen opens an occupied save. The End of Time
route offers the DS choice at tile `(27,16)` from chapter `4D`. Both routes
use the regular map loader and run Atel667 through the field interpreter.
The Stable Master introduces the Arena and offers the four original Smidge
pens. Adoption plays the source confirmation, grants the eight Arena items,
and shows the source starter's HP and Trust in a GBA dialogue window.

The save-point journal merges the 80-byte stable record into the selected
title file. The record keeps the original ten adoption bytes and adds the
training state. A found training item updates the inventory and Item Guide
in the same save. The story location, party state, and other saved data come
from the most recent committed record. An End of Time visit stays in the
running story and uses the normal save path.

Arena, Extras, and New Game+ use the same framed-window art as New Game.
The file screen includes the window widths used by three- and four-tab rows.
The Stable Master shows the monster's stats and technique elements and offers
training or release. Training spends one supply and takes 180 seconds of
gameplay, less 60 for every battle the party wins; the DS takes 600. The
field script handles departure and return. The saved clock
resumes after a reload, and the outcome is applied once when the Arena is
loaded again. A trip that ends during a visit is applied at once: the monster
is in its pen, the party stays where it is, and an open stable page turns to
the result (`event_arena_monster_home()`). Closing the result hands over what
the monster found. New play records era visits for the destination list. Older
files start with Present and the last saved era when it has a training
destination. The Pit Boss opens solo prize matches and Wireless Adapter
matches. The Arena shop uses the existing shop page and controls, with its
eight source supplies and filtered sell catalog; see [shop bindings and verification](arena-shop-source.md).

On the same occupied file, the title-entry replay measured 462,532 cycles
of map loading in the adoption build and 461,789 with training. The save
merge uses the existing payload and working buffer.
The window and training build is 27,341,428 bytes, an increase of 7,656 bytes
over the adoption build. It uses 249,592 bytes of EWRAM and 30,664 bytes of
IWRAM. Both builds passed 651 checkpoint checks and produced 104
pixel-identical checkpoint frames. The ARM test cartridge passed 459,843
assertions, including the training deadline and single-settlement checks.
The native controller replays are `build/arena-adoption-1.log` through
`build/arena-adoption-4.log`, `build/arena-title-save-merged.log`,
`build/arena-exit-title.log`, and `build/arena-exit-field.log`. The
title exit replay cold-loads the saved Smidge before leaving. The field
exit returns to location 464 at pixel `(440,272)`.

The End of Time shows the DS's tenth pillar of light on tile `(27,16)`, a copy
of the Leene Square pillar (Atel283:0503). It stands there from the first
visit, as on the DS, and A opens the Arena from chapter `4D`, once Spekkio has
taught magic. A party that leaves the Arena comes down on it (Atel283:06A5).
The native script of the room is the original's, so `show_arena_gate()` and
`arrive_from_arena()` add both.

The training replay navigates the stable, rejects an unavailable era, spends
a Slops, waits the full interval, saves, and cold-loads the return sequence.
It checks the HP gain and waits for field control to resume.

## How a match is played

The Arena is an optional side game: one short match, one decision at a time.
These rules differ from the DS release (DIV-017 in
[source-divergences.md](source-divergences.md)).

### The cheer

The two fighters act on their own when their gauges fill, and the DS leaves the
player nothing to do between items. A cheer gives the wait a decision.

- A match has three cheers for each side, and a monster can be cheered once in
  each of its turns.
- The own gauge has a mark 5 of its 104 pixels wide. It takes one of 64 places
  each turn, anywhere between 23 and 89 hundredths of the gauge, and shows from
  the start of the turn. Pressing A while the end of the fill is in the mark is
  a **good cheer**: that turn the monster uses the readied item without fail,
  even when confused, and its damage or healing is multiplied by 7/5.
- Pressing before or after the mark spends the cheer and does nothing else.
- Not pressing costs nothing, and the cheers stay for later turns.
- A press during the monster's own action, or while the item window covers the
  gauges, is not a cheer.
- The gauges stand still while the rival acts. A press then is ignored and costs
  nothing, so a fill that stopped in the mark gives no free cheer. Only the first six
  frames still count, for a press already on its way.

The fill crosses the mark in 160 to 190 ms at every speed from 18 up, which are the
speeds the species start with. One pixel after the mark still counts, because a press
answers a picture one refresh old. A slowed monster's gauge takes twice as long. The other
decision is which three of about ten turns to cheer. An item turn, most of all a
technique of the monster's own element, gains the most, because the cheer both
removes the chance that the item is ignored and strengthens the result. A
monster with little Trust gains more there, so the cheer does not only help the
strong. Saving all three can also end with a cheer unused.

The mark moves across most of the gauge, so each turn has to be read and a learned
rhythm does not carry over. It leaves the start free, about 0.7 seconds, to see where it
stands. Its width, and with it the time to press, is the same
at every place. The place is drawn from the match's shared generator, so both
consoles of a link know it, but only the own mark is shown.

Alternatives that were measured and rejected:

| Rule | Reason |
|---|---|
| One cheer in every turn, x1.25 | Perfect play wins 72 of 100 even matches, and every turn demands a press |
| Three cheers, x1.5 | Average play gains 20 points in the first tier |
| A mark of 10 pixels | 290 to 350 ms to press: average timing hit it on 84 of 100 turns, almost as good as perfect |
| Three cheers, x1.25 | About half the gain; hard to notice in the last tiers |
| A penalty for a bad cheer | Losing the cheer already makes mashing worthless; a penalty punishes trying |
| A cheer that fills the gauge | Changes the turn order, which is hard to see and hard to agree on over a link |

### Balance

`tools/checks/arena_balance.py` repeats the formulas of `src/bonus/arena_match.c` for each tier with
the class that suits it. A monster is first given the strength that wins the
stated share of matches without cheering, and then the same matches are played
with each kind of cheering: 4,000 matches for each figure, so a figure can be
off by about 1.5 points. *Poor* timing has a spread of 200 ms and hits the mark
on 32 of 100 turns, *average* 100 ms and 58 (both forget one turn in ten), and
*perfect* always hits. The model does not depend on where the mark stands. A
player whom the moving mark puts off shifts towards the column to the left.

| Win rate, no items | Never | Mashing | Poor | Average | Perfect |
|---|---:|---:|---:|---:|---:|
| Stronger rival, mean of six tiers | 23 | 23 | 26 | 28 | 32 |
| Even, tier 1 | 69 | 69 | 76 | 80 | 83 |
| Even, tier 2 | 50 | 50 | 56 | 61 | 65 |
| Even, tier 3 | 48 | 48 | 49 | 51 | 54 |
| Even, tier 4 | 54 | 54 | 58 | 60 | 64 |
| Even, tier 5 | 47 | 47 | 50 | 53 | 54 |
| Even, tier 6 | 50 | 50 | 52 | 52 | 55 |
| Even, mean of six tiers | 53 | 53 | 57 | 59 | 63 |
| Weaker rival, mean of six tiers | 74 | 74 | 78 | 80 | 82 |

With one of each supply in use, the means are 27, 27, 30, 32 and 34 against a
stronger rival, 49, 49, 51, 53 and 56 in even matches, and 77, 77, 79, 81 and 82
against a weaker one.

So average cheering is worth 4 to 6 points in an even match, perfect cheering
does not turn a clearly stronger rival around, and mashing equals never
cheering. Without cheers an untrained monster of the tier's class wins about 98,
89, 80, 47, 65 and 42 of 100 matches in tiers 1 to 6, so the early tiers need no
cheering.

### Shorter waits

Both gauges fill in seven tenths of the DS time. A match lasts 45 to 77 seconds
on average, against 63 to 88 before, and 95 of 100 end within 132 seconds.

### What the screen shows

The mark is two posts with rails across the gauge, so it reads by shape as well
as by colour. It and the line `A: Cheer (3)` above the own panel show only while
a cheer can be given. A press colours the mark and changes the line until the turn
is over: green and `Good cheer!` in the mark, yellow and `Close!` within four
pixels of it on either side, red and `Miss!` further off. A close press is still
not a good cheer. The next turn's mark is white again. Without cheers left both
are gone. Nothing blinks and nothing asks for a press. A readied item is named in the same line,
because it is what the choice depends on. The line is in the empty floor above the
panels, below the monsters' feet. A rival's good cheer shows in the same way as
it takes effect. The rival's readied item is never shown.

A good cheer also sends a heart up from the monster's head for 48 frames: the small
one, then the large one as it rises 10 pixels, then the small one again. The rival's
rises with its action, when its cheer shows. A tall monster's heart stays below the
message box. The hearts are the pair that Charm throws on the SNES (tiles 2 to 5 and
18 to 21 of effect sheet 5) in its pink colours at `D1:4550`.

The preparation page names the rival, its element, where it comes from and the
prize for the tier's first win, and shows the mark with a one-line instruction.
Its buttons have a window of their own above the panels.

A blinded, confused or slowed monster carries the DS game's own picture for it:
a blue cross, a turning star or a stopwatch (`Chara_0180`, animations 10, 19 and
23, in the colours of `ObjPlt_0218`). As in overlay 13 at `021343F8`, a monster
with several shows the last of them. The attack that causes one is followed by
`<name> is blinded!`, `is confused!` or `is slowed!`. Hawk Talon, Shield Cloak and
Feral Wrath tint their user red, green and blue in a slow pulse until its next
attack (`02133DC0`).

The stable and link pages use the field menu's three windows: a title line, the page and
the buttons. The stable's first page has three in the middle: the actions over the
resting monster, and the stats beside them. Select opens the record on a page of its
own: wins, losses, tiers, next class and techs. While the monster is away, its countdown
stands in its place and Select does nothing. The last page before a trip and the one
after it have two narrower windows beside the stats: the supply and era over the
chances, and what came of the trip over the monster or the item it found. The least a
stat can change by is pink and the most is green. The offer page sets the two sides out
as equal columns. The Arena shop has a page for the stable's monster and its stats
beside its stock ([shop-ui](shop-ui.md#the-arenas-shop)). The DS shop shows the monster
under its list, with its wins and HP only.

The item window covers both panels and the 24 rows of floor above them. It and the
panels take several frames to draw, so those rows keep the picture on show until the
next one is whole: `bitmap_held_row` in `src/render/render_menu_art.inc`. The window opens
and closes in one refresh.

### Compared with the DS screens

The pages were set beside the DS game running in melonDS DS 1.4.0 with the same
monster at 9,999 HP and 99 in every other stat.

- The stat record at `020FD780` holds, in order, HP, Strength, Speed, Evasion, Magic
  Defense, Accuracy, Magic, Stamina and Trust, the order of `CtArenaStat`. The names
  on the pages follow it.
- The monster's element picture stands at the end of the title line and on the
  shop's monster page, as on the DS.
- The lists of supplies and eras describe the marked one with the DS lines, rows 88
  to 100 of `wireless1`. An era that is still closed has no line.
- The stable's first page shows the monster, and its record the wins, losses and techs.

The shop panel's three columns leave six pixels or more between a name and its
largest value, nine between columns, and hold the widest resting monster clear of
the text. Every name fits beside every class.

### Drawing cost

The monsters and their marks are hardware sprites over the kept picture, and a
frame redraws at most one changed part of the panels and messages, besides the
gauges. A refresh is 280,896 cycles.

| Scene | Late frames before | Late frames now | Longest drawing before | Longest drawing now |
| --- | --- | --- | --- | --- |
| Arena map, walking, 2,010 frames | 0 | 0 | 146,541 | 146,380 |
| Match, 1,500 frames | 824 | 0 | 965,653 | 193,968 |
| Match with the item window, 1,500 frames | 440 | 0 | 1,010,823 | 249,444 |
| Match, a good cheer from both sides every turn, 1,500 frames | | 0 | | 201,316 |
| The same with the item window | | 0 | | 221,624 |

Moving the marker in the stable draws nothing but the marker. Opening one of its pages
takes three or four refreshes.
The Pit Boss's lesson covers cheering as well.

The end of a match uses the same message box at the top as the actions do, sized
to its text. `Congratulations!` or `Better luck next time!` stands for 90 frames,
or until a press, then the prize or the lost wager for as long, and last
`A: Return to the stables`. Only a press on that last message leaves.

The stat lists write Magic Defense as `M.Defense`, because the full words reach
the numbers beside them. The party's status page uses the same label.

### Training, prizes and the story

- The last question before training lists the range every stat can change by and
  the chance of a new class or a new technique. The class is rolled first and a
  success ends the rolls, so the chance of a technique counts only the trips that
  bring no class. The stable shows the result when the monster is back.
- The stable counts the matches left before the next class can be reached.
- The first win of each tier pays a fixed prize that helps in the main game:
  Strength Capsule, Magic Capsule, Speed Capsule, Golden Earring, Angel's Tiara
  and Nu Arcana. Later wins pay the DS prizes. All six make the stable an
  `Arena Champion`. A challenger pays its own prize and leaves the tier open.
- Each rival has a line about its age, which follows the story and names no age
  the story has not reached.

The six tiers take one bit each at `2EDA` and the last trip's outcome takes
`2EDB`. Both bytes are zero in older files, which therefore start with no tier
won. A trip begun with the DS time ends after the shorter one.

### The link

Each console judges its own player's press against its own picture and sends the
outcome, not the time, so the link's delay cannot turn a good cheer into a late
one. The outcome uses two bits of the command byte that already carries items,
and both consoles apply it in the same match step, at most 12 updates after the
press. The part of the gauge after the mark lasts at least 16. The answer shows
on the player's own screen at once.

A step covers six match updates, played one to a refresh while the next step's
commands cross the link. With one update to a step, a match waited for a full
exchange each time and ran at two fifths of the solo pace over the emulated
Wireless Adapter and slower over the cable. A readied item is sent as before and
never displayed on the other side.

These rules use packet numbers `43544120` to `43544123`. A console that receives
the older `43544110` to `43544113` closes the link before a wager is accepted
and says that the other game has a different version of the Arena. An older
cartridge ignores the new numbers, and its offer page never completes.

An interrupted link ends on the error page after 600 updates without a packet
from the other console. The cable's own exchange of empty words is not a packet;
counting it kept a match waiting after the other game had left.

## DS source

The DS Arena uses location 667 and field program Atel667. The field program
chooses dialogue bank 32 at PC `0367`. The End of Time is location 464 and
uses Atel283. Its DS-only actor 37 polls service byte `0F`, the chapter
threshold `4D` and the lead tile `(27,16)` before offering message 255.
The accepted prompt sets service byte `0E` bit 0 and stages location 667,
tile `(2,13)` with facing byte 1, at PC `1A96`. Its `FF82` handoff selects
field mode 5 and ARM9 callback `0204FBE8`. These bindings are separate from
the Vortex and Time's Eclipse progress checks.

`tools/dream_routes.py` calls `tools/nds_arena.py` during the build. The latter
verifies the decoded ARM9 and overlays 04 and 13, checks the script and map
against the NitroFS inventory, and records all 1,402 structurally decoded
instructions. `build/generated/nds/arena-decoding.json` includes original ROM
offsets and hashes, the six Arena text banks, and 64 monster records. Overlay
13's loader at `0213495C` loads records from `wireless/MonsDat` using a
`0x1090` byte stride. The GBA build compiles the Arena map and event program
through the same scene loader and renderer as the other bonus maps. The
offline manifest retains the raw monster record references, the entrance
actor call sites, and the corresponding field service calls and return
destinations.

The DS dialogue distinguishes training, solo prize matches, and wireless
matches with a wager. Atel667 begins with `FD00` at `0361`. Overlay04 at
`02127634` passes the stable state at `020FD770` to ARM9 `0204CB1C`, which
publishes the active species and variant. ARM9 `0204C6F4` initializes the
state by clearing `8C` bytes and setting bit 1 at offset `5F`. For pending
state 2, the refresh calls the clock at `0202CA08` and compares the result
against the threshold at offset `68` before setting the ready byte at
offset `8C`. The first
adoption offers Flame, Water, Light and Shadow Smidges. Their four field
branches preview enemy IDs 325–328, prompt with messages 66–69, store
species codes 1–4 in service byte `0B`, and set service byte `0E` bit 2.
The starter kit is awarded through eight `CA` calls at PCs `059A`
through `05AF`.

Service byte `0C` remembers what has been said: bit 0 the stable's welcome
(`0B38`), bit 1 the Pit Boss's (`0644`), bit 2 the word about saving (`04D7`,
`060F`) and bit 3 the starter kit (`05B2`). ARM9 `0204CB1C` leaves these bits as
they were, so each is heard once. The GBA build saves all four with the stable.
Files written before bits 0 and 1 were saved get the first from an owned
monster or either later bit, and the second from a finished match. The welcome
offers a rundown at `0483`. Yes and No both end at the word about saving
(`04AE`); a monster is offered at `04E3`, when the Stable Master is asked by a
player who has none.

The page that picks a supply shows six of the eight at once, with a scroll bar,
so that the marked one's description fits below them in the menu font. Scrolling
redraws two rows a frame; the longest such frame measured 236,231 cycles of the
refresh's 280,896.

The species and stat tables are at `02149628` and `02149128` in overlay
13. ARM9 `0204CE5C` reads them to initialize the monster. ARM9
`0204C750` adds the base random rolls, class, destination era, and training
item modifiers before testing for a class change, a new technique, a
species change, or a found item, in that order. The play-time deadline is
600 seconds after departure. The manifest retains the signed modifier
tables, weighted found-item lists, and the native outcome handler
addresses. The field menu writes service byte `0C` bit 5 to start the
departure script. The field marks the monster away with bit 6 and
handles a ready return through bit 7.

Overlay13 at `02130004` calls ARM9 `0204CC10` for result 2 and
`0204CD8C` for result 3. These stable updates cap their counters at 999,
apply stats in the range 0–99 through `0204D588`, and publish modes
`0C` and `0D` respectively.

The iris calls at PCs `09D6`, `09EA` and `09F2` use the same DS handlers
as the Eclipse iris. Exit tests at `0A54` and `0B49` use service byte
`0E` bit 1 to choose between the title and End of Time prompts. The title
path calls `FD01` at `0A79` or `0B6E` and schedules mode `FD`. The field path prepares
location 464 at `(27,16)` before the mode-5 handoffs at `0AAB` and `0BA1`.
The six tier fees are 100, 500, 1000, 3000, 5000, and 10000 G. The
Prize Match choice writes zero to local slot `10` at `0674`. That value
selects `C806` at `08E9`. The Interdimensional Battle choice writes one
at `067C`, selecting `C808` at `08ED`. Its service byte `0D` bit 7 is
set on settlement, which skips the tier-specific refund branch at `08F6`.
The GBA solo preparation screen shows the rival. B backs out and restores
the fee, and the same rival waits at the next visit. Both match types save their completed fee and
inventory changes with the stable record in title sessions.

Overlay13 at `02130F5C` drives the match loop. The two contender records
start at `0214C6E0`, 52 bytes apart. `02134500` initializes the two charge
counters at match-state offset `875E` and their speed-dependent limits at
`8762`. The limit truncates the single-precision result of
`((19 / (1 + Speed) + 3.7) * 60) * 2` to a halfword. `0213C9E4` reads
those counters separately from current and maximum
HP at contender offsets `06` and `08`. Both are drawn as 24-unit gauges.
`02133DC0` dispatches each contender's visual state, while `021349F0`
dispatches main match-mode transitions once the local and mirrored states
agree. The two gauges and the mode selector occupy separate fields.

The solo setup at `0213ADAC` fills both contender records. ARM9 `0204DD5C`
rolls the opponent using the prize RNG and the species list at `0206512C`,
indexed by the requested tier and stable class. It can first select a
class-specific challenger, species 50–55, based on the counter at stable
offset `0A`. `0213B544` then scans the 28 twelve-byte rows at `02148BF8`
by class and tier. It uses tier 6 for those challengers. `0213ADAC` adds
the chosen modifier row from `02148B44` to the opponent's base stats and
copies the adjusted values into the second contender record before
entering the match loop.

The GBA match screen uses framed HP and charge gauges. It condenses the DS
entrance, movement, and attack animation into a short action display.
Source opponent selection, item obedience, rolls, attack calculations,
effect flags, and prize weights feed the match. Ordinary prizes go in the
party's bag. Arena supplies go in the stable. The seven DS-only equipment
prizes are recorded in Arena save data and the Item Guide.

The Wireless Adapter driver uses 32-bit serial login, the adapter's
broadcast and connection commands, and slot-addressed data exchange. The
Arena advertises its own game identifier. Its lobby sends each profile and
wager and requires both offers to be accepted. The match advances once the
two cartridges agree on the commands for a step. Supplies and the wager
are applied when a matching result is received. The fee refund remains in
the field script when a session ends before settlement. [pokeemerald RFU manager](https://github.com/pret/pokeemerald/blob/master/src/link_rfu_2.c)
[Wireless Adapter protocol](https://blog.kuiper.dev/gba-wireless-adapter/)

For emulator play, gpSP's **Link Cable Connectivity** option must be set
to **GBA Wireless Adapter** (`gpsp_serial=rfu`). It carries the adapter data
through Libretro's Netpacket interface between cartridge instances.
[gpSP core options](https://github.com/libretro/gpsp/blob/master/libretro/libretro_core_options.h)
[gpSP Netpacket callbacks](https://github.com/libretro/gpsp/blob/master/libretro/libretro.c)

## Match verification

The solo controller replay entered from the title, canceled a Tier 1
bout for the 100 G refund, then completed a second bout, used Slops, and
received its prize. A save-point write retained the settled fee and the
stable result in the original title file.

Two independent gpSP processes ran the Wireless Adapter replay with Flame
and Water Smidges. Each accepted the opposite wager before fighting. Both
used one Slops. The winner received one Mid Tonic, the loser's stack lost
one, and both controllers returned to the stables. A second replay
canceled at the connected offer screen and verified both fees and wager
stacks were restored or retained.

The verified Arena cartridge is 27,326,668 bytes and uses 249,944 bytes
of EWRAM and 30,664 bytes of IWRAM. The ARM cartridge passed 459,873
assertions, and the checkpoint replay passed 657 checks. The main playable
cartridge also passed both match replays and all 657 checks. Its 105
checkpoint frames match the verified Arena build pixel for pixel. Against
the earlier shared build, only the Epoch world frame changed alongside the
separate world vehicle graphics update.


## Cable and Wireless Adapter connections

The challenge screen selects Wireless Adapter or Link Cable with Left/Right.
Issue challenge uses cable port 1; Accept challenge uses port 2. Both modes
share the same profile exchange, wagers, deterministic match controller,
item reservations and result settlement.

The cable transport uses the multiplayer serial port with the Gen 3 Pokemon
handshake and eight-halfword packet framing described by
[pokeemerald's link controller](https://github.com/pret/pokeemerald/blob/master/src/link.c).
Its checksum covers the preceding two-player transfer. Unchanged application
packets become empty carrier frames, with a retry after 30 menu ticks, so
emulators do not accumulate repeated turns. In gpSP, select **Link Cable -
Pokemon Gen3 mode** for cable matches or **GBA Wireless Adapter** for adapter
matches; these are the core's [connection settings](https://github.com/libretro/gpsp/blob/master/libretro/libretro_core_options.h).

Serial interrupts can preempt VBlank audio work. With a serial callback
active, DMA copies yield after 256 units so bitmap window uploads cannot
hide multiple incoming cable words. The existing DMA path remains in use
when no serial callback is active. No extra audio buffers, sample conversion
or frame decompression are involved.

Two independent gpSP processes completed a cable bout, used Slops on both
sides, agreed on the winner, exchanged the wager exactly once and returned
to the stables. The same build completed the Wireless Adapter bout. These
are emulator checks; a physical pair of consoles has not been tested.

## Match display

The battler names and HP use the existing 5-by-8 port font, centered in each
120-by-32 panel, without player numbers. The longest extracted species name
uses 90 pixels; four-digit HP totals also fit. Names begin at screen y 132,
HP at y 143 and the centered 104-pixel ATB frames at y 153. Fill width comes
directly from charge divided by charge limit; the battle's charge timing is
unchanged. A changed fill pixel invalidates only the Arena display cache.

Empty item rows use neutral RGB555 (21, 21, 21) against the message-window
gradient. A pending or reserved command takes priority and remains gold even
when selecting the last unit reduces the displayed count to zero. Once used,
that exhausted row becomes grey, and A cannot reserve it again. The bottom
strip continues to show the hovered item's description.


The cartridge measured for this change occupies 27,869,868 bytes, with 249,760 bytes of EWRAM and 30,712 bytes of
IWRAM. Cable state occupies 92 bytes; the serial callback uses four bytes and
the gauge cache uses two. The larger font reuses the existing font array.

A 300-frame solo sample measured a median render cost of 80,313 cycles and a
peak of 917,185 cycles, against 79,461 and 886,564 with the compact HUD. The
extra cache invalidations make the wider gauge advance by individual pixels.
Arena entry recorded `g_scene_load_profile` as
`(462080, 6622, 72514, 57340, 318340, 6762)` cycles. Serial-safe DMA requires a
callback check on the existing copy path; no scene source data or expansion
buffers are added to offset it. The transport itself is inactive during entry.

The ARM unit cartridge passed 460,628 assertions. The checkpoint replay
passed 663 checks, and all 106 captured frames matched the verified build
before the final HUD positioning and gauge-width changes. The solo replay
also verified that using the final reserved Slops clears its highlight and
that its empty stack cannot subsequently be queued. Cable and Wireless
Adapter replays both completed on the final cartridge.
