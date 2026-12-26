# Dialogue portraits

With **Portraits** on, the default, the dialogue window shows the face of whoever
speaks and takes the whole width of the screen, for lines without a face too. Off,
it is the 192x40 window of [gba-presentation.md](gba-presentation.md), unchanged.
Item and gold popups, menus and the battle windows are the same either way.

## Who is speaking

`dialogue_portrait()` in `src/event/dialogue_portrait.c` decides for each page from
`data/dialogue-portraits.json`:

1. The name before the colon that opens the page, or that opened an earlier page of
   the same message. Titles that several people share, such as "Queen", are told
   apart by the dialogue bank, the scene or the speaking actor's sprite. When a
   script object without a picture speaks, the sprites on screen count instead: it
   says most of Spekkio's lines, whichever form he has.
2. In a message without any name, the sprite of the actor that speaks. Only sprites
   that belong to one kind of townsperson or creature are listed.

A name the table does not know shows no face. Nor does anything said in a fight.

## The pictures

Each portrait is `portraits/<name>.png`, 32x32 pixels and at most 15 colours.
Palette entry 1 is the backdrop, which is dropped so the window shows behind the
face. The folder is not part of the repository; a build without it has the wide
window and no faces. `tools/make_dialogue_portraits.py` packs only the portraits
that the table uses, 544 bytes each.

## The wide window

The window is 240 pixels wide. Text starts at 43 beside a face and at 7 without
one, so no message needs more pages than in the narrow window. The width is chosen
when the box opens and stays until it closes. The wide window repeats the narrow
window's middle column, so only its right edge is stored.

The face is one 32x32 OBJ in front of the window's OBJs. Its 16 tiles lie in the
window canvas's fourth column, below the box, and turn over with the page. It opens
and closes with the box.

OBJ palette 13 is lent by the actors while a face shows. A room whose people use 13
palettes or more keeps them all and the box goes without a face, because an actor
without a palette would not be drawn.

## Checks

`tests/test_dialogue_portrait.c` covers the speaker rules and `tests/test_settings.c`
the option. With the option off, the checkpoint replay's captures are identical to
those of a build without portraits.
