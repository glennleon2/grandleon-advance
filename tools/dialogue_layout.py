"""Flow DS prose into the handheld window while retaining semantic breaks."""

from __future__ import annotations

import functools
import re

from dialogue_restoration import NAME_CODES, NAMES, WIDEST_NAME
from make_message_font import glyphs

DIALOGUE_LINES = 3
CHOICE_LINE_PIXELS = 168
# The narrow window's text width and INDENT in src/render/render.c.
ROW_PIXELS, SPEAKER_INDENT = 178, 10
NOTICE_BLANKS = " " * 4
# A DS line of this many letters was full, so its end is no choice of the text's.
FULL_LINE_LETTERS = 40
# "R Button:" labels the line below it; a colon this far in ends a clause.
LABEL_LETTERS = 30
# Where src/render/render_window.inc breaks a page that needs another window.
SENTENCE_END = re.compile(r"""[.!?]["')]? +(?![ a-z])""")
CLAUSE_END = re.compile("[,;] +")
PARAMETER = re.compile("\x01.|[\x03\x05][A-P]{2}")
# Line ends after a page's last words, before the wait that closes it.
CLOSING_ROWS = re.compile("(?<=[^\n])\n+(?=(?:[\x03\x05][A-P]{2})*\x04?$)")
SPEAKER = re.compile(r"^(?:[\ue000-\uf8ff]|[A-Z][A-Za-zé .'()-]{0,24}):")


@functools.lru_cache(maxsize=1)
def font_widths():
    return {char: glyph.width + 1 for char, glyph in glyphs().items()}


def bounded_text(value):
    def parameter(match):
        if match[0][0] != "\x01":
            return ""
        code = ord(match[0][1])
        if 0x0D <= code <= 0x0F:
            return "00000000"
        return "W" * (18 if code in (0x1F, 0x21) else 6)

    return PARAMETER.sub(parameter, value).replace("\x04", "")


def bounded_line_width(value):
    widths = font_widths()
    return sum(widths.get(character, widths["?"]) for character in bounded_text(value))


def wrapped_rows(value):
    """Budget word wrapping with six-character names and choice indentation."""
    rows = 0
    space = font_widths()[" "]
    for line in bounded_text(value).split("\n"):
        used = 0
        rows += 1
        for word in line.split(" "):
            width = bounded_line_width(word)
            if not width:
                continue
            if used and used + space + width > CHOICE_LINE_PIXELS:
                rows += 1
                used = 0
            elif used:
                used += space
            while width > CHOICE_LINE_PIXELS:
                rows += 1
                width -= CHOICE_LINE_PIXELS
            used += width
    return rows


def _continues(line, following, joined):
    """Whether the break after `line` only fitted the DS window.

    `joined` says that `line` itself ends a paragraph already flowed.
    """
    first, second = line.strip(" "), following.strip(" ")
    if (
        not first
        or not second
        or first.endswith("`")
        or following.startswith(("  ", "\r"))
        or SPEAKER.match(following)
    ):
        return False
    if first.endswith(":"):
        return len(first) >= LABEL_LETTERS and second.endswith(".") and not second.startswith('"')
    if (
        joined
        or second[0].islower()
        or first.endswith((",", "-"))
        or len(first) >= FULL_LINE_LETTERS
    ):
        return True
    capitals = first.isupper() and second.isupper()
    return capitals and not first.endswith((".", "!", "?"))


def _joined(line, following):
    """Two parts of one paragraph. A hyphen or dash inside a sentence takes no
    space after it; a dash that breaks one off does."""
    line, following = line.rstrip(" "), following.strip(" ")
    tight = line.endswith("-") and not (line.endswith("--") and following[:1].isupper())
    return line + ("" if tight else " ") + following


def _flow_structured(lines):
    """Flow the prose between a page's headings, lists, lyrics and options.

    The event machine counts the lines above the options, so a page with
    options keeps each joined line as a logical row without a display row.
    """
    options = len(lines) > 1 and all(line.lstrip("\r").startswith("  ") for line in lines[-2:])
    rows, joined, owed = [lines[0]], False, 0
    for line in lines[1:]:
        lyrics = rows[-1].count("`") % 2
        if not lyrics and _continues(rows[-1], line, joined):
            rows[-1] = _joined(rows[-1], line)
            joined = True
            owed += 1
            continue
        rows.append("\r" * owed * options + line)
        joined, owed = False, 0
    return rows


def _break_long_words(line):
    """Break a hyphenated word that is wider than a row after a hyphen that fits."""
    words = line.split(" ")
    for index, word in enumerate(words):
        rows = [""]
        for part in (
            re.split("(?<=-)(?=[^-])", word) if bounded_line_width(word) > ROW_PIXELS else ()
        ):
            if rows[-1] and bounded_line_width(rows[-1] + part) > ROW_PIXELS:
                rows.append("")
            rows[-1] += part
        if len(rows) > 1:
            words[index] = "\n".join(rows)
    return " ".join(words)


def flow_page(value):
    """Single DS prose line endings are soft; lists and blank lines are hard."""
    tokens = []

    def protect(match):
        tokens.append(match[0])
        return chr(0xE000 + len(tokens) - 1)

    # A blank row past the window's last would hold an empty window for the whole wait.
    protected = PARAMETER.sub(protect, CLOSING_ROWS.sub("", value))
    # A notice's centring blanks can stand on a line of their own.
    protected = re.sub("^( {4,})\n", r"\1", protected)
    lines = (protected.rstrip("\n") or protected).split("\n")
    if len(lines) > 1:
        structured = (
            any("`" in line for line in lines)
            or lines[0].startswith(NOTICE_BLANKS)
            or any(not line.strip(" ") or line.lstrip("\r").startswith("  ") for line in lines)
            or any(line.rstrip(" ").endswith(":") for line in lines[:-1])
            or any(SPEAKER.match(line) for line in lines[1:])
        )
        if structured:
            lines = _flow_structured(lines)
            if len(lines) == 1:
                # Prose the DS centred on two lines waits for A; a notice does not.
                lines = [lines[0].strip(" ")]
        else:
            lines = [functools.reduce(_joined, lines).strip(" ")]
    elif not lines[0].startswith("  "):
        lines = [lines[0].strip(" ")]
    protected = "\n".join(map(_break_long_words, lines))
    for index, token in enumerate(tokens):
        protected = protected.replace(chr(0xE000 + index), token)
    return protected


def _named(value, name):
    """`value` as it is typed, with `name` for every name, or the default ones."""

    def parameter(match):
        if match[0][0] != "\x01":
            return ""
        code = ord(match[0][1])
        if code in NAME_CODES:
            return name or NAMES[NAME_CODES.index(code)]
        return name or "Crono" if 0x1A <= code <= 0x1D else bounded_text(match[0])

    return PARAMETER.sub(parameter, value).replace("\x04", "").replace("\r", "")


def _rows(text):
    """The rows of `text` in the dialogue window (src/render/render_window.inc), which
    indents what follows a speaker's first row, with each row's start."""
    widths = font_widths()
    speaker = text.split(" ")[0].split("\n")[0].endswith(":")
    starts, at = [0], 0
    for number, line in enumerate(text.split("\n")):
        if number:
            starts.append(at)
        used = 0
        for word in re.findall(r"[^ ]+ *|^ +", line):
            size = sum(widths.get(c, widths["?"]) for c in word.rstrip(" "))
            if used and used + size > ROW_PIXELS:
                starts.append(at)
                used = SPEAKER_INDENT if speaker and not number else 0
            used += sum(widths.get(c, widths["?"]) for c in word)
            at += len(word)
        at += 1
    return starts


def _cut(text, rows):
    """Where a page that overflows goes on: after its last whole sentence, else its last
    whole clause, else before its last row. What closes in the first half of the first row
    is too little for a window."""
    end = rows[DIALOGUE_LINES]
    widths = font_widths()

    def ends(pattern):
        return [
            match.end()
            for match in pattern.finditer(text)
            if match.end() <= end
            and (
                match.end() > rows[1]
                or 2 * sum(widths.get(c, widths["?"]) for c in text[: match.end()].rstrip(" "))
                >= ROW_PIXELS
            )
        ]

    sentences, clauses = ends(SENTENCE_END), ends(CLAUSE_END)
    return (sentences or clauses or [rows[DIALOGUE_LINES - 1]])[-1]


def page_windows(value, name=""):
    """The text of each window that a page takes."""
    text, found = _named(value, name), []
    while text.strip():
        rows = _rows(text)
        cut = _cut(text, rows) if len(rows) > DIALOGUE_LINES else len(text)
        found.append(text[:cut])
        text = text[cut:]
    return found


def windows(value, name=""):
    """How many windows a page takes."""
    return len(page_windows(value, name))


def _join_overflow(parts):
    """Put a page behind the one before it when that one's last words need a
    window anyway and both fit in it, whatever the player's names."""
    parts = list(parts)
    at = 0
    while at + 2 < len(parts):
        page, control, following = parts[at : at + 3]
        joined = page + " " + following
        plain = "\n" not in joined and "\r" not in joined and not following.startswith(" ")
        if (
            control == "\f"
            and plain
            and following
            and not SPEAKER.match(PARAMETER.sub("\ue000", following))
            and all(
                windows(page, name) > 1
                and windows(joined, name) < windows(page, name) + windows(following, name)
                for name in ("", WIDEST_NAME)
            )
        ):
            parts[at : at + 3] = [joined]
        else:
            at += 2
    return parts


def flow_text(value):
    """Keep source manual/automatic page controls separate from line wrapping."""
    parts = [
        part if part in ("\f", "\v") else flow_page(part) for part in re.split("([\f\v])", value)
    ]
    return "".join(_join_overflow(parts))


def choice_layout(value, source_flags, target_flags):
    """Map DS options to native result lines without reserving blank rows."""
    source_first = (source_flags >> 2) & 3
    target_first = (target_flags >> 2) & 3
    source_count = (source_flags & 3) - source_first + 1
    target_count = (target_flags & 3) - target_first + 1
    if source_count != target_count:
        raise ValueError("Different story choice counts")
    split = max(value.rfind("\f"), value.rfind("\v")) + 1
    lines = value[split:].split("\n")
    if len(lines) < source_first + source_count:
        raise ValueError("Unexpected DS choice line layout")
    prompt = flow_page("\n".join(lines[:source_first])) if source_first else ""
    options = lines[source_first:]
    if any(bounded_line_width(line) > CHOICE_LINE_PIXELS for line in options):
        raise ValueError("DS choice label exceeds the handheld window")
    option_text = "\n".join(options)
    if not prompt:
        return value[:split] + "\r" * target_first + option_text
    logical_rows = prompt.count("\n") + 1
    if logical_rows <= target_first and wrapped_rows(prompt) <= DIALOGUE_LINES:
        # Options that do not fit under their question stand two to a line or beside it.
        return value[:split] + prompt + "\n" + "\r" * (target_first - logical_rows) + option_text
    return value[:split] + prompt + "\f" + "\r" * target_first + option_text
