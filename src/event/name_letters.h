#ifndef CTA_NAME_LETTERS_H
#define CTA_NAME_LETTERS_H

/* Fixed texts hold a renameable name as one letter: the seven characters in
   order, then the time machine (tools/dialogue_restoration.py). Dialogue uses
   the event machine's two-byte tokens instead. */
enum {
    NAME_LETTER_FIRST = 0x13,
    NAME_LETTER_EPOCH = 7,
    NAME_LETTER_COUNT = 8,
    NAME_LETTER_BYTES = 8,
    NAME_LETTER_LINE_BYTES = 64
};

/* The name in a slot of the event machine's table; the time machine of an
   older file has its new-game name. */
const char *name_letters_name(const char names[][NAME_LETTER_BYTES], unsigned slot);
/* Copy text up to a line or page break with its names; returns the length. */
unsigned name_letters_expand(const char names[][NAME_LETTER_BYTES], const char *text, char *out,
                             unsigned size);
/* The text itself when it holds no name, otherwise `line` with it expanded. */
const char *name_letters_text(const char names[][NAME_LETTER_BYTES], const char *text,
                              char line[NAME_LETTER_LINE_BYTES]);
#endif
