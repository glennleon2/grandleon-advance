"""Read-only original-ROM evidence for Marle's normal and critical crossbow.

Replays ordinary pad input from the genuine Gato battle reached from the
unmodified Marle-joins story state. It never changes ROM, WRAM, PPU memory or
RNG. The supplied serialized state is only restored through SNES9x's API.
Source battle/menu service phase may add one frame to an action's close.
"""

from __future__ import annotations

import argparse
import ctypes as C
import hashlib
import json
from pathlib import Path

import toolpath  # noqa: F401
from roms import snes_rom
from extract_assets import ROOT, read_rom
from extract_battle_animation_assets import crossbow_effect
from snes_oracle import SnesOracle
from snes_state import SnesState
import sprites


PROFILES = {
    "close": dict(
        recipe=(
            ((), 400),
            (("RIGHT",), 1),
            ((), 8),
            (("A",), 1),
            ((), 627),
            (("A",), 1),
            ((), 1500),
        ),
        selector=3,
        poses={23: 0x24, 29: 0x25, 34: 0x2D, 49: 0x90, 59: 0x91, 79: 0x6F, 84: 0xD9},
        hurt=54,
        cells={},
        span=(132, 133),
        positions={
            23: (176, 110),
            24: (174, 110),
            29: (164, 110),
            31: (160, 110),
            79: (160, 110),
            81: (176, 110),
            84: (176, 110),
        },
    ),
    "normal": dict(
        recipe=(((), 400), (("RIGHT",), 1), ((), 8), (("A",), 1), ((), 8), (("A",), 1), ((), 500)),
        selector=2,
        poses={23: 0x37, 33: 0x8C, 43: 0x8D, 60: 0xD9},
        hurt=62,
        cells={
            44: (302, 149, 54),
            45: (302, 139, 38),
            46: (302, 139, 38),
            50: (264, 135, 30),
            52: (268, 135, 30),
            54: (270, 135, 30),
        },
        span=(137, 138),
    ),
    "critical": dict(
        recipe=(
            (("R",), 1),
            ((), 12),
            (("A",), 1),
            ((), 8),
            (("A",), 1),
            ((), 508),
            (("A",), 1),
            ((), 8),
            (("A",), 1),
            ((), 500),
        ),
        selector=15,
        poses={28: 0x37, 41: 0x8C, 51: 0x8D, 68: 0xD9},
        hurt=70,
        cells={
            51: (300, 136, 64),
            52: (300, 136, 64),
            53: (300, 168, 86),
            54: (300, 152, 75),
            55: (300, 136, 64),
            59: (264, 136, 64),
            61: (268, 136, 64),
            63: (270, 136, 64),
        },
        span=(146, 147),
    ),
}


def state_view(o):
    r = o.wram()
    return dict(
        frame=o.frame,
        selected=r[0x95D5],
        action=r[0xA013],
        actor=r[0xAE91],
        selector=r[0x9877],
        poses=list(r[0x9907:0x9912]),
        facing=list(r[0x96DB:0x96E6]),
        cursor=list(r[0xA13A:0xA145]),
        dwells=list(r[0xA12F:0xA13A]),
        anims=list(r[0xA145:0xA150]),
        x=list(r[0x1D0C:0x1D17]),
        y=list(r[0x1D23:0x1D2E]),
        fx_x=list(r[0xA240:0xA250:2]),
        fx_y=list(r[0xA250:0xA260:2]),
        fx_state={
            hex(p): list(r[p : p + n])
            for p, n in (
                (0xA1A8, 1),
                (0xA1B0, 1),
                (0xA1B8, 1),
                (0xA1D8, 1),
                (0xA230, 1),
                (0xA2C0, 1),
                (0xA260, 2),
                (0xA270, 2),
                (0x5DDD, 3),
            )
        },
    )


def ppu_view(o):
    buf = C.create_string_buffer(o.lib.retro_serialize_size())
    if not o.lib.retro_serialize(buf, len(buf)):
        raise AssertionError("Original state capture failed")
    return SnesState(buf.raw)


def pack_cell(s, tile):
    packed = bytearray()
    for index in (tile, tile + 1, tile + 16, tile + 17):
        raster = list(sprites.decode_tiles(s.vram[index * 32 : (index + 1) * 32], 4))[0]
        packed.extend(raster[x] | raster[x + 1] << 4 for x in range(0, 64, 2))
    return bytes(packed)


def run(state):
    evidence = []
    checks = 0
    atlas = crossbow_effect(read_rom())

    def check(condition, message):
        nonlocal checks
        checks += 1
        if not condition:
            raise AssertionError(message)

    for label, profile in PROFILES.items():
        o = SnesOracle(snes_rom())
        try:
            o.load(state)
            rows = []
            birth = None
            initial = None
            span = None
            for keys, frames in profile["recipe"]:
                for _ in range(frames):
                    o.run(1, keys)
                    row = state_view(o)
                    if row["action"] and row["actor"] == 1:
                        if birth is None:
                            birth = o.frame
                            initial = (row["x"][1], row["y"][1])
                        row["rel"] = o.frame - birth
                        s = ppu_view(o)
                        row["effects"] = [
                            {
                                k: s.ppu[f"OBJ{i}.{k}"]
                                for k in (
                                    "HPos",
                                    "VPos",
                                    "Name",
                                    "Priority",
                                    "Palette",
                                    "Size",
                                    "HFlip",
                                    "VFlip",
                                )
                            }
                            for i in range(128)
                            if 0x100 <= s.ppu[f"OBJ{i}.Name"] < 0x140
                            and s.ppu[f"OBJ{i}.Palette"] == 0
                            and s.ppu[f"OBJ{i}.VPos"] < 224
                        ]
                        rows.append(row)
                        if "positions" not in profile:
                            check(
                                (row["x"][1], row["y"][1]) == initial,
                                f"{label}: original Marle stays planted",
                            )
                        elif row["rel"] in profile["positions"]:
                            check(
                                (row["x"][1], row["y"][1]) == profile["positions"][row["rel"]],
                                f"{label}: original arena-cell approach and home return",
                            )
                        check(row["selector"] == profile["selector"], f"{label}: source selector")
                        if row["rel"] in profile["poses"]:
                            check(
                                row["poses"][1] == profile["poses"][row["rel"]],
                                f"{label}: source pose at{row['rel']}",
                            )
                        if row["rel"] == profile["hurt"]:
                            check(row["poses"][6] == 0x0C, f"{label}: source victim hurt pose")
                        if row["rel"] in profile["cells"]:
                            tile, x, y = profile["cells"][row["rel"]]
                            matching = [
                                cell
                                for cell in row["effects"]
                                if (cell["Name"], cell["HPos"], cell["VPos"]) == (tile, x, y)
                            ]
                            check(
                                len(matching) == 1,
                                f"{label}: original projectile/impact at{row['rel']}",
                            )
                            cell = matching[0]
                            frame = atlas["tile_codes"].index(tile)
                            check(
                                pack_cell(s, tile) == atlas["tiles"][frame],
                                f"{label}: ROM atlas equals original VRAM",
                            )
                            bank = atlas["frame_palette"][frame]
                            check(
                                s.cgram[129:132] == atlas["palettes"][bank][1:4],
                                f"{label}: original effect palette",
                            )
                            check(
                                cell["Priority"] == 3,
                                f"{label}: original foreground effect priority",
                            )
                            o.save(ROOT / f"build/oracle/marle-crossbow-{label}-{row['rel']}")
                    elif birth is not None:
                        span = o.frame - birth
                        break
                if span is not None:
                    break
            check(birth is not None, f"{label}: normal controller input reaches Marle action")
            check(span in profile["span"], f"{label}: original action boundary")
            trace = ROOT / f"build/re/marle-crossbow-source-{label}-trace.json"
            trace.write_text(json.dumps(rows, indent=2) + "\n")
            evidence.append(
                dict(
                    profile=label,
                    recipe=profile["recipe"],
                    source_state=str(state),
                    state_sha256=hashlib.sha256(state.read_bytes()).hexdigest(),
                    action_start=birth,
                    action_span=span,
                    trace=str(trace),
                    system=o.system,
                )
            )
        finally:
            o.close()
    report = dict(
        passed=True,
        checks=checks,
        cases=evidence,
        scope="Ordinary controller input and read-only original RAM/OAM/VRAM; no memory or RNG patches",
    )
    (ROOT / "build/re/snes-crossbow-test-report.json").write_text(
        json.dumps(report, indent=2) + "\n"
    )
    print(json.dumps(dict(passed=True, checks=checks, cases=len(evidence))))
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--state", type=Path, default=ROOT / "build/oracle/crossbow-gato-approach.state"
    )
    run(parser.parse_args().state)
