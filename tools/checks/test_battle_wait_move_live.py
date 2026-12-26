"""Exercise Wait on the playable GBA battle with the matching SNES fixture.

The developer checkpoint is entered using buttons. Test setup then writes only
to emulated RAM: no cartridge or save is changed. Timer/movement follow the
same inputs as test_battle_wait_move_snes.py.
"""

import hashlib
import json
import struct
import toolpath  # noqa: F401
from arm_program import constants
from cartridge import GAME, GAME_SYMBOLS
from battle_trace import poke_gba
from checkpoints import load_catalog
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle

A, SELECT, START, DOWN, UP, LEFT = 1, 4, 8, 128, 64, 32


def offsets():
    return constants(
        "offsetof(WorldState,battle)",
        "offsetof(WorldState,events)",
        "offsetof(EventVm,actors)",
        "offsetof(EventVm,system)",
        "sizeof(EventActor)",
        "offsetof(EventActor,x)",
        "offsetof(EventActor,y)",
        "offsetof(CtBattle,units)",
        "sizeof(CtBattleUnit)",
        "offsetof(CtBattleUnit,actor)",
        "offsetof(CtBattleUnit,atb)",
        "offsetof(CtBattleAtb,remaining)",
        "offsetof(CtBattleAtb,phase)",
        "offsetof(CtBattleUnit,movement)",
        "offsetof(CtBattle,menu)",
        "offsetof(CtBattle,cursor)",
        "offsetof(CtBattle,selected)",
        "offsetof(CtBattle,menu_open)",
        "offsetof(CtBattleEnemyMove,base_x)",
        "offsetof(CtBattleEnemyMove,base_y)",
        "offsetof(CtBattleEnemyMove,phase)",
        "offsetof(CtBattleEnemyMove,period)",
        "offsetof(CtBattleEnemyMove,step)",
        "offsetof(CtBattleEnemyMove,divider)",
        "offsetof(CtBattleEnemyMove,cadence)",
        "offsetof(CtBattleEnemyMove,active)",
        "offsetof(CtBattleEnemyMove,angle)",
    )


def main():
    (
        bo,
        ev,
        actors,
        system,
        asz,
        ax,
        ay,
        units,
        usz,
        ua,
        atb,
        rem,
        atbphase,
        move,
        menu,
        cursor,
        selected,
        menuopen,
        bx,
        by,
        phase,
        period,
        step,
        divider,
        cadence,
        active,
        angle,
    ) = offsets()
    sym = GAME_SYMBOLS
    ui, dbg, world = (symbol(sym, n) for n in ("g_developer_debug", "g_battle_debug", "g_world"))
    ids = [c["id"] for c in load_catalog()]
    index = ids.index("blue-imps")
    with emulator_lock(wait_seconds=300), GbaOracle() as o:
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
        else:
            raise AssertionError("developer menu did not open")
        for _ in range(len(ids) + 2):
            cur = struct.unpack("<8I", o.read(ui, 32))[2]
            if cur == index:
                break
            o.tick(DOWN if cur < index else UP)
        else:
            raise AssertionError("checkpoint not found")
        o.tick(A)
        for f in range(6000):
            if struct.unpack("<2I", o.read(dbg, 8)) == (0x4C544142, 2):
                break
            o.tick(LEFT if f < 300 else 0)
        else:
            raise AssertionError("battle did not start")
        b = world + bo
        u = b + units + 3 * usz
        actor = o.read(u + ua, 1)[0]
        a = world + ev + actors + actor * asz
        m = u + move
        t = u + atb
        x = struct.unpack("<h", o.read(a + ax, 2))[0]
        y = struct.unpack("<h", o.read(a + ay, 2))[0]

        def put(addr, value):
            poke_gba(o, addr, value)

        put(world + ev + system + 0x2990, bytes([4]))
        put(b + menu, bytes([2]))
        put(b + cursor, bytes([2]))
        put(b + selected, bytes([0]))
        put(b + menuopen, bytes([1]))
        put(t + rem, bytes([100]))
        put(t + atbphase, bytes([0]))
        put(m + bx, struct.pack("<h", x))
        put(m + by, struct.pack("<h", y))
        for offset, value in (
            (phase, 0),
            (period, 2),
            (step, 1),
            (divider, 1),
            (cadence, 7),
            (active, 1),
            (angle, 0),
        ):
            put(m + offset, bytes([value]))
        seen = []
        for _ in range(15):
            o.tick(0)
            px = struct.unpack("<h", o.read(a + ax, 2))[0]
            py = struct.unpack("<h", o.read(a + ay, 2))[0]
            seen.append(
                (
                    o.read(b + menu, 1)[0],
                    o.read(m + phase, 1)[0],
                    px - x,
                    py - y,
                    o.read(t + rem, 1)[0],
                    o.read(m + cadence, 1)[0],
                )
            )
        expected = [
            (2, (f + 1) // 2 if f < 15 else 0, ((f + 1) // 2) - 1 if f < 15 else 7, 0, 100, 7)
            for f in range(1, 16)
        ]
        result = dict(
            rom_sha256=hashlib.sha256(GAME.read_bytes()).hexdigest(),
            observed=seen,
            expected=expected,
            scope="developer checkpoint and emulator RAM setup, no save writes",
        )
        (ROOT / "build/battle-wait-live-report.json").write_text(
            json.dumps(result, indent=2) + "\n"
        )
        print(json.dumps(result))
        assert seen == expected, (seen, expected)


if __name__ == "__main__":
    main()
