"""The five interstitial staff pages in the native attract demo, on the cartridge.

The title idles out into the demo without input, which reaches every page
through its own FF61 event. Each page's tiles, map, brightness and return to
the field are checked, and one frame of each is captured.
"""

import hashlib
import json
import struct
import zlib

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from emulator_test import ROOT, emulator_lock, pass_health_warning, symbol
from gba_oracle import GbaOracle
from stack_probe import stack_usage

BOOT_PLAY, BOOT_CREDITS = 5, 10
PAGES = 5
LAST_VISIT = 105
CAPTURE_VISIT = 60
FRAME_LIMIT = 14000
BG_TILES, BG_MAP, BG_PALETTE = 0x06000000, 0x06004000, 0x05000000
MAP_BYTES = 1280
PAGE_RECORD_BYTES = 8
PACKET_HEADER_BYTES = 8


def stored_page(machine, record):
    """A page's (map, tiles) as the cartridge stores them, expanded on the host."""
    address, count = struct.unpack("<IH", machine.read(record, 6))
    length, tag = struct.unpack("<II", machine.read(address, PACKET_HEADER_BYTES))
    expanded = zlib.decompress(machine.read(address + PACKET_HEADER_BYTES, length - 4), wbits=-15)
    if len(expanded) != tag >> 8 or len(expanded) != MAP_BYTES + count * 32:
        raise ValueError("Staff page packet has the wrong size")
    return expanded[:MAP_BYTES], expanded[MAP_BYTES:]


def run():
    checks = []
    captures = []
    seen = []

    def check(condition, label):
        if not condition:
            raise AssertionError(label)
        checks.append(label)

    with (
        emulator_lock(wait_seconds=900),
        GbaOracle(directory=ROOT / "build/oracle/staff-credits") as o,
    ):
        sym = GAME_SYMBOLS
        boot_at = symbol(sym, "g_boot_debug")
        credits_at = symbol(sym, "credits")
        pages_at = symbol(sym, "ct_credits_pages")

        def phase():
            return struct.unpack("<16I", o.read(boot_at, 64))[1]

        o.load_battery_save(b"\xff" * 32768)
        for _ in range(128):
            try:
                o.state()
                break
            except RuntimeError:
                o.run(1)
        pass_health_warning(o, sym)
        previous = phase()
        for _ in range(FRAME_LIMIT):
            o.run(1, 0)
            current = phase()
            frame, page, _, shown, done = struct.unpack("<H4B", o.read(credits_at, 6))
            if current == BOOT_CREDITS and frame == CAPTURE_VISIT and page not in seen:
                tilemap, tiles = stored_page(o, pages_at + (page - 1) * PAGE_RECORD_BYTES)
                check(shown == 15, f"page {page} holds at full brightness")
                check(o.read(BG_PALETTE + 2, 2) != b"\0\0", f"page {page} text colour is visible")
                check(o.read(BG_TILES, len(tiles)) == tiles, f"page {page} tiles are installed")
                check(o.read(BG_MAP, MAP_BYTES) == tilemap, f"page {page} map is installed")
                path = ROOT / "build/previews" / f"staff-credits-page{page}.png"
                o.screenshot(path)
                captures.append(str(path))
                seen.append(page)
            if previous == BOOT_CREDITS and current == BOOT_PLAY:
                check(
                    frame == LAST_VISIT and done == 1,
                    f"page {page} returns to the field after 105 visits",
                )
                if len(seen) == PAGES:
                    break
            previous = current
        check(seen == list(range(1, PAGES + 1)), "the demo shows the five pages in order")
        result = dict(
            passed=True,
            checks=checks,
            captures=captures,
            identity=o.system,
            stack=stack_usage(o),
            rom_matches_current_file=o.system["rom_sha256"]
            == hashlib.sha256(o.rom_path.read_bytes()).hexdigest(),
            scope="Idle title into the native attract demo; one A press on the health page, no memory writes",
        )
    (ROOT / "build/credits-route-report.json").write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(dict(passed=True, checks=len(checks), captures=captures), indent=2))
    return result


if __name__ == "__main__":
    run()
