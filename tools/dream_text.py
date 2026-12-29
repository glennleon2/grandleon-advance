"""Native DS dialogue banks, preserving wide message IDs and player names.

Character-name token bindings are independently documented by the original
translation team: https://www.elotrolado.net/hilo_chrono-trigger-ds-traduccion-09-08-09_1186416
Unknown controls reject that message instead of becoming question marks.
"""

import json
import re
import ds_names
import sanctum_quests
import vortex_rooms
from dialogue_restoration import character_names, restore
from dialogue_layout import choice_layout, flow_text
from extract_nds_assets import ROOT, MessageDecoder, sha256, write_json
from nds_events import message_banks
from nds_arena import ARENA_DIALOGUE_BANK
from dream_content import ARM9_SHA

PADDING_GLYPHS = (0x38, 0x3E, 0x70, 0x75, 0x76, 0x7A, 0x7E, 0x7F, 0x8D)
DS_DELAY = 5


def message_characters(font):
    """Bind the source spacing and note glyphs to the existing window font."""
    characters = MessageDecoder(font).characters
    height = font[8]
    for glyph in PADDING_GLYPHS:
        offset = int.from_bytes(font[0x10C + glyph * 4 : 0x110 + glyph * 4], "little")
        width, stride = font[offset : offset + 2]
        pixels = font[offset + 2 : offset + 2 + height * stride]
        if (not width and glyph != 0x3E) or len(pixels) != height * stride or any(pixels):
            raise ValueError("Changed DS spacing glyph")
        characters[glyph] = " "
    # Glyph 62 is the note pictured in msgcmn.fnt. ASCII 96 already draws
    # the musical note in the port's proportional dialogue/battle font.
    characters[0x62] = "`"
    return characters


def decode_delay(raw, offset, characters):
    count = 0
    digits = 0
    while offset < len(raw) and raw[offset : offset + 2] != b"\xc6\x96":
        digit = characters.get(raw[offset], "")
        if len(digit) != 1 or digit not in "0123456789abcdefABCDEF":
            raise ValueError("Invalid DS delay digit")
        count = count * 16 + int(digit, 16)
        digits += 1
        offset += 1
    if not digits or offset + 2 > len(raw) or count > 255:
        raise ValueError("Invalid DS delay extent")
    return chr(DS_DELAY) + chr(65 + (count >> 4)) + chr(65 + (count & 15)), offset + 2


def decode(raw, characters, arena_index=None, button_labels=None):
    out = []
    offset = 0
    buttons = {0x99: "A"} if button_labels is None else button_labels
    while offset < len(raw):
        code = raw[offset]
        offset += 1
        if code == 2:
            if offset != len(raw):
                raise ValueError("Embedded DS terminator")
            return "".join(out), None
        if code == 0x11:
            out.append("\n")
        elif code in (0x38, 0x3E):
            out.append(" ")
        elif code == 0x56:
            out.append("--")
        elif code == 0xC5:
            if offset >= len(raw):
                raise ValueError("Truncated DS name token")
            argument = raw[offset]
            offset += 1
            if 0xB7 <= argument <= 0xBD:
                out.append("\x01" + chr(0x13 + argument - 0xB7))
            elif argument == 0xBE:
                out.append("\x01\x20")
            elif argument == 0xAF:
                # Overlay04:0212CE0C supplies the full SYS200 parameter.
                out.append("\x01\x0f")
            elif argument == 0xBF:
                out.append("\f")
                if offset < len(raw) and raw[offset] == 0x11:
                    offset += 1
            else:
                return None, f"C5{argument:02X}"
        elif code == 0xC6:
            if offset >= len(raw):
                raise ValueError("Truncated DS format token")
            argument = raw[offset]
            offset += 1
            if argument == 0x80:
                # ARM9:02038614 centers the remainder of the line.
                if arena_index != 38:
                    out.append("    ")
                if offset < len(raw) and raw[offset] == 0x11:
                    offset += 1
            elif argument == 0x81:
                out.append("\x01\x21")
            elif 0x82 <= argument <= 0x84:
                out.append("\x01" + chr(0x1B + argument - 0x82))
            elif argument == 0x88:
                # Overlay12:02125F14 copies the English six-character
                # Crono name to slot 8, the slot read by glyph 0188.
                out.append("\x01\x13")
            elif 0x8A <= argument <= 0x94:
                continue
            elif argument == 0x95:
                pause, offset = decode_delay(raw, offset, characters)
                out.append(pause)
            elif argument in (0x97, 0x98):
                if offset < len(raw) and raw[offset] == 0x11:
                    offset += 1
                # The shared window's automatic page preserves every later
                # line, including the repeated name calls in kmes2 row 5.
                out.append(
                    "\x04" if argument == 0x98 and raw[offset : offset + 1] == b"\x02" else "\v"
                )
            elif argument in buttons:
                out.append(buttons[argument])
            else:
                return None, f"C6{argument:02X}"
        elif 0xC0 <= code <= 0xC4:
            if offset >= len(raw) or not 0x80 <= raw[offset] <= 0xBF:
                raise ValueError("Truncated DS extended glyph")
            glyph = (code - 0xC0) * 64 + (raw[offset] & 63)
            offset += 1
            if glyph not in characters:
                return None, f"GLYPH_{glyph:04X}"
            out.append(characters[glyph])
        elif code in characters:
            out.append(characters[code])
        else:
            return None, f"{code:02X}"
    raise ValueError("Missing DS terminator")


ARENA_CHEER_LESSON = (
    "You can cheer, too! Each turn, a mark shows somewhere on the gauge. "
    "Press A as the gauge fills through the mark, and your monster will "
    "do as you ask and hit harder on that turn.\f"
    "Too early or too late, and the cheer is wasted. You have three in each "
    "match, so save them for the turns that count.\f"
)


def message_buttons(table, index):
    labels = {0x99: "A"}
    # Only these Epoch instructions use the configured Y-action glyph.
    # The current vehicle host opens its gauge with physical GBA R.
    if table == "mesi0" and index in (36, 41):
        labels[0x9C] = "R"
    if table == "cmes0" and index == 94:
        labels[0x9C] = "Y"
    return labels


# The Factory's crane prompt, door code and crane codes name X and Y, which the
# console lacks. world.c reads L as X and R as Y at these terminals.
FACTORY_CODES = {
    ("mesk3", 0x3E): ("buttons labeled\nwith the letters A, B, X, or Y", "buttons A, B, L, or R"),
    ("mesk3", 0x3F): ("CODE: X A B Y", "CODE: L A B R"),
    ("mesk3", 0x40): ("Pattern 00: X A", "Pattern 00: L A"),
}


def adapt_instructions(text, table, index):
    if (table, index) in FACTORY_CODES:
        source, native = FACTORY_CODES[table, index]
        if text.count(source) != 1:
            raise ValueError(f"Changed Factory code text: {table}:{index}")
        text = text.replace(source, native)
    if table == "comu0" and index == 26:
        text = text.replace(
            "Interdimensional battle. (Wireless battle)", "Interdimensional battle."
        )
    if table == "comu0" and index == 20:
        # The handheld links two games by cable or by its wireless adapter.
        text, count = re.subn(
            r"via\s+DS\s+Wireless\s+Communications", "via the Link Cable or Wireless Adapter", text
        )
        if count != 1:
            raise ValueError("Unmatched Arena link text")
    if table == "comu0" and index == 73:
        # The Pit Boss teaches the cheer with the rest of the bout (DIV-017).
        old = "Best of luck to you!"
        if text.count(old) != 1:
            raise ValueError("Unmatched Arena combat lesson")
        text = text.replace(old, ARENA_CHEER_LESSON + old)
    if table == "cmes0" and index == 94:
        # The handheld renderer selects window placement from the message
        # opcode and speaker position; there is no Y-button override.
        return "Dialogue and battle windows are positioned automatically."
    if table == "mesi0" and index in (36, 41):
        text = text.replace("L Button and R Button / +Control Pad", "+Control Pad")
        text = text.replace("L Button and R Button or +Control Pad", "+Control Pad")
        text = text.replace(
            "use the L Button and R Button to select an era.",
            "use the +Control Pad to select an era.",
        )
    return text


def c_string(value):
    out = '"'
    for c in character_names(ds_names.rename_ds_text(value)):
        n = ord(c)
        if c in '\\"?':
            out += "\\" + c
        elif n < 32 or n in (0x7F, 0xE9):
            out += f"\\{n:03o}"
        elif n < 127:
            out += c
        else:
            raise ValueError("Non-native dialogue glyph")
    return out + '"'


def extract():
    root = ROOT / "build/generated/nds"
    inv = {r["path"]: r for r in json.loads((root / "filesystem.json").read_text())}

    def source(path):
        path = path.lstrip("/")
        data = (root / "nitrofs" / path).read_bytes()
        if sha256(data) != inv[path]["sha256"]:
            raise ValueError("Changed dialogue source")
        return data

    arm9 = (ROOT / "build/re/nds/arm9-decoded.bin").read_bytes()
    if sha256(arm9) != ARM9_SHA:
        raise ValueError("Changed message bank bindings")
    chars = message_characters(source("msg/big/msgcmn.fnt"))
    scripts = {r["script"] for r in json.loads((root / "dream-routes.json").read_text())["scenes"]}
    banks = set()
    decoded_scripts = json.loads((root / "event-decoding.json").read_text())["scripts"]
    for s in decoded_scripts:
        if s["script_id"] in scripts:
            banks.update(r["operands"]["bank"] for r in s["instructions"] if r["opcode"] == 0xB8)
    arena = json.loads((root / "arena-decoding.json").read_text())
    if arena["scene"] in scripts:
        banks.update(arena["script"]["message_bank_candidates"])
    choices = {}
    for script in [*decoded_scripts, arena["script"]]:
        candidates = script["message_bank_candidates"]
        if len(candidates) != 1:
            continue
        bank = candidates[0]
        for instruction in script["instructions"]:
            if instruction["opcode"] not in (0xC0, 0xC3, 0xC4):
                continue
            operands = instruction["operands"]
            choices.setdefault((bank, operands["message_id"]), set()).add(
                operands["choice_flags_raw"]
            )
    records = []
    rejects = []
    sources = []
    for bank in message_banks(arm9, root / "messages", ARENA_DIALOGUE_BANK + 1):
        end_of_time_only = bank["bank"] == 16 and bank["bank"] not in banks
        if bank["bank"] not in banks and not end_of_time_only:
            continue
        table = json.loads((root / "messages" / f"{bank['table']}.json").read_text())
        source(bank["path"])
        sources.append(bank)
        for r in table["rows"]:
            if end_of_time_only and r["index"] not in (*range(0xF0, 0xFD), 0xFE, 0xFF):
                continue
            raw = bytes.fromhex(r["raw_hex"])
            arena_index = r["index"] if bank["bank"] == ARENA_DIALOGUE_BANK else None
            text, unknown = decode(
                raw, chars, arena_index, message_buttons(bank["table"], r["index"])
            )
            if unknown:
                rejects.append(dict(bank=bank["bank"], index=r["index"], control=unknown))
            else:
                text = adapt_instructions(
                    restore(bank["table"], r["index"], text), bank["table"], r["index"]
                )
                flags = choices.get((bank["bank"], r["index"]), set())
                if len(flags) == 1:
                    flag = next(iter(flags))
                    try:
                        text = choice_layout(text, flag, flag)
                    except ValueError as error:
                        raise ValueError(
                            f"{bank['table']}:{r['index']}: {text!r}: {error}"
                        ) from error
                records.append((bank["bank"], r["index"], flow_text(text)))
    for bank, index, text, flag in [
        *sanctum_quests.message_records(),
        *vortex_rooms.message_records(),
    ]:
        records.append(
            (bank, index, choice_layout(text, flag, flag) if flag is not None else flow_text(text))
        )
    records.sort()
    lines = [
        "/* Source-bound DS dialogue. No SNES text-table aliasing. */",
        '#include "dream_text.h"',
        "const CtDreamText ct_dream_texts[]={",
    ]
    for bank, index, text in records:
        lines.append("{" + f"{bank},{index}," + c_string(text) + "},")
    lines += ["};", f"const unsigned ct_dream_text_count={len(records)};"]
    (ROOT / "build/generated/dream_text_assets.c").write_text("\n".join(lines) + "\n")
    result = dict(
        banks=sources,
        converted_messages=len(records),
        unconverted_messages=rejects,
        name_token_source="https://www.elotrolado.net/hilo_chrono-trigger-ds-traduccion-09-08-09_1186416",
        presentation_adaptations=[
            "Source C5BF paragraph delimiter becomes a native dialogue page break.",
            "Source option emphasis uses the native choice cursor, including the fourth choice.",
            "Source C680 centering uses the native notice prefix; the Arena stats heading retains its compact layout.",
            "Source item, numeric and renamed-character substitutions reuse the existing dialogue state.",
            "Source delays retain 32-frame units; SNES pauses retain 15-frame units.",
            "Automatic source pages use the shared automatic page/close controls.",
            "Epoch button instructions name physical R and the existing Control Pad navigation.",
        ],
    )
    write_json(root / "dream-text.json", result)
    return result


if __name__ == "__main__":
    r = extract()
    print(
        json.dumps(
            dict(
                converted_messages=r["converted_messages"],
                unconverted_messages=len(r["unconverted_messages"]),
            )
        )
    )
