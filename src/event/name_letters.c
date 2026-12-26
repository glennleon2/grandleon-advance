#include "event_vm.h"
#include "name_letters.h"

static int line_ends(char c)
{
    return !c || c == '\n' || c == '\f';
}

/* The name slot of a letter, or NAME_LETTER_COUNT and above for any other. */
static unsigned letter_slot(char c)
{
    return (unsigned)(unsigned char)c - NAME_LETTER_FIRST;
}

const char *name_letters_name(const char names[][NAME_LETTER_BYTES], unsigned slot)
{
    return slot == NAME_LETTER_EPOCH && !names[slot][0] ? EVENT_EPOCH_NAME : names[slot];
}

unsigned name_letters_expand(const char names[][NAME_LETTER_BYTES], const char *text, char *out,
                             unsigned size)
{
    unsigned n = 0;

    for (; !line_ends(*text) && n + 1 < size; ++text) {
        unsigned slot = letter_slot(*text);
        if (slot >= NAME_LETTER_COUNT) {
            out[n++] = *text;
            continue;
        }
        for (const char *name = name_letters_name(names, slot); *name && n + 1 < size; ++name) {
            out[n++] = *name;
        }
    }
    out[n] = 0;
    return n;
}

const char *name_letters_text(const char names[][NAME_LETTER_BYTES], const char *text,
                              char line[NAME_LETTER_LINE_BYTES])
{
    for (const char *c = text; *c; ++c) {
        if (letter_slot(*c) < NAME_LETTER_COUNT) {
            (void)name_letters_expand(names, text, line, NAME_LETTER_LINE_BYTES);
            return line;
        }
    }
    return text;
}
