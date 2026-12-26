"""Check where every row of the dialogue window starts, for all story messages.

Each message is put in the open window of a running cartridge and paged through
with the renderer's own page offsets. Rows start at the text edge or at the
speaker indent, and no row starts with a space. Constructed messages cover a
space that does not fit at the end of each of the four rows.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import struct
import subprocess

import toolpath  # noqa: F401
import host
from cartridge import GAME
from checkpoints import prepare_named_save
from dialogue_layout import DIALOGUE_LINES, ROW_PIXELS, SPEAKER_INDENT, font_widths
from early_scene_test import SceneProbe
from emulator_test import ROOT, symbol
from gba_oracle import GbaOracle

TEXT_MARGIN = 7  # In src/render/render_window.inc.
WIDE_WINDOW = 240
GAUGE_OPTIONS, PORTRAITS_OFF = 0x2992, 0x40  # src/menu/settings.h.
DEBUG_MAGIC = 0x474C4443
TEXT_CAPACITY = 2048
DEFAULT_NAMES = dict(
    zip(range(0x13, 0x1B), ("Crono", "Marle", "Lucca", "Robo", "Frog", "Ayla", "Magus", "Epoch"))
)


def world_addresses(elf):
    names = (
        "dialogue_view_offset",
        "dialogue_next_offset",
        "events.dialogue_text",
        "events.system",
    )
    command = [str(host.arm_tool("gdb")), "-batch"]
    for name in names:
        command += ["-ex", f"output/x (unsigned)&g_world.{name}", "-ex", "echo \\n"]
    lines = subprocess.run(
        [*command, str(elf)], check=True, capture_output=True, text=True
    ).stdout.split()
    return dict(zip(names, (int(line, 16) for line in lines[-len(names) :])))


class Window:
    def __init__(self, oracle, stem):
        self.oracle = oracle
        self.at = world_addresses(stem.with_suffix(".elf"))
        self.at |= {
            name: symbol(stem.with_suffix(".sym"), name)
            for name in (
                "g_dialogue_debug",
                "typed_x",
                "typed_line",
                "typed_char",
                "dialogue_text_x",
            )
        }

    def show_portraits(self, on):
        """The option, which a box reads as it opens."""
        address = self.at["events.system"] + GAUGE_OPTIONS
        value = self.oracle.read(address, 1)[0] & ~PORTRAITS_OFF
        self.oracle.write(address, bytes([value | (0 if on else PORTRAITS_OFF)]))

    def text_start(self):
        return self.oracle.read(self.at["dialogue_text_x"], 1)[0]

    def debug(self):
        return struct.unpack("<9I", self.oracle.read(self.at["g_dialogue_debug"], 36))

    def layout(self, view, text=""):
        """Wait for the page at `view` to be laid out and return its rows."""
        for _ in range(60):
            self.oracle.tick(0)
            debug = self.debug()
            if debug[0] == DEBUG_MAGIC and debug[4] == view:
                break
        else:
            raise AssertionError(f"No page was laid out at {view}: {text!r}")
        count = debug[6]
        rows = [[] for _ in range(DIALOGUE_LINES)]
        columns = (
            self.oracle.read(self.at[name], count)
            for name in ("typed_x", "typed_line", "typed_char")
        )
        for x, row, char in zip(*columns):
            if char >= 32:
                rows[row].append((x, chr(char)))
        return rows, debug[5]

    def pages(self, text):
        data = text.encode("latin-1") + b"\0"
        assert len(data) <= TEXT_CAPACITY, text
        self.oracle.write(self.at["g_dialogue_debug"], bytes(4))
        self.oracle.write(self.at["dialogue_view_offset"], bytes(4))
        self.oracle.write(self.at["events.dialogue_text"], data)
        view, pages = 0, []
        while True:
            rows, following = self.layout(view, text)
            pages.append(rows)
            if not following:
                return pages
            assert following > view, (text, view, following)
            view = following
            self.oracle.write(self.at["dialogue_view_offset"], struct.pack("<H", view))


def row_faults(rows, start, pixels):
    widths = font_widths()
    faults = []
    for number, row in enumerate(rows):
        if row and (row[0][0] not in (start, start + SPEAKER_INDENT) or row[0][1] == " "):
            faults.append((number, row[0]))
        if row and row[-1][0] + widths[row[-1][1]] > start + pixels:
            faults.append((number, row[-1]))
    return faults


def full_row(pixels, spare):
    """Words filling a row of `pixels` with `spare` left, too few for a space."""
    widths = font_widths()
    text, used = "no", widths["n"] + widths["o"]
    while pixels - used > 30:
        text += " no"
        used += widths[" "] + widths["n"] + widths["o"]
    for wide in range(12):
        for narrow in range(12):
            if used + wide * widths["n"] + narrow * widths["i"] == pixels - spare:
                return text + "n" * wide + "i" * narrow
    raise AssertionError(f"No words fill {pixels - spare} pixels")


def constructed(pixels):
    """(message, expected rows of every page) with row 1, 2, 3 or 4 full."""
    cases = []
    speaker = "Mayon\xe9: "
    name = sum(font_widths()[c] for c in speaker)
    for spare in range(font_widths()[" "]):
        for full in range(1, DIALOGUE_LINES + 1):
            for prefix, indent in (("", 0), (speaker, SPEAKER_INDENT)):
                rows = [prefix + full_row(pixels - (name if prefix else 0), spare)]
                rows += [full_row(pixels - indent, spare) for _ in range(full - 1)]
                rows.append("girls!")
                cases.append((" ".join(rows), rows, indent))
    return cases


def messages():
    source = json.loads((ROOT / "build/generated/event-dialogue.json").read_text(encoding="utf-8"))
    found = {}
    for key, value in source.items():
        for page in value.replace("\ufffd", "?").split("\f"):
            text = page
            for code, name in DEFAULT_NAMES.items():
                text = text.replace("\x01" + chr(code), name)
            # Item and number substitutions have run-time values; notices use the item popup.
            if (
                "\x01" not in text
                and text.strip()
                and not text.startswith("    ")
                and "\x04" not in text
            ):
                found.setdefault(text.lstrip("\n"), key)
    return [(key, text) for text, key in found.items()]


def run(rom, out, limit=None, portraits=False):
    stem = Path(rom).with_suffix("")
    with GbaOracle(rom=rom) as oracle:
        oracle.load_battery_save(prepare_named_save("boss-magus")[0])
        probe = SceneProbe(oracle, symbol(stem.with_suffix(".sym"), "g_boot_debug"))
        probe.start_menu()
        oracle.tick(1)
        window = Window(oracle, stem)
        for _ in range(3000):
            window.show_portraits(portraits)
            oracle.tick(64)
            if probe.dialogue():
                break
        assert probe.dialogue(), oracle.status()
        window.layout(0)
        start = window.text_start()
        pixels = WIDE_WINDOW - TEXT_MARGIN - start if portraits else ROW_PIXELS

        failures = []
        for text, expected, indent in constructed(pixels):
            shown = [row for rows in window.pages(text) for row in rows if row]
            words = ["".join(char for _, char in row).rstrip() for row in shown]
            starts = [row[0][0] for row in shown]
            wanted = [
                start + (indent if number % DIALOGUE_LINES else 0)
                for number in range(len(expected))
            ]
            if words != expected or starts != wanted:
                failures.append(
                    dict(
                        message="constructed",
                        row=len(expected) - 1,
                        rows=words,
                        starts=starts,
                        expected=wanted,
                    )
                )
        pages = 0
        for key, text in messages()[:limit]:
            for rows in window.pages(text):
                pages += 1
                faults = row_faults(rows, start, pixels)
                if faults:
                    failures.append(
                        dict(
                            message=key,
                            rows=["".join(c for _, c in row) for row in rows],
                            faults=faults,
                        )
                    )
        result = dict(
            rom_sha256=oracle.system["rom_sha256"],
            portraits=portraits,
            text_start=start,
            row_pixels=pixels,
            constructed=len(constructed(pixels)),
            story_pages=pages,
            failures=failures,
        )
    Path(out).write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps({**result, "failures": len(failures)}))
    return failures


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--out", type=Path, default=ROOT / "build/dialogue-wrap-test.json")
    parser.add_argument("--limit", type=int, help="check only this many story messages")
    parser.add_argument("--portraits", action="store_true", help="check the wide window")
    arguments = parser.parse_args()
    if run(arguments.rom, arguments.out, arguments.limit, arguments.portraits):
        raise SystemExit("Rows start in the wrong place")
