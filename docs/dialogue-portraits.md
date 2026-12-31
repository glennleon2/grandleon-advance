# Dialogue portraits

With **Portraits** on, the default, the dialogue window shows the face of whoever
speaks and takes the whole width of the screen, for lines without a face too. Off,
it is the 192x40 window of [gba-presentation.md](gba-presentation.md), unchanged.
Item and gold popups and menus are the same either way. A line that an enemy speaks in a
fight shows its eyes in place of its name ([below](#lines-in-a-fight)).

## Who is speaking

`dialogue_portrait()` in `src/event/dialogue_portrait.c` decides for each page from
`data/dialogue-portraits.json`:

1. The name before the colon that opens the page, or that opened an earlier page of
   the same message. Titles that several people share, such as "Queen", are told
   apart by the dialogue bank, the scene or the speaking actor's sprite. When a
   script object without a picture speaks, the sprites on screen count instead: it
   says most of Spekkio's lines, whichever form he has. If another object's script
   called that line, the caller's face shows, as for the fiends around Magus's statue.
2. In a message without any name, the sprite of the actor that speaks, so a face
   stays when its owner goes on in another message and changes with the speaker. The
   seven party members are listed as well as the townspeople and creatures. A row for
   one message corrects a line that another object says, such as Pierre's "I, Pierre,
   represent the defense.", which a witness's script opens, or Marle's "WAIT!" from
   behind the window. Each false Chancellor's last line before he changes shows Yakra
   or Yakra XIII; what they say in the fight is battle text and has no face.

The bonus rooms speak from banks written `DS n` in the table. In the unfinished bridge's
room (scene 556) one object without a picture says the lines of both the builder and the
Nu, so the Nu's are listed by message. Mother Brain's lines in the Geno Dome are listed the
same way, because the scripts that say them have no picture of her. So are the lines of
the Lost Sanctum's monsters: the Twin Snakes of the fortress (scene 540), the Archaeofangs
(555) and the Master-at-Arms of the tower (575). Lines named "Voice" come from someone out
of sight and show no face. Lucca's account of the Gates (113) is spoken by Crono's script
object, and the party's "Look!" in the Sanctum by whichever member leads; both have a row,
since Crono's sprite number is also the one of objects without a picture and has no face of
its own.

The R-Series (R-64Y, R-67Y and R-69Y, scene 230) are Robo's recolours, so `r-series` is
`robo` in their sprite's blues, with its brown for the cloth beside the head. When they throw
Robo away, his own hidden object says "Robo!" for the member who runs after him. The rows
for message `35` show Marle or Lucca, whichever of them is in the room.

Vynega VIII of Medina (scene 33) uses Vynega's sprite 422 with a violet palette that the room's
script loads, so `vynega-viii` is `vynega` in those violets. A row for message `D5` names it,
because that line has no name before it.

A counter, a table or the room's own script object often says what somebody in the room
says: innkeepers, ferry clerks, the Ioka trader, Norstein in his show, the members'
retorts to Lavos. Those lines have rows as well, with the speaker taken from the object
that the script turns, moves or calls around the line. Lucca's diary, the diary in the
sewers, the Dragon Tank's manual and the notes of Arris Dome's rat statue and food store
show a stack of sheets. A row takes one `message` or a list of `messages`, and `from_page`
holds the picture back until that page: the statue's note shows its sheet from "WARNING:".

The Juggler who poses as Mayoné (scene 173) has a line of the port's own, "...", under
message `FF` (DIV-037).

The old man of Algetty (sprite 74) and Doan of 2300 A.D. (35) share one drawing on the map.
Algetty's has a face of its own, Doan's with very light brown hair and the green of the
sprite's clothes; the old men of the 2300 A.D. domes all have Doan's.

The people of the 1999 A.D. rooms have portraits in the clothes they wear there
([world-1999.md](world-1999.md#clothes-of-the-era)), in rows for bank `3FFF00`.
The clerks of the Workers' Lodge and the relay station answer from behind a counter, so
their rows name the messages.

`pit-boss` wears the soldier's cap without its ear pieces, over green cloth with a strap on
each side and no shoulder plate. `soldier` keeps the armour.

A party member's script object without a place in the room (`positioned` is 0) does
not count as a sprite on screen. Counting them gave the candy stall's owner Ayla's
face.

Signs, computers, books, menus and choices without a speaker, crowds, and lines whose
speaker the script does not settle show no face. A name the table does not know shows
none either, and a line that starts with a space
is a heading or a choice rather than a name. Cats answer with a sound and no text;
only Yoshinori Kitase, who appears as Alfador, speaks. No face is shown for
a notice set in from the margin ("Obtained 200 G!") unless a row
gives its message, as for the manual's title page, or
a text whose row has the portrait `null`, such as the note on Melchior's door that
a member reads, or what the 1999 A.D. beds say after a rest.

## The pictures

Each portrait is `portraits/<name>.png`, 32x32 pixels and at most 32 colours.
Palette entry 0 is the backdrop, which is dropped so the window shows behind the
face. They are pictures made for this port, not extracted from a release. A build
without the folder has the wide window and no faces. `tools/make_dialogue_portraits.py` packs only the portraits
that the table uses, 1,088 bytes each. People who share a drawing but not their colours
have a picture each, such as the Chancellor of 1000 A.D. in green and that of 600 A.D.
in brown.

## Lines in a fight

With Portraits on, an enemy's quoted words stand behind its eyes instead of its name:
twelve rows of its portrait, 1:1, which fill the box from its left rim without a border.
The `battle` list of `data/dialogue-portraits.json` gives the portrait, the first of the
twelve rows and the enemies' sprites. Columns beside a head that are mostly backdrop are
left out. Every enemy with a quoted line is listed: Krawlie, Yakra, Yakra XIII, Heckran,
Zombor's legs and torso, Gran & Leon as one, Soizo, Vynega, Dalton, Golem Overlord,
Golem, Atropos XR, a Goon and Lavos, who repeats the lines of the bosses he copies. A note
may follow the quoted words, as in `"Bluuurp!" / Copying Dalton...`. Announcements, tech names and Rust Tyranno's countdown name nobody and stay as they are.

`battle_spoken_words()` in `src/battle/battle.c` tells speech from the rest, and
`hud_spoken_line()` in `src/render/render_battle_hud.inc` draws it. The eyes are four
16x8 OBJs of 16 colours. Their tiles lie in the HUD canvas past the 240 pixels of its
window, so they need no video memory of their own and turn over with the page. The colours
take OBJ palette 10 from the actors while the line shows. A fight that needs all eleven
keeps them, and the line has the name. The Magus fight, which lends no palette, has no
quoted line. A prepared face is 292 bytes.

Lavos, Golem and Golem Overlord have no portrait. A `frame` in their rows names a sprite
and one of its frames, which the packer reads from the ROM: for Lavos his shell's
half-open mouth.

## The wide window

The window is 240 pixels wide. Text starts at 43 beside a face and at 7 without
one, so no message needs more pages than in the narrow window. The width is chosen
when the box opens and stays until it closes. The wide window repeats the narrow
window's middle column, so only its right edge is stored.

The face is two 32x16 OBJs of 256 colours in front of the window's OBJs. Their tiles
lie in the window canvas's third and fourth columns, below the box, and turn over
with the page. They open and close with the box. The palette is loaded only when the
portrait changes. The canvas is double-buffered, so each page copies the face's pixels.

OBJ palettes 12 and 13 are lent by the actors while a face shows, for its 32 colours.
A room whose people use more than 12 palettes keeps them all and the box goes without
a face, because an actor without a palette would not be drawn.

## Checks

`tests/test_dialogue_portrait.c` covers the speaker rules and `tests/test_settings.c`
the option. With the option off, the checkpoint replay's captures are identical to
those of a build without portraits.

## Ayla and Kino's eyes

The 32x32 indexed pictures in `portraits/` carry their final colours directly.
Ayla's blue irises retain dark pupils and bright glints; Kino's eyes keep the same
separation. Their hair uses warm colours without the old blue-grey stray pixels.
There is no build-time palette override, which would also recolour unrelated pixels
sharing an index.

Ayla's 48x48 menu and naming-screen face remains the ROM picture, recoloured through
`data/portrait-colours.json`. Its pixel choices assign the iris shades individually,
so the blues do not spread into the hair or skin. Both portrait sizes still fit the
32-colour budget. `test_portrait_colours.py` checks the blue irises, pupils and glints.
