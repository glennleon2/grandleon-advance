"""Read and rewrite initializers and arrays in generated C source."""

from __future__ import annotations

import re


def fields(initializer):
    text = initializer.strip().removesuffix(",").strip()
    if not text.startswith("{") or not text.endswith("}"):
        raise ValueError("Expected C initializer")
    text = text[1:-1]
    parts, start, depth, quoted, escaped = [], 0, 0, False, False
    for at, char in enumerate(text):
        if quoted:
            if escaped:
                escaped = False
            elif char == "\\":
                escaped = True
            elif char == '"':
                quoted = False
        elif char == '"':
            quoted = True
        elif char == "{":
            depth += 1
        elif char == "}":
            depth -= 1
        elif char == "," and depth == 0:
            parts.append(text[start:at].strip())
            start = at + 1
    parts.append(text[start:].strip())
    if depth or quoted:
        raise ValueError("Unbalanced initializer")
    return parts


def initializer(parts):
    return "{" + ",".join(parts) + "}"


def unspaced(source):
    """Source without white space, to compare code whatever its layout."""
    return re.sub(r"\s+", "", source)


def array_text(source, name):
    """The unspaced text between the outer braces of one array's initializer."""
    match = re.search(r"\b" + re.escape(name) + r"\s*(?:\[[^\]]*\]\s*)+=\s*\{", source)
    if not match:
        raise ValueError("Missing array " + name)
    end = re.compile(r"\}\s*;").search(source, match.end())
    return unspaced(source[match.end() : end.start()])


def integer_array(source, name, kind):
    """Read one generated unsigned C array and retain its definition span."""
    if kind not in ("uint8_t", "uint16_t"):
        raise ValueError("Unsupported generated array type")
    match = re.search(r"const " + kind + " " + re.escape(name) + r"\[[^\n]*?=\s*\{", source)
    if not match:
        raise ValueError("Missing generated array " + name)
    end = source.index("};", match.end()) + 2
    values = tuple(
        int(value, 16 if value.startswith("0x") else 10)
        for value in re.findall(r"0x[0-9a-fA-F]+|\d+", source[match.end() : end - 2])
    )
    return match.start(), end, values


def byte_array(source, name):
    """Read a generated C byte array and return its definition span and bytes."""
    start, end, values = integer_array(source, name, "uint8_t")
    return start, end, bytes(values)


def word_array(source, name):
    """Read a generated C halfword array without decoding packed scene data."""
    return integer_array(source, name, "uint16_t")
