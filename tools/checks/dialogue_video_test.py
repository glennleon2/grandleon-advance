"""Check native dialogue row bounds and word wrapping through ordinary input."""

from __future__ import annotations

import json
import struct

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from checkpoints import prepare_named_save
from dialogue_layout import DIALOGUE_LINES, font_widths
from early_scene_test import SceneProbe, edit_save_body
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle

# The first text column and the end of a row, alone in the window and beside a face.
PLAIN_EDGES = 7, 185
PORTRAIT_EDGES = 43, 233

# Below the Pit Boss of the Arena of the Ages, in pixels.
PIT_BOSS_FRONT = 328, 184


def check_arena_answers():
    """The Arena's answers stand one to a line under a short question, or in the small window
    though they would fit two to a line."""
    names = "g_boot_debug", "dialogue_answers_columns", "choice_window_lines"
    boot, columns, lines = (symbol(GAME_SYMBOLS, name) for name in names)
    save = bytearray(prepare_named_save("arena-stables")[0])
    with edit_save_body(save) as body:
        struct.pack_into("<HH", body, 2, *PIT_BOSS_FRONT)
    with emulator_lock(), GbaOracle() as oracle:
        oracle.load_battery_save(bytes(save))
        probe = SceneProbe(oracle, boot)
        probe.start_menu()
        oracle.tick(1)
        oracle.tick(0, 200)
        oracle.tick(64, 16)
        oracle.tick(1)
        layouts = {}
        for _ in range(40):
            oracle.tick(0, 200)
            text = probe.dialogue().strip()
            layouts[text.split("\n")[0]] = oracle.read(columns, 1)[0], oracle.read(lines, 1)[0]
            if "enter in Tier 1?" in text:
                break
            oracle.tick(1)
    assert layouts["Pit Boss: What do you say? Want to enter a monster battle?"] == (0, 2), layouts
    assert layouts["Tier 1:  100 G"] == (0, 4), layouts
    assert layouts["Pit Boss: You want to enter in Tier 1?"] == (1, 0), layouts


def run():
    symbols = GAME_SYMBOLS
    names = (
        "g_boot_debug",
        "g_battle_debug",
        "g_dialogue_debug",
        "typed_x",
        "typed_line",
        "typed_char",
        "dialogue_wide",
    )
    addresses = {name: symbol(symbols, name) for name in names}
    pages = {}
    widths = font_widths()
    frames_to_battle = {}
    for fixture in ("boss-magus", "boss-golem", "gato"):
        with emulator_lock(), GbaOracle() as oracle:
            oracle.load_battery_save(prepare_named_save(fixture)[0])
            probe = SceneProbe(oracle, addresses["g_boot_debug"])
            probe.start_menu()
            oracle.tick(1)
            oracle.tick(0, 4)
            if fixture == "gato":
                oracle.tick(0, 16)
                oracle.tick(16, 9)
                oracle.tick(64, 11)
                oracle.tick(1)
                oracle.tick(0)
            for frame in range(7000):
                text = probe.dialogue()
                debug = struct.unpack("<9I", oracle.read(addresses["g_dialogue_debug"], 36))
                if text and debug[0] == 0x474C4443 and debug[6] and debug[6] == debug[7]:
                    key = (text, debug[4])
                    if key not in pages:
                        count = debug[6]
                        xs = oracle.read(addresses["typed_x"], count)
                        rows = oracle.read(addresses["typed_line"], count)
                        chars = oracle.read(addresses["typed_char"], count)
                        wide = oracle.read(addresses["dialogue_wide"], 1)[0]
                        left, right = PORTRAIT_EDGES if wide else PLAIN_EDGES
                        lines = [""] * DIALOGUE_LINES
                        ends = [0] * DIALOGUE_LINES
                        starts = [0] * DIALOGUE_LINES
                        for x, row, char in zip(xs, rows, chars):
                            if char < 32:
                                continue
                            assert row < DIALOGUE_LINES, (text, row)
                            assert left <= x, (text, x, char)
                            assert x + widths[chr(char)] <= right, (text, x, char)
                            if not lines[row]:
                                starts[row] = x
                            lines[row] += chr(char)
                            ends[row] = x + widths[chr(char)]
                        if "\n" not in text and "\r" not in text:
                            for row in range(DIALOGUE_LINES - 1):
                                if lines[row] and lines[row + 1] and starts[row + 1] > 0:
                                    word = lines[row + 1].lstrip().split(" ")[0]
                                    needed = widths[" "] + sum(widths[c] for c in word)
                                    assert ends[row] + needed > right, (text, lines, row)
                        pages[key] = dict(text=text, view=debug[4], lines=lines)
                        if sum(bool(line) for line in lines) == DIALOGUE_LINES:
                            oracle.screenshot(ROOT / "build/previews/dialogue-three-lines.png")
                battle = struct.unpack("<32I", oracle.read(addresses["g_battle_debug"], 128))
                if battle[1]:
                    break
                oracle.tick((64 if fixture == "boss-magus" else 0) | (1 if frame % 40 >= 20 else 0))
            assert battle[1] in (1, 2), oracle.status()
            frames_to_battle[fixture] = frame
            identity = oracle.system["rom_sha256"]
    assert len(pages) >= 5, len(pages)
    assert any(all(page["lines"]) for page in pages.values()), "No full native page observed"
    result = dict(
        rom_sha256=identity,
        native_pages=len(pages),
        frames_to_battle=frames_to_battle,
        max_rows=DIALOGUE_LINES,
        pages=list(pages.values()),
    )
    path = ROOT / "build/dialogue-video-test.json"
    path.write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps({key: value for key, value in result.items() if key != "pages"}))


if __name__ == "__main__":
    run()
    check_arena_answers()
