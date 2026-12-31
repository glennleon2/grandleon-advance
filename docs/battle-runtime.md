# Native combat runtime

The October22 implementation turns the original `D8 88 10` canyon request
into a playable three-Blue-Imp fight. Winning and dismissing the results
acknowledges the parked event instruction; the original script sets its own
completion flag and restores field control. Ordinary movement can then take
the west exit into lower Truce Canyon, scene112. The complete game's combat
system is still in development.

The October26 Cathedral foundation adds the original dungeon enemy records,
healing/status/element handling, Mad Bat HP drain and multi-member tech
execution. Its arithmetic and target sets have independent original-opcode
fixtures.

## Implementation

`battle.c` owns eleven compact combatant slots: three party seats and eight
enemy slots. Each retains native values, an ATB latch, cursors into cartridge
AI data, and the field actor to restore. There is no heap, SNES CPU/PPU,
desktop WRAM image, or battle framebuffer. The field's original hardware
backgrounds and OBJ cache continue drawing. The HUD reuses the window's two
OBJ tile buffers and has no continue or quit instructions. The battle camera
frames the whole formation in the134 lines above the party panels, using
original opaque sprite bounds plus the normal actor allowance. Gato's
55-pixel singing head is included before casting. The crop stays stable
while the formation fits and reframes if later enemy movement would clip
it; field coordinates and the saved event camera are preserved. How the view
travels to a new crop is in [camera panning](camera-panning.md).

The SNES battle view extends 256 pixels across and 211 lines down from the
arena origin. The Dalton and Zombor ROM replays both output 224 lines and
blank the final 13. The camera limits both its target and the displayed crop
to the visible area. Aligning the arena to a tile at entry can change this
origin; the view then slides to the new limits. The entire 240 by 160 crop must fit even behind the HUD, which can be
hidden. The SNES camera never moves during a fight, so a
combatant that leaves its screen is meant to be out of sight. The Blue
Eaglets in 600 A.D. Guardia Forest climb off the top before each dive. The
camera used to follow every climb and dive (507 → 476 → 498 → 516 over
three dives); it now settles once at the area's top edge (507 → 496) and
holds.

The field shows 134 rows against the SNES screen's 224, so an action can
spread the formation further than the view holds. When that happens while an
action runs, the reframe follows the action's units: the actor and the
partners of a dual or triple tech, party or enemy (the battle script's roles
0-2, and the actor's `queued_members`), its targets (`hit_set`) and its victim.
Everyone else may leave the view until the action ends, when the whole
formation is framed again.

Oversized formations use that same fair-crop rule at entry and while idle,
as well as during actions. A bottom-aligned idle view followed by a fair
crop at attack startup causes motion without any change in combatant
positions. In scene 304, Nizbel II's formation is 138 pixels tall against
134 field rows: bottom alignment selects Y=92, while the action's fair crop
selects Y=88. The battle now starts and rests at Y=88, so the first attack
does not begin with a four-pixel target adjustment. Genuine movement still
reframes the action. The separate Magus stage retains its framing policy.
`tools/checks/battle_camera_entry_test.py` checks the first twelve action updates
and rejects a camera shift while the combatants' map rectangles are unchanged.

A pose alone does not reframe an action. Aura Whirl spins Crono where he stands, and two
frames of the spin reach two rows lower than the rest. With his feet at the field's lower
edge, in the Guardian's room, each of them asked for a ten-row reframe, which rocked the
view by four rows every sixteen frames. Once every unit of the action has stood still for
16 frames (`battle_action_stands`), a reframe of fewer than 16 rows is ignored. A unit that
moves is followed as before: Cyclone and Fire Whirl on the Guardian keep every camera
position.

On an axis where the chosen units do not fit, `battle_least_cut` in
`src/world/world_battle_view.inc` places the view so it cuts the fewest pixels off them in all,
which is the lowest average. Every pixel the view's start moves past a
unit's near edge, or short of its far edge less the view's length, cuts one
pixel more, so the total is lowest anywhere between the n-th and (n+1)-th of
those 2n values. The search is an insertion sort of at most 22 values. When
that range is a tie, the end that leaves fewer units wholly out of view wins;
otherwise the view stays where it is. Sword Stream is such a tie: Crono's
leap peaks near the SNES screen's top while Frog stays on the ground, more
than 200 rows apart, and each row that shows more of one hides as much of the
other. Without this rule the view kept the lowest feet, so X-Strike lifted
Crono and Frog out of sight above a member at the bottom, and Ozzie, Flea and
Slash's triple attack cropped Ozzie at the top. The co-actors come from the
battle's own records, not the script's roles 1-2: a dual tech's script names
the third member too, who stands aside, and counting Lucca beside Frog at the
bottom held the view still through Sword Stream. Measured by casting each tech
on a cartridge linked from this tree (camera row; pixels of Crono and Frog
outside the view, averaged over frames that changed):

| Tech, fight | Before the action rule | Now |
| --- | --- | --- |
| X-Strike, Ozzie | camera stays at 740; Crono's top 40 px above the view | camera rises to 692; 4.8 px cut on average, never wholly out |
| X-Strike, Slash | camera stops at 515; Frog's top 25 px above the view | camera rises to 482; 1.8 px cut on average |
| X-Strike, Gran and Leon | camera stops at 159; Crono's top 27 px above the view | camera rises to 144, the SNES screen's top; 4.3 px cut on average |
| Sword Stream, Ozzie | camera stays at 741; Crono wholly above the view at the peak | camera rises to 702; never wholly out |
| Sword Stream, Slash | camera stays at 515; Crono wholly above the view at the peak | camera rises to 470; wholly out for 22 frames at the peak |
| Ozzie, Flea and Slash's triple attack | Ozzie's top cut; 10.5 px cut per frame over everyone | 4.9 px per frame over everyone |

The triple attack was provoked by having the party attack in
`boss-ozzie-the-great` for 15,000 frames with HP refilled.

The Magus stage (scene 172) keeps its own camera. Measured over 1,400
frames of the eaglet fight: no commit took more than one VBlank, and the
costliest frame used 273,930 of 280,896 cycles.

### Map-header layer scroll during a fight

The field's auto-scrolling layers keep moving while a fight runs. In the
field, C0/9238 adds each layer's map-header base speed (`$1D37..$1D3A`,
signed 4.4 pixels) and any E6 speed to the remainders `$1D3D..$1D40`.
During a fight, C0:188C (the field loop's `$0117` bit 0 branch) calls
C0:2C41 on every frame. That routine runs with DP `$0100` and DBR `$7F` on
the battle's saved copy of the field page (`$7F:3415` = `$1D35`). For each
detached layer (BG2: bit 1, BG3: bit 2) it adds only the base speed to the
remainder and moves the layer's position (`$7F:346B` = `$1D8B`). It writes
the result to the battle's scroll shadows `$7E:2C74/2C76` (BG2) and
`$7E:2C78/2C7A` (BG3). E6 speeds are not applied.

The Flea room (scene 173) is where this shows. Its map header bytes 1..3
are `10 56 00`: BG2 is detached and drifts 2 px right and 1 px down per
frame, the starfield behind the real Flea fight. On the SNES attract demo
(the oracle run of the USA ROM from power-on), BG2 moves 20 px across and
10 px down every 10 frames, both before and while `$0117` bit 0 is set. It
continues from the same position when the fight ends.

The port's world tick returns from its battle branch before
`background_tick`, so the starfield held still for the whole fight.
`battle_background_tick()` in `src/world/world.c` ports C0:2C41 onto the same
state the field uses (`system[0x1d35..0x1d40]` and `background_scroll`),
and runs on every battle frame that is not paused. Start's pause holds it,
as it already holds the field palette clock.

In the `boss-flea` checkpoint the first fight is the decoy. The starfield
fight starts after it and its cutscene. There, BG2's `background_scroll`
now moves +2 X and +1 Y on every frame, as on the SNES. Before the change
it did not move, and the top of the frame stayed the same for 70 frames
apart from the sprites. Other fights whose map header gives a detached
layer a speed now move in battle too, because C0:2C41 is generic. In the
checkpoint replay that is King Dalton (scene 377: BG2 4 px down per frame,
the clouds under the Blackbird), Mammon Machine (scene 422) and both Lavos
fights (scene 467). A detached layer with zero speed, such as the Magus
stage's BG3, does not move.

### Bystanders during a fight

An actor in the room that is no combatant keeps its idle loop
(`battle_bystanders_tick` in `src/world/world.c`). The SNES holds its pose; see DIV-012
in [source-divergences.md](source-divergences.md).

## DS-style HUD

The layout follows the Nintendo DS battle screen.
Each battle chooses the side of its status strip, as on the SNES: op
D8's first operand ($2989) bit 1, latched at CF/FB86 into $00EC for the
HDMA band presets, puts it at the bottom when set (Gato, $92) and at the
top when clear (the canyon Imps, $88). The one-line message, Tech/Item
Info and result windows take the other side, and the camera frames the
formation in the 134 rows the strip leaves free.

Each present member has a 72x26 stone panel in that strip, the row
centred (three panels span 216 pixels, the width of the list window): the original
16x16 save-screen face (FF/E55C + 0x80 * id, palette FF/CC84 + 0x20 * id;
see [reverse engineering](reverse-engineering.md)), HP and MP as
current/maximum (HP turns yellow at a quarter, grey at zero) and a 64-pixel
ATB gauge one line below the face (hidden with Settings' Battle Gauge Off). Boxes have a bevel: dark outer line,
light top/left and shaded bottom/right inner lines. A ready member's panel
draws its top/left inner line in gold pulsing to pale yellow (32 frames),
visible on every window colour, with its bottom/right in a darker gold
(five eighths of it) that pulses with it; the ATB trough shares the text
shadow so that shade has a palette slot;
A turns that panel into its action menu: Attack and Tech on the top line,
Item and Combo below them. Tech and Combo dim while nothing in them can be
chosen (too little MP, partners not ready) and light again as soon as
something can, MP restored mid-battle included. A dim command cannot be
chosen and the cursor never rests on it: sideways it stays put, Up/Down take
that line's left entry, and a remembered dim command reopens on Attack.
Combo is absent until the party has learned a dual or triple tech (the
$283E-$285B bits C1/F258 sets; there is no other story flag), and in a party
of one. After that it is dim while nothing in it can be chosen (partners
downed or not ready, MP short), and the cursor skips it while this member
has none at all (Down from Tech then reaches Item, and Up returns to the
column Down came from).

An enemy tech that names itself shows the SNES name box in the top window:
the record's last byte (C1/9B2A) selects one of the 227 battle messages at
CC:CBC9, shown whole as the SNES shows it ("Lock All / Can't use techs or
items!", checked against the original renderer with Rubble). CD/0295 holds
the turn 11 frames before the action starts and the box stays CD/019D's
dwell for the Battle Messages setting (160 frames at the default); the same
message still showing opens nothing. The box takes the window over target
names and Tech/Item Info. Gato's song and the Blue Imps' tech carry no
message, so none of the current encounters shows one.

Tech, Item and Combo lists open in place of the panel block: one 216x26
window, centred, with the normal border, two lines of two entries (name,
then the member's own MP cost or the item count). The SNES list shows three
lines of one entry; two columns are what the widest Chrono Trigger DS names
allow in the HUD font, and 216 is the narrowest window that still holds
them. Measured with the port's glyphs, the widest tech is Antipode Bomb III
(74 pixels, a combo), the widest single tech Proximity Bomb (61) and the
widest battle item Athenian Water (62). A column is the cursor and its gap
(6), the name, a 5-pixel gap and a two-digit cost or count (9); two of the
widest with 8 between them, 5 before and 12 after for the scroll marks and
bevel make 213, rounded to whole tiles. Items and single techs alone would
fit 192; all three lists share 216. Three columns would need more than
the screen's 240. Left/Right step through the entries in reading order and Up/Down change line in the same column, both wrapping; the
window scrolls by line and shows scroll marks at its right edge. Techs that
cannot be chosen are dimmed with their cost (the SNES grey pass, C1/0EE1).
A tech of an element has the original star before its name: the first byte of
its record at `CC:15C4` is the star tile `2F` (26 single techs). It is the
menu font's own tile, centred on the capitals, 10 pixels before the name, and
it dims with the name. The dim ink is a neutral grey, (21, 21, 21) in RGB5, the same as unavailable
menu text; the light blue belongs to the HP/MP labels and gauge highlight.
The cursor passes over them and a list opens on its first usable entry; if
one greys while under the cursor, A says why (Not enough MP, Partner isn't
ready) instead of opening targeting. MP costs come from CC/253B through each participant's
effect record and include the Silver/Gold Stud discount (C1/CBF6).

Combo follows the SNES records rather than a fixed list: C1/CA1A takes the
learned duals ($283E bits) whose two characters are both in the party, one
of them this member, six at most; C1/CCCB then the first learned triple
($284D) with all three present. The Combo window keeps its Double/Triple tabs
inside the same 216 pixels as a narrow column, 2x over 3x, with 3 pixels
before the cost and 4 between columns. 3x appears only with three members.
L and R turn to the other tab only when it has something usable (a downed
partner greys the Triple tab), and the list opens on a usable tab. The open
tab is drawn in gold, the other in white while L/R can reach it and dim while
it is greyed. Everything the menu greys (Tech, Combo, both tabs, each list
entry, partner readiness) is rechecked every frame, so a partner who readies,
falls, revives or regains MP while the menu is open relights or greys it on
the next frame. While a combo is
under the cursor its partners get gold brackets on the field, as the SNES
points hands at them (C1/180F); with Tech/Item Info off, the top window
lists each member and the MP they pay, a member short of MP in gold and a
partner who is not ready dimmed. A grey combo needs every participant
ready and able to pay, and Grand Dream also needs Frog's Grandleon.
Confirmation reserves all participating ready members as one command.
Dispatch revalidates them and charges every source MP cost once; an interrupted
or unavailable partner cancels the command before MP consumption. Each effect
uses its own participant and original header/extra-effect record. Completion
releases every participant and reloads partner gauges with CC/2BDC/2BEB's
source factors. Aura Whirl and Fire Whirl have native execution fixtures;
Fire Whirl's fixture uses Crono0, Lucca2 and Frog4, preserving Frog's unused
MP/gauge. This is not complete coverage of every dual/triple effect or animation.
Grand Dream's weapon check reads Frog4's Grandleon42, matching CCE602's roster
selection and C1/0FE7's weapon lookup; Robo3's weapon cannot satisfy it.

Targeting draws white corner brackets around every unit the action reaches,
rebuilt each update as the SNES reruns C1/1F79: one target (group 07), all
enemies (08/0A) or all allies (01/04) with no cursor, the radius around the
cursor (12/1A: 3 or 5 tiles, Cyclone), the radius around a party member
(11/13/14/1B), or the cursor's row (0F). The cursor's unit pulses outwards;
the rest of a radius or row holds still, and a no-cursor group pulses
together. The cursor opens on the first seat of the list C1/1F79 builds at
`$99C0`, which is in seat order, except that a tech or item for one member
(00) lists its user first. It keeps its place in that list (`$9614`), so when
a unit falls the cursor stands on the one that takes its place, and past the
end it returns to the first. When the list is empty, such as for a revival with
nobody fallen, targeting does not open (`$9613` bit 7, C1/1498), and it closes
when its last target goes (C1/1564). Down and Right walk forward (C1/1561); the
radius and row groups walk Up/Right forward and Down/Left back (C1/225F,
C1/22F5), and every direction walks a band group forward (C1/2169). Cursor
memory holds the command and the list row of each member (`$A0D8`, `$A866`),
never the target. `tools/checks/battle_aim_fixtures.py` runs the original
routine on 156 random arenas, twelve for each group in use, and
`test_aiming_matches_original` compares the cursor and the lit seats after
every press. The band groups0B-0D use C1/25A3's
two bearing windows with the original atan/sine tables: Slash extends from
the caster; Flame Toss stops at its target. Both preview and dispatch use
the same live set. Original opcode execution independently pins the inside,
outside, beyond-target and16-pixel boundary fixtures.

An attack, or a tech aimed at one enemy or the area around one, whose target
has fallen by the time it begins draws another living enemy at random
(C1/D677, C1/C82D). A tech or item for one member is lost with the turn when
that member no longer suits it, a heal for the fallen or a revival for the
living; it costs no MP and no item (C1/C72B, C1/BC5A).

The top window names everyone reached, cursor first, with
each different creature listed once and repeats counted ("Gato, Blue Imp x2");
if that would not fit, "All enemies" for a whole side or "Blue Imp and 3 more". L/R move the gold rim to the
previous/next member whose gauge is full; with the menu open they close it
and open the same menu for that member, whose panel the previous one gets
back. Inside Tech, Item or targeting the member keeps the turn, and B
closes the menu. Both shoulders held together remain the escape command.

The HUD follows the Window Color setting: its fill texture is the colour's
original fill tiles and its palette that colour's eight window colours,
darkest first, so frames keep the same indices in every colour. Battle and
Tech/Item cursor memory ([settings](settings.md)) restore each member's last
command and list rows.

All of it lives in one 256x64 OBJ canvas. Static parts (stone, frames,
labels, white target and gold partner bracket tiles) are drawn once per battle, one box per frame over
intro frames two to six, into an 8 KiB EWRAM image, and the menu form of a panel into 40 saved
tiles; a redraw is one DMA copy plus, for an open menu, those tiles, then
the numbers, cursor and highlights. Faces (OBJ palettes 11-13, tiles 920-931) and the charging
gauge fill (tiles 932-942, at most four OBJs per gauge) are separate OBJs, so
a charging gauge never redraws the canvas; the panel is redrawn only when a
gauge changes phase.

Victory follows the original canyon fight's messages, measured in the SNES
oracle: "Got X experience points!", "Got Y tech points!" and "Found Z gold!"
(plus a level-up line when one applies), each in the top window
for 47 + 32 x the Battle Messages setting frames (175 at the default 5) or
until A, the next opening 20 frames later. A reward of zero (no gold or TP
from a fight, for example) gets no message. The battle ends as the last one
closes.

The survivors take their victory pose (animation $28) unless bit 0 of the fight's flags,
`$2989`, is set (C1:35A9). Each form of the Lavos shell sets it.

A fighter returns to the field position saved when the fight began. The enemies in
`moves_from_battle_position()` do not: they stay in the scene, and their script's
next move starts from where the fight ended.

| Scene | Object | Enemy | The script's move |
| --- | --- | --- | --- |
| 6 | 8 | Gato | walks to tile `(08,08)` |
| 71 | 25 | Gaoler | walks to `(0C,37)` and out by `(06,35)` |
| 151 | 18, 19 | Masa, Mune (first fight) | glide to `(06,0E)` and `(09,0E)` |
| 169 | 12 | Slash | leaps to `(08,23)` |

Each new tech has a message of its own in the DS wording (rows 42-44 of its
`battle.msg`): "Crono learned Cyclone!", "Learned Aura Whirl dual tech!" and
"Learned Delta Force triple tech!". `list_new_techs()` compares the techs known
before and after the rewards, and lists at most 12.

Every render update services input and animation. ATB decrements once per two
updates, following the original idle loop's two waits. Active mode continues
through command selection; Wait pauses ATB in Tech/Item selection, including
their targets, while Attack targeting continues. A committed gauge cannot
charge again until its action closes. Reaction attacks retain the enemy's
normal gauge and script cursor. Start pauses the intro/running fight while
music continues; result and defeat timers continue advancing.

`battle_anim.c` plays original assembly poses with raw action durations.
Crono's normal and critical attacks have separate swing/return sequences;
critical's second slash is a visual beat and cannot apply damage twice.
Blue Imp physicals use window1C instead of a generic field attack. Tech7 has
its own hop sequence. Enemy idle movement runs while the planned AI entry
charges, retaining its mode, segment cadence and target through counters.
Pause, action spans and Wait submenus freeze that movement. The first canyon
uses the live map terrain plus combatant body checks; a complete source arena
grid and PC obstacle pathfinder remain pending.

Strike markers start native white hit flashes, hurt poses and rising numbers.
A number whose arc would leave the picture is moved inside it
(`battle_popup_fit`, DIV-026).
Damage is computed before choreography so the original critical result chooses
the sequence, then committed once as the action closes. Killed basic enemies
hold their current pose, redden and dissolve serially before victory appears.
Two kinds of enemy do not. One whose object type `$1100` is 6 stays standing when it
falls, and its scene decides what becomes of it: Super Soizo and Diva Mayoné when
fought alone, Vynega in the trio, Heckran, Gato and Mother Brain among them (`body_stays`). One with bit 0 of its enemy flags plays effect 38 of
the original effect programs first: flashes, a white body, falling colours,
then black (`dies_as_boss`, `death_begin`). Yakra, Krawlie and Nizbel do. An
enemy whose arena layout has bit 2 dissolves like an ordinary one, as the
Golems do. The boss death was compared with Yakra's on the SNES. It takes 525
updates and at most 108,000 cycles in one, so no picture is late.
The original per-pixel dissolve order survives the GBA tile packing, including
mixed-offset Blue Imp idle poses. A 64-tile scratch bank and resident 16-tile
number atlas avoid a battle framebuffer; only battles reserve those OBJ tiles.
Those battle reservations are released on field return. Weapon colours13..15 restore the
sword already present in Crono's original strike graphics.

See [animation provenance and limits](battle-animation.md).

`battle_math.c` handles source physical/magical formula primitives, hit rolls,
independent critical rolls, defence/status modifiers, restoration/cures,
elemental resistance/absorption, damage status riders and single-resource
drain. Mad Bat's alternate attack uses actual header kind05: target loss and
attacker restore apply once at action close, rather than faulting or replacing
the bite with a physical attack. `battle_stats.c`
derives equipment bonuses and applies source XP/TP/growth. `battle_items.c`
handles healing, MP restoration, cures, revival and timed Shield/Barrier;
`battle_ai.c` executes the opening/Cathedral subset. Chance condition17 uses
the source strict `roll < operand`, Yakra's1B reads living party count, and
its1F reaction uses the last attacker's distance, with the source strict
outside48-pixel test and16-bit squared-distance wrap preserved. Tech4E then
reaches all living PCs; its nearest-PC seed does not limit that set. Mad Bat's02/1A forms use
their Cathedral operands. Normal and reaction cursors remain separate.
The original120-frame L+R flee rule is
in `battle_escape.c`; the first canyon fight forbids escape. Tables stay in
cartridge ROM. [Data provenance](battle-data.md), [arithmetic
verification](battle-math.md) and [REA setup/evidence](reverse-engineering.md)
record the pinned C reference and independent original-machine-code checks.

Ordinary enemy defeats credit their rewards. Scripted `0A` exits remove the
reward identity instead, preserving the original distinction between an escape
and a player kill. Victory grants rewards once to surviving active PCs and
15/20 XP to eligible recruited reserves, with no reserve tech points. It updates
inventory/gold and preserves current HP/MP; see [reward phases](boss-reward-phases.md).
Basic enemy actors are removed at field handoff; persistent kind6 actors
such as Gato are restored. A dead queued target is revalidated, and a second
death notification cannot award the same enemy twice. The original RNG cursor
returns through `$29AD`; field random state is separate.

In the Magus fight (scene 172) and the Ocean Palace Lavos fight (scene 467), an action in
progress does not redraw the HUD for what only changes its numbers and gauges: the MP a
tech pays, the HP it takes, a gauge filling. Each redraw cost 30,000-55,000 cycles (the
median in the Magus fight 54,000) on frames already carrying the action's effects; the
panels catch up in one redraw when the action ends. Anything the player acts on or reads
still redraws at once: the menus and their cursors, the selected member, the tech name
box and system messages, pause and the results (`hud_essential_key`). Over 4,000 frames
of the Magus fight, redraws during actions fell from 35 to 17; the Lavos fight's late
frames went from 2 to 1. The Magus fight's total did not move (292 to 294): its late
frames there also carry effect windows and camera moves, and the one redraw at an
action's end now combines several changes (median 90,000 cycles).

The Magus fight and the Ocean Palace Lavos fight continue into a cutscene after a
loss, and on the SNES the members who fell stay in their collapsed battle pose through
it (the Lavos fight's whiteout into the Magus scene, `events-ocean-palace-lavos.ctm`).
`battle_finish` notes who is down before C1:8423 gives their opening HP back, and only
those keep the pose (animation, held mode and facing) through the field restore; the
Lavos fight had stood the party up for the whiteout.

## Verification and current scope

The physical controller replay traverses the opening/Fair/Telepod/tunnel,
enters the original encounter, pauses/resumes, cancels Item/target menus,
attempts forbidden escape, and attacks through all three real enemy deaths.
It checks6XP,3TP,36G, script resumption and scene112, with no position,
HP or story writes. `tools/checks/battle_route_test.py` records per-update timings,
read-only battle vectors and hardware VBlank observations in
`build/battle-profile.json`. The actual-video frontend is mGBA; the Qt mGBA
debugger separately runs the ARM regression cartridge and route.

In the measured first encounter every update fits one GBA frame with music
enabled, except the one that sets the fight up. That update takes 328,438
cycles, so one picture is shown twice before anything moves. Refer to
[performance](performance.md) for the final-ROM measurements. This is an
encounter-specific result, not a guarantee for all enemies or effects.
`build/tests/core-tests.gba` is an automated regression cartridge; the only
playable port artifact remains `build/Grandleon Advance (USA).gba`.

Pending combat work includes additional effect kinds and AI forms,
item/drop rules, other character/weapon choreography,
complete effect tracks and arena pathfinding. Header/extra-effect families
outside [the implemented arithmetic](battle-math.md) remain explicit boundaries.
Ordinary defeat shows one centred line, "The party has fallen...", with no
button prompt. After its timer the line holds 150 frames while the game-over
song plays (A or START cuts the hold short), then the picture fades out over
15 brightness steps of 4 frames as the music fades (`$81 $1C $00`), and the
title begins (`defeat_ending_tick` in `src/core/main.c`). Scripted losses
with original `$2A1F` bit20, including Gato, return outcome1 to their field
program. Each PC's HP as the fight opened is saved (C1:FD29, `$B316`) and a
lost fight restores it before the writeback (C1:8423); CF:FCCF then floors
any remaining zero HP to 1. The Magus stage keeps its own loss exit, with
downed members at zero HP for its collapsed-pose cutscene.
See [Fair corrections](leene-square.md).

Every battle exit writes global `$7F01EE` (C1:845A calls FD:AAB0): bit n is
set when enemy seat n (`$AE85+n`) was defeated in that fight. A seat's flag
is set when it dies (C1/B7B3) and cleared if it is revived (C1/9ED5).
Without this write the port kept the previous fight's value; the Ocean
Palace oracle movie showed 9 after the Golem Twins where the SNES has 0.
Source single/all, ally/fallen, band, row and radius sets are dispatched;
Cyclone uses tile-distance radius3, measured as C1/2701 does: tiles of the arena bytes
`$1D0C/$1D23` (not map pixels, so the camera's scroll does not move tile borders), squares
from CC:FB6F summed in 8 bits. C1/C579 rebuilds the set from CC:2AB0 when the action fires,
so a unit that has moved since the brackets were drawn is counted where it stands then. Unsupported player effects are rejected before MP/item consumption;
unsupported enemy instructions stop at an explicit diagnostic. Gato's native
outcome coverage is recorded separately from the first encounter. No original SNES bug is
claimed fixed by this milestone.

The original boot turn shuffle/scan and full animation command interpreter
still need differential coverage. The native host scans bounded slots and
implements selected source choreography plus generic native casts for newly
enabled tech families. The original visual effect tracks for healing,
Flame Toss, Frog and the executed combos still require porting/comparison.
Enemy idle uses a
nominal ten-frame group visit rather than the original global upload arbiter.
Source formula and AI operand checks do not establish frame-exact action order
or complete animation coverage.

The current source checks execute thirteen suites in
`tools/checks/test_battle_math_rom.py`, including complete D2DE calls for Naga-ette,
Diablos and Yakra, D371/E77B for Mad Bat, DBAA/E006 status reapplication,
CB48/61/7A costs and CBF6 discounts, plus the original band routine. Native
fixtures cover those arithmetic outputs, real composite execution, drain
span-end ownership, source target sets and poison-only defeat. REA records
and exact limits are linked in [battle math](battle-math.md). A passing source
leaf suite establishes those mechanics, not story reachability or final-build
timing. The older first-encounter timings above retain their original scope.
