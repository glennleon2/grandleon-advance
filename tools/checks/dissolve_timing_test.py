"""Measure a 110-tile enemy death on the playable cartridge.

This is a measurement fixture: it uses the developer checkpoint, substitutes
sprite 403 and initiates one death in emulated RAM. No save or ROM is changed.
"""

import argparse
import hashlib
import json
import struct
import toolpath  # noqa: F401
from arm_program import constants
from cartridge import GAME_SYMBOLS
from battle_trace import poke_gba
from battle_route_test import BattleProbe, FRAME_CYCLES
from checkpoints import load_catalog
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle

A, SELECT, START, DOWN, UP, LEFT = 1, 4, 8, 128, 64, 32


def offsets():
    return constants(
        "offsetof(WorldState,battle)",
        "offsetof(CtBattle,dying)",
        "offsetof(CtBattle,death_actor)",
        "offsetof(CtBattle,death_age)",
        "offsetof(CtBattle,units)",
        "sizeof(CtBattleUnit)",
        "offsetof(CtBattleUnit,actor)",
        "offsetof(WorldState,events)",
        "offsetof(EventVm,actors)",
        "sizeof(EventActor)",
        "offsetof(EventActor,animation)",
        "offsetof(EventActor,animation_mode)",
        "offsetof(CtModeWorkspace,battle.dissolve_tiles)",
    )


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--start-age", type=int, default=10)
    parser.add_argument(
        "--invalidate-age",
        type=int,
        help="invalidate the graphics cache at this observed death age",
    )
    parser.add_argument(
        "--flush-cache",
        action="store_true",
        help="also flush actor allocations, simulating an OBJ area change",
    )
    args = parser.parse_args()
    if not 10 <= args.start_age <= 41:
        parser.error("start age must be between 10 and 41")
    bo, dying, death, age, units, usize, uactor, ev, actors, asize, anim, mode, tiles_at = offsets()
    sym = GAME_SYMBOLS
    ui, dbg, override, world = (
        symbol(sym, n)
        for n in ("g_developer_debug", "g_battle_debug", "g_battle_enemy_override", "g_world")
    )
    ids = [c["id"] for c in load_catalog()]
    index = ids.index("blue-imps")
    with emulator_lock(wait_seconds=60), GbaOracle() as o:
        for _ in range(200):
            try:
                o.state()
                break
            except RuntimeError:
                o.run(1)
        o.tick(START | SELECT)
        for _ in range(60):
            if struct.unpack("<8I", o.read(ui, 32))[1] == 1:
                break
            o.tick(0)
        for _ in range(len(ids) + 2):
            cur = struct.unpack("<8I", o.read(ui, 32))[2]
            if cur == index:
                break
            o.tick(DOWN if cur < index else UP)
        o.tick(A)
        for f in range(6000):
            poke_gba(o, override, struct.pack("<H", 403 - 256 + 1))
            if struct.unpack("<2I", o.read(dbg, 8)) == (0x4C544142, 2):
                break
            o.tick(LEFT if f < 300 else 0)
        else:
            raise AssertionError("battle did not start")
        b = world + bo
        actor = o.read(b + units + 3 * usize + uactor, 1)[0]
        a = world + ev + actors + actor * asize
        poke_gba(o, a + anim, bytes([0, 3]))
        poke_gba(o, b + dying, struct.pack("<H", 1 << 3))
        poke_gba(o, b + death, bytes([3, args.start_age]))

        def check(ok, msg):
            if not ok:
                raise AssertionError(msg)

        probe = BattleProbe(o, check)
        seen = []
        frames = []
        invalidated = False
        vram_checks = 0
        previous = None
        for _ in range(36):
            if (
                not invalidated
                and args.invalidate_age is not None
                and probe.animation[13] == args.invalidate_age
            ):
                poke_gba(o, symbol(sym, "dissolve_vram_valid"), b"\x00")
                invalidated = True
                if args.flush_cache:
                    poke_gba(o, symbol(sym, "obj_cache_count"), b"\x00" * 4)
            poke_gba(o, a + anim, bytes([0, 3]))
            probe.tick(0)
            if probe.animation[12] == 3:
                seen.append(probe.animation[13])
                tiles = o.read(symbol(sym, "g_mode_workspace") + tiles_at, 110 * 32)
                frames.append(hashlib.sha256(tiles).hexdigest())
                base = struct.unpack("<I", o.read(symbol(sym, "dissolve_base"), 4))[0]
                # The libretro callback observes the displayed frame while
                # the staging buffer can already contain the next update.
                if previous is not None:
                    old_base, old_tiles = previous
                    assert o.read(0x06010000 + old_base * 32, 110 * 32) == old_tiles, (
                        "committed OBJ tiles differ from previous dissolve staging"
                    )
                    vram_checks += 1
                previous = (base, tiles) if base < 1024 else None
        result = dict(
            sprite=403,
            tiles=110,
            ages=seen,
            tile_sha256=frames,
            vram_checks=vram_checks,
            invalidated=invalidated,
            flushed=args.flush_cache,
            maxima=probe.maxima,
            rom=o.system["rom_sha256"],
            fixture="Developer checkpoint and in-memory death injection; no save changes",
        )
        suffix = "-flush" if args.flush_cache else ""
        (
            ROOT
            / f"build/dissolve-large-timing-{args.start_age}-{args.invalidate_age}{suffix}.json"
        ).write_text(json.dumps(result, indent=2) + "\n")
        print(json.dumps(result))
        assert any(11 <= v <= 42 for v in seen), "no dissolve observed"
        assert vram_checks, "no committed dissolve tiles were checked"
        assert args.invalidate_age is None or invalidated, "cache invalidation was not exercised"
        if invalidated:
            baseline = json.loads(
                (ROOT / f"build/dissolve-large-timing-{args.start_age}-None.json").read_text()
            )
            assert (
                result["rom"] == baseline["rom"]
                and result["ages"] == baseline["ages"]
                and result["tile_sha256"] == baseline["tile_sha256"]
            ), "cache invalidation changed dissolve pixels or timing"
        assert probe.maxima["net_plus_irq_cycles"] < FRAME_CYCLES, (
            "large enemy exceeded frame budget"
        )
        assert probe.maxima["frame_delta"] <= 1, "large enemy missed a frame"


if __name__ == "__main__":
    main()
