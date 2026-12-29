"""Exercise battle-effect field-layer loans (BG3 and tint) in two original encounters.

The checkpoint prepares the battle. The probe grants learned techs and MP so
it can select the techs using ordinary menu input; this is not an earned route.
"""

import argparse
from pathlib import Path
import struct

import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS
from battle_pan_report import open_checkpoint
from dev_tech_probe import poke
from emulator_test import emulator_lock, symbol
from effect_pair_tables import VALUE_EXACT
from gba_oracle import GbaOracle


def battle(o, sym):
    return struct.unpack("<32I", o.read(symbol(sym, "g_battle_debug"), 128))


# Menu input from the battle's first ready turn, and the script each selects.
# Delta Force is the first triple; Lightning is Crono's third tech; Fire Whirl
# (Crono and Lucca, a windowed red tint) is the fourth combo.
TECHS = {
    "delta": ((1, 16, 128, 1, 256, 1, 1), 0x63),
    "lightning": ((1, 16, 1, 16, 16, 1, 1), 0x03),
    "fire-whirl": ((1, 16, 128, 1, 128, 16, 1, 1, 1), 0x3C),
}
# Yakra's room has the altar's light on a layer of its own.
LIT_CHECKPOINT = "boss-yakra"
NO_LAYER = 255
SCENE_BYTES = 136  # sizeof(CtGbaScene)
PAIRS_BYTES = 24  # sizeof(CtEffectPairs)


def loan_size(sym):
    """Byte size of one FxLoan, from the distance to the next data symbol."""
    start = symbol(sym, "fx_loans")
    following = []
    for line in Path(sym).read_text().splitlines():
        fields = line.split()
        if len(fields) >= 3 and fields[1] in "bBdD":
            address = int(fields[0], 16)
            if address > start:
                following.append(address)
    return (min(following) - start) // 2


def loan(o, loans_at, size, index):
    """One FxLoan record: lent layer, receiver, valid flag, merged screen block.

    A loan being prepared for a coming effect names its layers but has lent nothing yet.
    """
    host, receiver, valid, _, screen = o.read(loans_at + index * size, 5)
    return host if valid else NO_LAYER, receiver, valid, screen


def tile_pixels(o, entry):
    """The 8x8 colour indices of a screen entry's 4bpp tile, flips applied."""
    data = o.read(0x06000000 + (entry & 0x3FF) * 32, 32)
    pixels = [[(data[y * 4 + x // 2] >> ((x & 1) * 4)) & 15 for x in range(8)] for y in range(8)]
    if entry & 0x400:
        pixels = [row[::-1] for row in pixels]
    if entry & 0x800:
        pixels = pixels[::-1]
    return pixels


def visible_cells(o, sym, layer):
    """Ring cells the layer shows this frame (drawn_x0..x1, drawn_y0..y1)."""
    x0, y0, x1, y1 = (
        struct.unpack("<i", o.read(symbol(sym, name) + layer * 4, 4))[0]
        for name in ("drawn_x0", "drawn_y0", "drawn_x1", "drawn_y1")
    )
    return {(y & 31) * 32 + (x & 31) for y in range(y0, y1) for x in range(x0, x1)}


def field_ring_address(o, sym, layer):
    """The source ring, including a ring borrowed from VRAM into battle scratch."""
    mask = o.read(symbol(sym, "fx_field_map_mask"), 1)[0]
    if mask & (1 << layer):
        return symbol(sym, "menu_cache") + 2048 * 4 + layer * 2048
    return 0x0600E000 + layer * 2048


def prepared_pairs(o, sym, scene):
    """{front << 16 | back: value} of the room's pair table (CtEffectPairs in src/field/effect_pairs.h)."""
    record = (
        symbol(sym, "ct_effect_pairs")
        + (scene - symbol(sym, "ct_gba_scenes")) // SCENE_BYTES * PAIRS_BYTES
    )
    keys, values, _, _, count = struct.unpack("<4IH", o.read(record, 18))
    return (
        dict(
            zip(
                struct.unpack(f"<{count}I", o.read(keys, count * 4)),
                struct.unpack(f"<{count}H", o.read(values, count * 2)),
            )
        )
        if count
        else {}
    )


def check_merge(o, sym, video_at, host, receiver, screen, where, visible):
    """Compare a merged screen block with its two field maps; return (kept, unmatched, late).

    Late cells show their front cell alone although the back one shows through it.
    A row that a pan uncovers is merged in RAM and reaches the screen block with the
    next frame's copy, so run() allows one such cell for one frame.

    Unmatched cells are both-filled visible cells whose colours no palette row
    holds; their composite uses the row nearest to those colours
    (tools/effect_pair_tables.py), so its pixels are only near the originals.

    The receiver draws at the lent layer's priority. A cell both fill holds a
    composite tile (the front cell's pixels over the back's, in one palette
    row), the front cell alone where its tile hides the back wholly, or
    the nearest-colour composite above.
    """
    source = struct.unpack("<1024H", o.read(field_ring_address(o, sym, host), 2048))
    base = struct.unpack("<1024H", o.read(field_ring_address(o, sym, receiver), 2048))
    merged = struct.unpack("<1024H", o.read(0x06000000 + screen * 0x800, 2048))
    scene = struct.unpack("<I", o.read(video_at, 4))[0]
    priority = [o.read(scene + 76 + layer * 4, 1)[0] & 3 for layer in (host, receiver)]
    # Both test maps have a receiver at the lent layer's priority, which is preferred.
    assert priority[0] == priority[1], (
        *where,
        "merged across priorities",
        host,
        receiver,
        priority,
    )
    tile_count = struct.unpack("<H", o.read(scene + 52, 2))[0]
    palette_at = struct.unpack("<I", o.read(scene + 4, 4))[0]
    rows = struct.unpack("<16H", o.read(palette_at, 32))
    pool = symbol(sym, "ct_palette_rows")
    palette = tuple(
        colour for row in rows for colour in struct.unpack("<16H", o.read(pool + row * 32, 32))
    )
    live = struct.unpack("<256H", o.read(symbol(sym, "palette"), 512))  # Rooms cycle some colours.
    pairs = prepared_pairs(o, sym, scene)
    host_front = host < receiver
    kept = unmatched = 0
    late = set()
    for cell, (a, b0, actual) in enumerate(zip(source, base, merged)):
        front, back = (a, b0) if host_front else (b0, a)
        if not back & 0x3FF or not front & 0x3FF:
            expected = front if front & 0x3FF else back
            # Nothing shows a stale ring cell, and either ring may have reused it since.
            assert actual == expected or cell not in visible, (
                *where,
                host,
                receiver,
                cell,
                a,
                b0,
                actual,
            )
            kept += int(bool(a & 0x3FF))
            continue
        if cell not in visible:
            continue  # Nothing shows a stale ring cell.
        if actual == front:
            top, under = tile_pixels(o, front), tile_pixels(o, back)
            back_colours = {
                palette[(back >> 12) * 16 + q]
                for line, over in zip(under, top)
                for q, p in zip(line, over)
                if q and not p
            }
            if not back_colours:
                kept += int(bool(a & 0x3FF))  # the front cell hides the back one wholly
                continue
            late.add(cell)
            continue
        assert actual & 0x3FF >= tile_count, (*where, "not a composite", cell, a, b0, actual)
        got, top, under = tile_pixels(o, actual), tile_pixels(o, front), tile_pixels(o, back)
        exact = pairs.get(front << 16 | back, 0) & VALUE_EXACT
        unmatched += int(not exact)
        for y in range(8):
            for x in range(8):
                if not exact and (top[y][x] or under[y][x]):
                    assert got[y][x], (*where, "approximated pixel missing", cell, x, y)
                    continue
                if top[y][x]:
                    want = live[(front >> 12) * 16 + top[y][x]]
                elif under[y][x]:
                    want = live[(back >> 12) * 16 + under[y][x]]
                else:
                    want = None
                have = live[(actual >> 12) * 16 + got[y][x]] if got[y][x] else None
                assert have == want, (*where, "composite pixel", cell, x, y, have, want)
        kept += 1
    return kept, unmatched, late


def check_lights(o, sym, host, where):
    """The room's lights stay on the screen beside an effect's picture."""
    lights = o.read(symbol(sym, "fx_room_lights"), 1)[0]
    assert lights, (*where, "the room has no light layer")
    assert not lights >> host & 1, (*where, "the picture took the light's layer")
    shown = o.read(0x04000001, 1)[0]
    assert shown & lights == lights, (*where, "the light went out", shown, lights)
    control, alpha = struct.unpack("<HH", o.read(0x04000050, 4))
    assert control & lights == lights and alpha == 0x1010, (*where, "blend", control, alpha)


def run(checkpoint, tech="delta", dev=False):
    sym = GAME_SYMBOLS
    rom = GAME
    with GbaOracle(rom) as o:
        open_checkpoint(o, symbol(sym, "g_developer_debug"), checkpoint)
        vm = symbol(sym, "g_world")
        poke(o, vm + 0x2830, [8] * 7)
        poke(o, vm + 0x283E, [255] * 30)
        for pc in range(3):
            poke(o, vm + 0x2600 + pc * 80 + 7, [99, 0, 99, 0])
        if checkpoint == "mystic-mts":
            for _ in range(120):
                o.tick(64)
        else:
            for _ in range(1800):
                o.tick(0)
                if o.state()[5] == 5:
                    break
        for _ in range(2500):
            o.tick(0)
            b = battle(o, sym)
            if b[1] == 2 and all(b[16 + k] >> 24 == 1 for k in range(3)) and not b[8]:
                break
        else:
            raise AssertionError(checkpoint + ": party never became ready")
        keys, script_id = TECHS[tech]
        for key in keys:
            o.tick(key)
        host_at = symbol(sym, "fx_bg_host")
        count_at = symbol(sym, "layer_count")
        script_at = symbol(sym, "g_battle_script_debug")
        video_at = symbol(sym, "video")
        loans_at = symbol(sym, "fx_loans")
        loan_bytes = loan_size(sym)
        preserved = 0
        unmatched = 0
        active = 0
        restored = False
        late_before = {}
        for _ in range(1000):
            if checkpoint == "mystic-mts" and tech != "fire-whirl" and active:
                # Exercise a borrowed field layer with opaque map cells even
                # when the automatic selector chooses an empty layer here.
                # Layer 1 (BG2 high) and layer 3 (BG2 low) never share a cell.
                poke(o, host_at, [1])
            o.tick(0)
            b = battle(o, sym)
            script = struct.unpack("<I", o.read(script_at, 4))[0]
            loans = [loan(o, loans_at, loan_bytes, n) for n in range(2)]
            if b[8]:
                assert (script >> 16) & 255 == script_id, "Wrong tech selected"
                host = o.read(host_at, 1)[0]
                count = o.read(count_at, 1)[0]
                if host == 255 and all(lent[0] == 255 for lent in loans):
                    continue
                active += 1
                if count < 4 and host != 255:
                    assert host == 3, "Effect did not use the spare background layer"
                    continue
                if active < 4:
                    continue  # Allow the first map upload to reach VBlank.
                if checkpoint == LIT_CHECKPOINT:
                    check_lights(o, sym, host, (checkpoint, tech, active))
                controls = struct.unpack("<4H", o.read(0x04000008, 8))
                for lent, receiver, valid, screen in loans:
                    if lent == 255 or not valid or (controls[receiver] >> 8) & 31 != screen:
                        continue
                    kept, skipped, late = check_merge(
                        o,
                        sym,
                        video_at,
                        lent,
                        receiver,
                        screen,
                        (checkpoint, tech, active),
                        visible_cells(o, sym, receiver),
                    )
                    where = (checkpoint, tech, active, "back cell dropped", late)
                    assert len(late) <= 1 and not late & late_before.get(lent, set()), where
                    late_before[lent] = late
                    preserved += kept
                    unmatched += skipped
            elif active:
                o.tick(0, 2)
                loans = [loan(o, loans_at, loan_bytes, n) for n in range(2)]
                restored = o.read(host_at, 1)[0] == 255 and all(lent[0] == 255 for lent in loans)
                break
        assert active and restored, checkpoint + ": effect did not run and release its layer"
        if checkpoint in ("mystic-mts", LIT_CHECKPOINT):
            assert preserved, "No field cells were preserved"
        print(
            checkpoint,
            tech,
            ":",
            active,
            "effect frames,",
            preserved,
            "preserved cells,",
            unmatched,
            "approximated (no palette row holds both), field restored",
        )


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--dev", action="store_true")
    args = parser.parse_args()
    with emulator_lock(wait_seconds=300):
        for checkpoint, tech in (
            ("mystic-mts", "delta"),
            ("mystic-mts", "lightning"),
            ("mystic-mts", "fire-whirl"),
            ("boss-queen-zeal", "delta"),
            (LIT_CHECKPOINT, "lightning"),
        ):
            run(checkpoint, tech, args.dev)


if __name__ == "__main__":
    main()
