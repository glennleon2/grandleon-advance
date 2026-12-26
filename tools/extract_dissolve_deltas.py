"""Generate sparse SNES enemy dissolve changes in GBA OBJ tile order.

The event stream is gap-coded, grouped by dissolve step, and compressed with
LZ4 matches limited to a 256-byte history. It is generated entirely from the
local source ROM and the same sprite packer used by the playable cartridge.
"""

import argparse
import json
import os
from pathlib import Path
from collections import defaultdict
from concurrent.futures import ProcessPoolExecutor
from functools import lru_cache
from extract_assets import ROOT, read_rom
from extract_opening_assets import sprites, sprite_data, pack_sprite
from extract_battle_animation_assets import dissolve_tables
from dream_enemies import ADDED_ENEMIES
from dream_sprite_assets import enemy_cells
from gba_video import build_sprite
from dissolve_priority import (
    priority_layers,
    priority_frame_events,
    split_phase_tiles,
    encode_groups,
)
from roms import snes_rom

W = ((8, 16, 32, 64), (16, 32, 32, 64), (8, 8, 16, 32))
H = ((8, 16, 32, 64), (8, 8, 16, 32), (16, 32, 32, 64))


def var(n):
    out = bytearray()
    while n >= 128:
        out.append((n & 127) | 128)
        n >>= 7
    out.append(n)
    return out


def compress(data, window=256):
    # LZ4 block, retaining at most 256 bytes for streaming decompression.
    data = bytes(data)
    out = bytearray()
    at = anchor = 0
    heads = defaultdict(list)

    def ext(n):
        while n >= 255:
            out.append(255)
            n -= 255
        out.append(n)

    def remember(p):
        if p + 4 <= len(data):
            a = heads[data[p : p + 4]]
            a.append(p)
            while a and a[0] < p - window:
                a.pop(0)

    while at <= len(data) - 12:
        candidates = heads.get(data[at : at + 4], ())
        best = 0
        distance = 0
        for p in reversed(candidates):
            if p < at - window:
                break
            n = 4
            while at + n < len(data) - 5 and data[p + n] == data[at + n]:
                n += 1
            if n > best:
                best = n
                distance = at - p
        if best < 4:
            remember(at)
            at += 1
            continue
        lit = at - anchor
        out.append(min(lit, 15) << 4 | min(best - 4, 15))
        if lit >= 15:
            ext(lit - 15)
        out.extend(data[anchor:at])
        out.extend((distance & 255, distance >> 8))
        if best >= 19:
            ext(best - 19)
        for p in range(at, at + best):
            remember(p)
        at += best
        anchor = at
    lit = len(data) - anchor
    out.append(min(lit, 15) << 4)
    if lit >= 15:
        ext(lit - 15)
    out.extend(data[anchor:])
    return bytes(out)


# The Dream Devourer leaves through its own knockout sequence.
SCRIPTED_KNOCKOUTS = (296,)
DISSOLVE_SPRITES = 297
WORKERS = 4


def cell_layers(cells, frame, order):
    """Each pixel's colours from front to back, as priority_layers gives them."""
    # build_sprite splits a sprite without a priority map at this row.
    split = max(0, min(cells["height"], cells["anchor_y"] - 16)) - cells["anchor_y"]
    tiles = cells["tiles"]
    pixels = {}
    for x, y, w, h, flip_x, flip_y, at in cells["objects"][frame]:
        for py in range(h):
            for px in range(w):
                sx = w - 1 - px if flip_x else px
                sy = h - 1 - py if flip_y else py
                color = (
                    tiles[at + ((sy // 8) * (w // 8) + sx // 8) * 32 + (sy % 8) * 4 + (sx % 8) // 2]
                    >> ((sx & 1) * 4)
                    & 15
                )
                if color:
                    pixels.setdefault((x + px, y + py), []).append(
                        (order[(py % 8) * 8 + px % 8], color, int(y + py >= split))
                    )
    return pixels


def frame_record(layers, sp, obj, dense, order):
    """One assembly's dissolve, ready to store."""
    groups, pieces, tile_count = priority_frame_events(layers, sp, obj, dense)
    phases, rest = split_phase_tiles(groups, tile_count, order)
    changes, counts = encode_groups(rest)
    if max(counts) > 255 or tile_count > 255 or len(pieces) > 255:
        raise ValueError("Dissolve frame exceeds encoding limits")
    return (changes, counts, pieces, tile_count, phases), compress(changes)


@lru_cache(maxsize=1)
def source_tables(rom_path):
    """The ROM and its sprite tables, read once in each worker."""
    rom = read_rom(rom_path)
    return rom, sprites.parse_tables(rom), dissolve_tables(rom)["order"]


def original_sprite(rom_path, sid):
    """One SNES enemy: identity, actions and dissolve records by assembly."""
    rom, tables, order = source_tables(rom_path)
    sp = sprite_data(rom, sid)
    obj = pack_sprite(sp)
    actions = sp["animations"][:64]
    used = {f for anim in actions for fs, _ in anim for f in fs} | {0}
    if sprites.read_header(rom, sid)["assembly"] == 155:
        used.update((5, 6))
    return (
        sid,
        actions,
        {
            frame: frame_record(
                priority_layers(rom, sid, frame, order, tables),
                sp,
                obj,
                sp["assembly_frames"][frame],
                order,
            )
            for frame in sorted(used)
        },
    )


def added_sprite(rom_path, enemy, poses):
    """The same for an enemy the DS version adds. Its assemblies are its cells."""
    order = source_tables(rom_path)[2]
    cells = enemy_cells(enemy)
    obj = build_sprite(cells["frames"], cells["width"], cells["height"], cells["anchor_y"])
    used = {0} | {f for f in poses if f < len(cells["frames"])}
    return (
        256 + enemy,
        [],
        {
            frame: frame_record(cell_layers(cells, frame, order), cells, obj, frame, order)
            for frame in sorted(used)
        },
    )


def added_poses():
    """The cells each added enemy's battle actions show."""
    rows = json.loads((ROOT / "build/generated/nds/dream-sprites.json").read_text())["sprites"]
    return {
        row["enemy_id"]: sorted(
            {
                f
                for action in row["field_animation"]["actions"]
                for facing in action["slots_by_facing"]
                for f in facing or ()
            }
        )
        for row in rows
        if row["enemy_id"] in ADDED_ENEMIES and row["enemy_id"] not in SCRIPTED_KNOCKOUTS
    }


def extract(rom_path, manifest, out):
    ids = sorted(s["id"] for s in manifest["sprites"] if 256 <= s["id"] < 512)
    order = source_tables(rom_path)[2]
    lines = [
        "/* Generated from the local SNES ROM and the DS sprite cells. */",
        '#include "battle_dissolve_deltas.h"',
    ]
    positions = [[q for q in range(64) if order[q] == level] for level in range(32)]
    if any(len(p) != 2 for p in positions):
        raise ValueError("CD:010A order must visit two positions a level")
    lines.append(
        "const uint8_t ct_dissolve_level_positions[32][2] = {"
        + ",".join("{%d,%d}" % tuple(p) for p in positions)
        + "};"
    )
    stats_phase = dict(tiles=0, phase_tiles=0)
    entries = ["{0,0,0,0}"] * DISSOLVE_SPRITES
    stats = dict(sprites=0, frames=0, raw=0, compressed=0, max_raw=0, max_events=0)
    records, dedup = [], {}
    # Identical step lists, action tables and frame tables are stored once.
    step_lists, action_tables, frame_tables = {}, {}, {}
    with ProcessPoolExecutor(min(WORKERS, os.cpu_count() or 1)) as pool:
        jobs = [pool.submit(original_sprite, rom_path, sid) for sid in ids]
        jobs += [
            pool.submit(added_sprite, rom_path, enemy, poses)
            for enemy, poses in sorted(added_poses().items())
        ]
        built = [job.result() for job in jobs]
    for sid, actions, frames in built:
        labels = ["65535"] * 256
        for frame, (key, packed) in frames.items():
            changes, counts, pieces, tile_count, phases = key
            if key not in dedup:
                name = f"dd_{sid}_{frame}"
                dedup[key] = len(records)
                if packed:
                    lines.append(
                        f"static const uint8_t {name}_p[] = {{" + ",".join(map(str, packed)) + "};"
                    )
                lines.append(
                    f"static const uint8_t {name}_t[] = {{" + ",".join(map(str, phases)) + "};"
                )
                if pieces:
                    lines.append(
                        f"static const CtDissolvePiece {name}_pieces[] = {{"
                        + ",".join("{%d,%d,%d,%d}" % p for p in pieces)
                        + "};"
                    )
                records.append(
                    f"{{{len(packed)},{len(changes)},{{"
                    + ",".join(map(str, counts))
                    + "},"
                    + (name + "_p" if packed else "0")
                    + ","
                    + (name + "_pieces" if pieces else "0")
                    + f",{tile_count},{len(pieces)},{name}_t"
                    + "}"
                )
                stats_phase["tiles"] += tile_count
                stats_phase["phase_tiles"] += sum(p != 255 for p in phases)
                stats["frames"] += 1
                stats["raw"] += len(changes)
                stats["compressed"] += len(packed)
                stats["max_raw"] = max(stats["max_raw"], len(changes))
                stats["max_events"] = max(stats["max_events"], max(counts))
            labels[frame] = str(dedup[key])
        frame_count = max(frames) + 1
        frames_key = tuple(labels[:frame_count])
        if frames_key not in frame_tables:
            frame_tables[frames_key] = f"dd_{sid}_frames"
            lines.append(
                f"static const uint16_t dd_{sid}_frames[{frame_count}] = {{"
                + ",".join(frames_key)
                + "};"
            )
        frames_name = frame_tables[frames_key]
        labels = []
        for a, anim in enumerate(actions):
            if not anim:
                labels.append("0")
                continue
            steps = tuple(f for fs, _ in anim for f in fs)
            if steps not in step_lists:
                step_lists[steps] = f"dd_{sid}_a{a}"
                lines.append(
                    f"static const uint8_t {step_lists[steps]}[] = {{"
                    + ",".join(map(str, steps))
                    + "};"
                )
            labels.append(step_lists[steps])
        while labels and labels[-1] == "0":
            labels.pop()
        actions_name = "0"
        if labels:
            if tuple(labels) not in action_tables:
                action_tables[tuple(labels)] = f"dd_{sid}_actions"
                lines.append(
                    f"static const uint8_t *const dd_{sid}_actions[{len(labels)}] = {{"
                    + ",".join(labels)
                    + "};"
                )
            actions_name = action_tables[tuple(labels)]
        entries[sid - 256] = f"{{{frames_name},{actions_name},{frame_count},{len(labels)}}}"
        stats["sprites"] += 1
    if len(records) >= 65535:
        raise ValueError("Dissolve frames exceed 16-bit indices")
    lines.append(
        f"const CtDissolveDeltaFrame ct_dissolve_frames[{len(records)}] = {{"
        + ",".join(records)
        + "};"
    )
    lines.append(
        "const CtDissolveDeltaSprite ct_dissolve_delta_sprites[CT_DISSOLVE_SPRITES] = {"
        + ",".join(entries)
        + "};"
    )
    out.write_text("\n".join(lines) + "\n", encoding="ascii")
    stats.update(stats_phase)
    return stats


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("--rom", type=Path, default=snes_rom())
    p.add_argument(
        "--manifest", type=Path, default=ROOT / "build/generated/opening-assets-manifest.json"
    )
    p.add_argument("--out", type=Path, default=ROOT / "build/generated/battle_dissolve_deltas.c")
    a = p.parse_args()
    print(json.dumps(extract(a.rom, json.loads(a.manifest.read_text()), a.out)), flush=True)
