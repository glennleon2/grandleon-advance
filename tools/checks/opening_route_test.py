"""Continue the playable-ROM replay through the original Millennial Fair.

Only ordinary GBA input is supplied. Scene/story/actor debug data is read to
release input at map boundaries and face moving NPCs; it is never changed.
The same navigation and event path passes the native ARM world regression.
"""

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS

# Marle's left pacing stop in the bell plaza (scene 439), in pixels.
MARLE_LEFT_STOP = 372


def exercise_fair(remote, capture, check, pump_until):
    """Start at south-Fair entry and continue through the Telepod events."""
    A, B, UP, DOWN, LEFT, RIGHT = 1, 2, 64, 128, 32, 16

    def read():
        state = remote.state()
        opening = remote.opening(state)
        if state[26]:
            check(False, "Fair navigation executes original events without a VM fault")
        if opening[30]:
            check(False, "Fair navigation stays inside the implemented opening maps")
        return state, opening

    def tick(keys=0, frames=1):
        state = remote.tick(keys, frames)
        if state[26]:
            check(False, "Fair input executes original events without a VM fault")
        return state

    def steps(sequence):
        for keys, frames in sequence:
            tick(keys, frames)

    def confirm(count, pause=40):
        # A is ignored while a dialogue page opens or types (mailbox word 28,
        # bit 9), as on the SNES: wait for the page before each press.
        for _ in range(count):
            for _ in range(400):
                if not remote.state()[28] & 512:
                    break
                tick(0, 1)
            tick(A, 2)
            tick(0, pause)

    def free(state):
        return not state[28] & 257

    def walk_axis(axis, target, limit=200):
        # Walk one pixel per frame and use at most four-frame batches. This
        # keeps fractional source coordinates and collision under game control.
        # Fair NPCs are solid (C0/9923): if one stops the walk, step a tile
        # down past it and carry on.
        stuck, last = 0, None
        for _ in range(limit):
            state, _ = read()
            position = state[6 + axis]
            if position == target:
                tick(0)
                return
            if not free(state):
                check(False, "ordinary path alignment has player control")
            stuck = stuck + 1 if position == last else 0
            last = position
            if stuck >= 3:
                tick(UP if axis else DOWN, 16) if axis == 0 else tick(LEFT, 16)
                stuck, last = 0, None
                continue
            key = (
                (LEFT if position > target else RIGHT)
                if axis == 0
                else (UP if position > target else DOWN)
            )
            tick(key, min(4, abs(position - target)))
        check(False, "ordinary movement reaches the next Fair path")

    def walk_to_scene(keys, destination, limit, settle=60):
        for _ in range(limit):
            state, _ = read()
            if state[25] == destination:
                tick(0, settle)
                return read()
            tick(keys, 1)
        check(False, f"walking reaches original scene {destination}")

    def actor_xy(opening, actor):
        value = opening[32 + actor]
        return value & 65535, value >> 16

    def talk_to_marle():
        # Marle paces between two source waypoints while the pendant is held.
        # Dialogue wrapping changes when the player finishes reading, so use
        # her live position to face her rather than assume a particular phase.
        for _ in range(240):
            state, opening = read()
            if opening[2] == 8 and free(state):
                return state, opening
            if not free(state):
                return pump_until(lambda s, o: o[2] == 8 and free(s), limit=4000)
            x, y = actor_xy(opening, 3)
            dx, dy = x - state[6], y - state[7]
            if abs(dy) >= 10:
                tick(DOWN if dy > 0 else UP, min(4, abs(dy) - 8))
            elif abs(dx) >= 24:
                tick(RIGHT if dx > 0 else LEFT, min(4, abs(dx) - 20))
            else:
                # A short step sets the original facing even if an NPC's
                # solid box prevents movement. Release before the A edge.
                tick(RIGHT if dx >= 0 else LEFT)
                tick(0)
                tick(A)
                tick(0, 3)
        check(False, "ordinary interaction reaches pacing Marle")

    state, opening = read()
    check(
        state[25] == 5 and opening[2] == 3,
        "Fair replay starts at the original entry before meeting Marle",
    )
    fair_to_plaza = [
        (UP | B, 40),
        (0, 2),
        (UP | B, 48),
        (LEFT | B, 16),
        (UP | B, 48),
        (RIGHT | B, 16),
        (UP | B, 48),
        (RIGHT | B, 16),
        (DOWN | B, 32),
        (UP | B, 16),
        (UP | B, 80),
    ]
    arrived = False
    for keys, frames in fair_to_plaza:
        for _ in range(frames):
            state = tick(keys)
            if state[25] == 439:
                arrived = True
                break
        if arrived:
            break
    check(arrived, "walk the original Fair stairs into the bell plaza")
    tick(0, 100)
    tick(UP | B, 60)
    tick(0, 60)
    state, opening = read()
    check(opening[2] == 3 and free(state), "bell plaza preserves the original pre-bump story")
    capture("bell-plaza")

    # Marle paces between two stops. The original route walks into her at
    # the left stop (x 370-372), where the SNES oracle finds her on arrival.
    # Wait for her there, so the bump does not hang on her walking phase;
    # she may still be on her entrance walk when the plaza is reached.
    for _ in range(1200):
        state, opening = read()
        if actor_xy(opening, 3)[0] <= MARLE_LEFT_STOP:
            break
        tick(0)
    else:
        check(False, "Marle reaches her left stop in the bell plaza")
    tick(LEFT, 20)
    tick(0, 60)
    confirm(10)
    tick(0, 30)
    confirm(4)
    tick(0, 40)
    state, opening = pump_until(lambda s, o: o[2] == 6 and free(s), limit=2400)
    check(state[25] == 439, "Marle's original collision event stays in the bell plaza")
    capture("marle-bump")

    steps([(RIGHT, 100), (0, 2), (UP, 50), (RIGHT, 50), (UP, 20), (DOWN, 20), (LEFT, 19), (UP, 1)])
    confirm(6, 30)
    state, opening = read()
    check(
        opening[2] == 6 and opening[4] & 0x20,
        "examining the original pendant executes its pickup event",
    )
    capture("pendant")

    steps(
        [
            (DOWN, 20),
            (LEFT, 46),
            (0, 2),
            (DOWN, 50),
            (LEFT, 27),
            (0, 2),
            (LEFT, 2),
            (0, 4),
            (RIGHT, 1),
        ]
    )
    state, opening = talk_to_marle()
    # Story8/control can precede the last joining flag by an event visit.
    state, opening = pump_until(
        lambda s, o: o[2] == 8 and o[5] & 0x1A == 0x1A and free(s), limit=4000
    )
    check(
        opening[8] & 0xFFFFFF == 0x800100,
        "returning the pendant and accepting Marle creates the original party",
    )
    check(opening[5] & 0x1A == 0x1A, "Marle's joining sequence sets the original story flags")
    capture("marle-joins")

    walk_axis(0, 392)
    walk_to_scene(DOWN | B, 5, 180, settle=80)
    steps([(DOWN | B, 70), (0, 2), (RIGHT, 30), (DOWN, 36), (0, 2), (LEFT, 2), (0, 4)])
    tick(A)
    state, opening = pump_until(lambda s, o: o[5] & 0x80 and free(s), limit=2400)
    check(
        state[25] == 5 and opening[2] == 8,
        "the fountain girl's original dialogue announces the show",
    )
    capture("fair-show-ready")

    tick(UP | B, 32)
    tick(LEFT | B, 16)
    walk_to_scene(UP | B, 439, 220, settle=60)
    for _ in range(200):
        state, opening = read()
        if state[7] < 64 or not free(state):
            break
        tick(UP | B)
    else:
        check(False, "ordinary movement reaches the original candy stop rectangle")
    tick(0)
    capture("candy-wait")
    state, opening = pump_until(lambda s, o: not o[5] & 8 and free(s), limit=2400)
    check(
        state[25] == 439 and opening[2] == 8 and opening[5] == 0x92,
        "waiting for Marle finishes the original candy event without dragging her",
    )
    capture("candy-finished")

    walk_axis(0, 392)
    walk_to_scene(UP | B, 8, 180, settle=1)
    for _ in range(150):
        state, opening = read()
        if state[28] & 256:
            break
        tick(0, 4)
    else:
        check(False, "Taban's original introduction opens its first dialogue")
    check(
        state[25] == 8 and opening[2] == 8 and opening[13] == 0x4F,
        "the original Telepod introduction is reached through its real stairs",
    )
    check(opening[8] & 0xFFFFFF == 0x800100, "Marle remains in the party at the Telepod show")
    capture("telepod-introduction")
    return exercise_telepod(remote, capture, check, pump_until)


def exercise_telepod(remote, capture, check, pump_until):
    """Use ordinary controls through the demo, disappearance and pendant.

    Source checkpoints come from telepod_oracle_route.json and the original
    canyon captures. The mandatory battle is the current port boundary.
    """
    A, UP, DOWN, LEFT, RIGHT = 1, 64, 128, 32, 16

    def free(state):
        return not state[28] & 257

    def read():
        state = remote.state()
        opening = remote.opening(state)
        if state[26]:
            check(False, "Telepod events execute without a VM fault")
        return state, opening

    def tick(keys=0, frames=1):
        state = remote.tick(keys, frames)
        if state[26]:
            check(False, "Telepod input executes original events without a VM fault")
        return state

    def walk_axis(axis, target, limit=200):
        # Solid NPCs (C0/9923) can stand in the way: step a tile aside
        # (down first, then up) and carry on.
        stuck, last, detours = 0, None, 0
        for _ in range(limit):
            state, opening = read()
            position = state[6 + axis]
            if position == target:
                tick(0)
                return
            if not free(state):
                check(
                    False,
                    f"Telepod path retains control before {target}: {state[6:8]}, story={opening[2]}",
                )
            stuck = stuck + 1 if position == last else 0
            last = position
            if stuck >= 3:
                side = (DOWN, UP)[detours & 1] if axis == 0 else (RIGHT, LEFT)[detours & 1]
                tick(side, 16 * (1 + detours))
                stuck, last, detours = 0, None, detours + 1
                continue
            key = (
                (LEFT if position > target else RIGHT)
                if axis == 0
                else (UP if position > target else DOWN)
            )
            tick(key, min(4, abs(position - target)))
        check(False, f"ordinary Telepod movement reaches {target}: {read()[0][6:8]}")

    # Taban briefly returns control between his delayed introduction pages.
    # Stay still until his whole opening speech has finished; walking during
    # that gap would run into the next dialogue after only a few steps.
    for _ in range(12):
        state, opening = pump_until(lambda s, o: o[2] == 8 and free(s), limit=2400)
        tick(0, 96)
        state, opening = read()
        if free(state):
            break
    else:
        check(False, "Taban's complete introduction releases control")
    check(state[25] == 8, "Taban's introduction releases control in the Telepod exhibit")
    walk_axis(0, 64)
    walk_axis(1, 117)
    tick(0, 2)
    tick(A, 2)
    tick(0, 80)
    state, opening = read()
    check(
        opening[2] == 10 and bool(state[28] & 256),
        "walking to Lucca opens her original demonstration invitation",
    )
    capture("telepod-lucca")
    state, opening = pump_until(
        lambda s, o: bool(o[6] & 1) and o[8] & 0xFFFF == 0x8000 and free(s), limit=4000
    )
    check(
        opening[2] == 10 and opening[8] & 0xFFFFFF == 0x808000,
        "Marle waits beside the demonstration while Crono controls the lead",
    )
    capture("telepod-demo-ready")

    walk_axis(0, 72)
    for _ in range(180):
        state, opening = read()
        if not free(state):
            break
        tick(UP)
    else:
        check(False, "walking onto the left Telepod starts the original touch event")
    tick(0, 100)
    capture("telepod-demo-start")
    state, opening = pump_until(lambda s, o: bool(o[6] & 2) and free(s), limit=5000)
    check(
        opening[2] == 10 and opening[6] == 3,
        "Crono's original Telepod demonstration finishes and marks the right flags",
    )
    check(state[6:8] == (184, 96), "Crono arrives at the right Telepod and regains control")
    capture("telepod-demo-finished")

    tick(DOWN, 80)
    walk_axis(0, 120)
    walk_axis(1, 177)
    tick(0, 2)
    tick(A, 2)
    tick(0, 120)
    state, opening = read()
    check(bool(state[28] & 256), "ordinary conversation starts Marle's Telepod attempt")
    capture("telepod-marle-speech")
    portal_seen = False

    def portal_checkpoint(state, opening):
        nonlocal portal_seen
        if portal_seen or state[25] != 8:
            return
        radius = remote.read(opening[31] + 0x13C, 1)[0]
        display = int.from_bytes(remote.read(0x04000000, 2), "little")
        if radius >= 24 and display & 0x2000:
            dma = int.from_bytes(remote.read(0x040000B8, 4), "little")
            check(
                dma & 0xF7E00000 == 0xA2400000,
                "the portal uses repeating HBlank DMA0 for its circular hardware window",
            )
            portal_seen = True
            capture("telepod-portal")

    state, opening = pump_until(
        lambda s, o: o[2] == 12 and free(s), limit=10000, observe=portal_checkpoint
    )
    check(portal_seen, "Marle's disappearance renders the original opening portal")
    check(
        opening[6] == 2 and opening[8] & 0xFFFFFF == 0x808000,
        "Marle's disappearance advances the original story and leaves Crono alone",
    )
    capture("telepod-marle-gone")

    walk_axis(0, 64)
    for _ in range(180):
        state, opening = read()
        if not free(state):
            break
        tick(UP)
    else:
        check(False, "walking to the dropped pendant triggers the original event")
    tick(0, 120)
    capture("telepod-pendant")
    return exercise_canyon(remote, capture, check, pump_until)


def exercise_canyon(remote, capture, check, pump_until):
    """Follow the original standalone tunnel, landing and mandatory encounter."""
    import struct
    from emulator_test import symbol

    gate_address = symbol(GAME_SYMBOLS, "g_gate_debug")

    def gate():
        return struct.unpack("<8I", remote.read(gate_address, 32))

    state, opening = pump_until(lambda s, o: bool(gate()[0]), limit=8000)
    check(
        state[25] == 8 and not opening[30] and opening[2] == 12,
        "the pendant starts the standalone original time tunnel before destination reentry",
    )
    capture("time-tunnel-start")
    for counter, label in (
        (24, "time-tunnel-opening"),
        (408, "time-tunnel-full"),
        (680, "time-tunnel-closing"),
    ):
        target = 113 + counter
        current = gate()
        check(
            bool(current[0]) and current[2] <= target,
            "native tunnel reaches its source checkpoints in order",
        )
        if current[2] < target:
            remote.tick(0, target - current[2])
        current = gate()
        state = remote.state()
        opening = remote.opening(state)
        check(
            current[0] and current[3] == counter, "native tunnel retains the original stage counter"
        )
        check(
            opening[2] == 12 and opening[3] == 1 and opening[5] == 0x92,
            "tunnel scratch calculations preserve persistent story flags",
        )
        display = int.from_bytes(remote.read(0x04000000, 2), "little")
        dma = int.from_bytes(remote.read(0x040000B8, 4), "little")
        check(
            display & 7 == 2 and dma & 0xF7E00000 == 0xA6600000,
            "time tunnel uses native affine backgrounds and repeating raster DMA0",
        )
        # libretro finishes visible scanlines before the following VBlank.
        # Its raw world state has prepared the next update already; display
        # one neutral frame so the PNG contains the counter checked above.
        if hasattr(remote, "screenshot"):
            remote.tick(0)
        capture(label)
    state, opening = pump_until(
        lambda s, o: s[25] == 113 and not s[28] & 257 and s[6:8] == (136, 176), limit=2000
    )
    remote.tick(0, 32)
    state = remote.state()
    opening = remote.opening(state)
    check(
        state[25] == 113 and opening[2] == 12 and not state[28] & 257,
        "the original Truce Canyon arrival cutscene releases control",
    )
    check(state[6:8] == (136, 176), "Crono lands at the original upper canyon position")
    check(
        opening[8] & 0xFFFFFF == 0x808000,
        "Crono arrives in600AD without changing the original party",
    )
    capture("canyon-arrival")
    vm = opening[31]
    for _ in range(300):
        state = remote.tick(32, 4)
        if state[26]:
            check(False, "canyon movement executes original events without a VM fault")
        if state[28] & 1:
            break
    else:
        check(False, "walking west starts the original Blue Imp ambush")
    state, opening = pump_until(lambda s, o: bool(remote.read(o[31] + 0x117, 1)[0] & 1), limit=4000)
    check(
        remote.read(vm + 0x2989, 1) == b"\x88" and remote.read(vm + 0x2A1F, 1) == b"\x10",
        "the mandatory Blue Imp encounter preserves its original battle flags",
    )
    check(
        not remote.read(vm + 0x4000 + 0x146, 1)[0] & 1 and opening[7] == 400,
        "the real battle starts before any victory flag or reward is granted",
    )
    from battle_route_test import exercise_battle

    return exercise_battle(remote, capture, check)
