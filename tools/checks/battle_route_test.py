"""Controller-only combat replay and per-update mGBA performance inspection.

Imported by the opening route at the original D8 request. Importing this module
never launches an emulator or builds a cartridge. Native debug/state memory is
read-only; combat, rewards and exits must result from ordinary buttons.
"""

from __future__ import annotations

import json
from pathlib import Path
import hashlib
from math import ceil
import struct

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from emulator_test import ROOT, symbol

A, B, START, UP, DOWN, LEFT, RIGHT, R, L = 1, 2, 8, 64, 128, 32, 16, 256, 512
OFF, INTRO, RUNNING, VICTORY, DEFEAT, UNSUPPORTED = range(6)
# Keep explicit values: the native phase enum includes BATTLE_UNSUPPORTED=5.
COMMAND, TARGET, ITEMS, TECHS = range(4)
FRAME_CYCLES = 280896


def committed_costs(oracle, addresses, previous):
    """Read every new display commit, including wrapped serial and ring indices."""
    current = int.from_bytes(oracle.read(addresses["g_present_debug"], 4), "little")
    pending = (current - previous) & 0xFFFFFFFF
    if pending > 32:
        raise AssertionError("Display history no longer covers every measured commit")
    history = struct.unpack("<32I", oracle.read(addresses["g_present_history"], 128))
    costs = []
    for offset in range(pending):
        commit = (previous + offset + 1) & 0xFFFFFFFF
        vector = struct.unpack(
            "<5I", oracle.read(addresses["g_frame_costs"] + (commit & 31) * 20, 20)
        )
        costs.append(
            dict(
                serial=commit,
                gap=history[commit & 31],
                net=vector[0],
                logic=vector[1],
                render=vector[2],
                irq=vector[3],
                context=vector[4],
            )
        )
    return current, costs


class BattleProbe:
    """Read bounded debug vectors; retain state changes and cycle maxima."""

    def __init__(self, remote, check, *, symbols=None):
        symbols = Path(symbols) if symbols else GAME_SYMBOLS
        self.remote, self.check = remote, check
        self.identity = getattr(remote, "system", None) or dict(
            rom_sha256=hashlib.sha256(symbols.with_suffix(".gba").read_bytes()).hexdigest(),
            emulator="mGBA 0.10.5 Qt / GDB",
        )
        self.addresses = {
            name: symbol(symbols, name)
            for name in (
                "g_battle_debug",
                "g_boot_debug",
                "g_render_profile",
                "g_audio_debug",
                "g_battle_anim_debug",
            )
        }
        try:
            self.vblank_address = symbol(symbols, "vblank_count")
        except ValueError:
            self.vblank_address = None
        try:
            self.present_address = symbol(symbols, "g_present_debug")
            self.present_history = symbol(symbols, "g_present_history")
            self.last_present = int.from_bytes(remote.read(self.present_address, 4), "little")
        except ValueError:
            self.present_address = None
        try:
            self.frame_cost_address = (
                symbol(symbols, "g_frame_costs") if self.present_address else None
            )
        except ValueError:
            self.frame_cost_address = None
        self.frame_cost = []
        self.frame_cost_commits = []
        self.net_cost_samples = 0
        self.cost_source = (
            "native g_frame_costs commit ring: net main work plus last measured VBlank IRQ"
            if self.frame_cost_address
            else "legacy elapsed main-loop clock plus last audio callback"
        )
        self.records = []
        self.last_key = None
        self.last_record_frame = -120
        self.samples = self.battle_samples = 0
        self.setup = {}
        self.maxima = dict(
            tick_cycles=0,
            render_cycles=0,
            frame_cycles=0,
            audio_cycles=0,
            frame_plus_audio_cycles=0,
            net_work_cycles=0,
            irq_cycles=0,
            net_plus_irq_cycles=0,
            frame_delta=0,
            raw_vblank_delta=0,
        )
        self.max_render = [0] * 8
        self.max_audio = [0] * 24
        self.max_boot = [0] * 16
        self.battle = [0] * 32
        self.boot = [0] * 16
        self.render = [0] * 8
        self.audio = [0] * 24
        self.animation = [0] * 16
        self.state = remote.state()
        self.opening = remote.opening(self.state)
        self.start_frame = self.state[2]
        self.last_snapshot = self.state[11]
        self.last_vblank = self.vblank()
        self.max_delta_source = (
            "mGBA PPU frame counter"
            if hasattr(remote, "frame")
            else "native VBlank IRQ counter"
            if self.vblank_address
            else "unavailable"
        )
        if self.present_address:
            self.max_delta_source = "native display-commit history before audio mixing"
        self.sample(self.state, label="battle-request")

    def vblank(self):
        if hasattr(self.remote, "frame"):
            return self.remote.frame
        if self.vblank_address is not None:
            return int.from_bytes(self.remote.read(self.vblank_address, 4), "little")
        return None

    def words(self, name, count):
        return list(
            struct.unpack("<%dI" % count, self.remote.read(self.addresses[name], count * 4))
        )

    def sample(self, state=None, label=None):
        state = state or self.remote.state()
        self.state, self.opening = state, self.remote.opening(state)
        self.battle = self.words("g_battle_debug", 32)
        self.animation = self.words("g_battle_anim_debug", 16)
        self.boot = self.words("g_boot_debug", 16)
        self.render = self.words("g_render_profile", 8)
        self.audio = self.words("g_audio_debug", 24)
        b = self.battle
        if state[26]:
            self.check(False, "combat route has no original event VM fault")
        if b[0] == 0x4C544142 and b[1] == UNSUPPORTED:
            self.check(False, "native combat supports this original action: op=%02X" % b[14])
        if b[0] == 0x4C544142 and b[1] == DEFEAT:
            self.check(False, "ordinary combat controls keep Crono alive")
        now = self.vblank()
        snapshots = (state[11] - self.last_snapshot) & 0xFFFFFFFF
        frame_delta = None
        self.frame_cost = []
        self.frame_cost_commits = []
        if now is not None and self.last_vblank is not None and snapshots:
            delta = (now - self.last_vblank) & 0xFFFFFFFF
            frame_delta = ceil(delta / snapshots)
            self.maxima["raw_vblank_delta"] = max(self.maxima["raw_vblank_delta"], delta)
        if self.present_address:
            # Main snapshots are written after the audio IRQ returns. A
            # variable mixer cost can move one across the frontend's frame
            # callback even when both displays committed on time.
            if self.frame_cost_address:
                addresses = dict(
                    g_present_debug=self.present_address,
                    g_present_history=self.present_history,
                    g_frame_costs=self.frame_cost_address,
                )
                serial, costs = committed_costs(self.remote, addresses, self.last_present)
                frame_delta = max((cost["gap"] for cost in costs), default=None)
                for cost in costs:
                    vector = [cost[name] for name in ("net", "logic", "render", "irq", "context")]
                    self.frame_cost_commits.append(dict(serial=cost["serial"], vector=vector))
                if costs:
                    self.frame_cost = self.frame_cost_commits[-1]["vector"][:]
            else:
                serial = int.from_bytes(self.remote.read(self.present_address, 4), "little")
                commits = (serial - self.last_present) & 0xFFFFFFFF
                if commits:
                    self.check(
                        commits <= 32, "presentation history covers every sampled combat commit"
                    )
                    history = struct.unpack("<32I", self.remote.read(self.present_history, 128))
                    frame_delta = max(
                        history[(self.last_present + i + 1) & 31] for i in range(commits)
                    )
                else:
                    frame_delta = None
            self.last_present = serial
        self.last_snapshot, self.last_vblank = state[11], now
        self.samples += 1
        new_cost_peak = False
        if b[0] == 0x4C544142 and INTRO <= b[1] <= VICTORY:
            self.battle_samples += 1
            values = dict(
                tick_cycles=self.boot[10],
                render_cycles=self.render[1],
                frame_cycles=state[17],
                audio_cycles=self.audio[4],
                frame_plus_audio_cycles=state[17] + self.audio[4],
                frame_delta=frame_delta or 0,
            )
            if self.frame_cost_commits:
                self.net_cost_samples += len(self.frame_cost_commits)
                values.update(
                    net_work_cycles=max(c["vector"][0] for c in self.frame_cost_commits),
                    irq_cycles=max(c["vector"][3] for c in self.frame_cost_commits),
                    net_plus_irq_cycles=max(
                        c["vector"][0] + c["vector"][3] for c in self.frame_cost_commits
                    ),
                )
                new_cost_peak = values["net_plus_irq_cycles"] > self.maxima["net_plus_irq_cycles"]
            # The update that sets the encounter up loads it, before anything moves.
            peaks = self.setup if b[2] <= 1 else self.maxima
            for key, value in values.items():
                peaks[key] = max(peaks.get(key, 0), value)
            self.max_render = list(map(max, self.max_render, self.render))
            self.max_audio = list(map(max, self.max_audio, self.audio))
            self.max_boot = list(map(max, self.max_boot, self.boot))
        anim = self.animation
        key = (
            b[1],
            b[3],
            b[4],
            b[5],
            b[6],
            b[8],
            b[27],
            b[31],
            *(value & 65535 for value in b[16:27]),
            anim[1],
            anim[2],
            anim[6],
            anim[8],
            anim[11],
            anim[12],
            anim[14],
            anim[15],
        )
        if (
            label
            or new_cost_peak
            or key != self.last_key
            or state[2] - self.last_record_frame >= 120
            or (frame_delta and frame_delta > 1)
        ):
            self.records.append(
                dict(
                    label=label,
                    game_frame=state[2],
                    snapshot=state[11],
                    vblank=now,
                    frame_delta=frame_delta,
                    scene=state[25],
                    position=list(state[6:8]),
                    frame_cycles=state[17],
                    battle=b[:],
                    boot=self.boot[:],
                    render_profile=self.render[:],
                    audio=self.audio[:],
                    frame_cost_vector=self.frame_cost[:],
                    frame_cost_commits=self.frame_cost_commits[:],
                    net_work_cycles=max(
                        (c["vector"][0] for c in self.frame_cost_commits), default=None
                    ),
                    irq_cycles=max((c["vector"][3] for c in self.frame_cost_commits), default=None),
                    net_plus_irq_cycles=max(
                        (c["vector"][0] + c["vector"][3] for c in self.frame_cost_commits),
                        default=None,
                    ),
                    animation=self.animation[:],
                )
            )
            self.last_key, self.last_record_frame = key, state[2]
        return state, self.opening

    def tick(self, keys=0, frames=1):
        """Observe each completed update without adding neutral held-key gaps.

        GbaOracle.tick deliberately flushes each nonzero call with a neutral
        update. Its ordinary run API is used here so a 130-frame L+R hold stays
        held. The GDB Remote tick API already preserves consecutive key levels.
        """
        for _ in range(frames):
            if hasattr(self.remote, "run"):
                before = self.remote.state()[11]
                for _ in range(32):
                    self.remote.run(1, keys)
                    state = self.remote.state()
                    if state[11] != before:
                        break
                else:
                    self.check(False, "combat completes a native snapshot within 32 PPU frames")
            else:
                state = self.remote.tick(keys, 1)
            self.sample(state)
        return self.state, self.opening

    def edge(self, keys):
        self.tick(keys)
        return self.tick(0)

    def wait(self, predicate, limit, label):
        for _ in range(limit):
            if predicate(self.battle):
                return self.state, self.opening
            self.tick(0)
        self.check(False, label)

    def save(self, status, error=None):
        identity = self.identity
        vm = self.opening[31]
        native_vm = dict(
            gold=int.from_bytes(self.remote.read(vm + 0x2C53, 3), "little"),
            battle_flags=self.remote.read(vm + 0x2989, 1)[0],
            battle_flags2=self.remote.read(vm + 0x2A1F, 1)[0],
            reward_suppression=self.remote.read(vm + 0x2880, 1)[0],
            request_ack=list(self.remote.read(vm + 0x117, 2)),
            canyon_victory_flag=self.remote.read(vm + 0x4000 + 0x146, 1)[0],
            outcome=self.remote.read(vm + 0x4000 + 0x1EC, 1)[0],
        )
        report = dict(
            status=status,
            error=error,
            input="ordinary physical controller buttons; all game memory read-only",
            rom_sha256=identity.get("rom_sha256"),
            core_sha256=identity.get("core_sha256"),
            source="native ARM debug vectors in mGBA",
            scope="first Blue Imp encounter, controls, victory and field handoff",
            start_game_frame=self.start_frame,
            end_game_frame=self.state[2],
            samples=self.samples,
            battle_samples=self.battle_samples,
            frame_budget_cycles=FRAME_CYCLES,
            frame_delta_source=self.max_delta_source,
            cost_source=self.cost_source,
            net_cost_samples=self.net_cost_samples,
            frame_cost_vector_fields=[
                "net main work",
                "logic",
                "render",
                "last VBlank IRQ",
                "scene/UI context",
            ],
            maxima=self.maxima,
            max_boot=self.max_boot,
            max_render_profile=self.max_render,
            max_audio=self.max_audio,
            ewram_bytes=self.state[12],
            iwram_code_bytes=self.state[23],
            final_native_vm=native_vm,
            final_opening_gold=self.opening[7],
            records=self.records,
            limits=[
                "Cycle maxima are native measurements from this exercised encounter.",
                "Legacy frame_plus_audio_cycles may overcount: frame_cycles already includes any intervening audio IRQ.",
                "net_plus_irq_cycles adds IRQ-excluded main work to the last measured complete VBlank IRQ; it is not a hardware bus trace.",
                "No performance claim is made for unimplemented enemies, techs or later scenes.",
            ],
        )
        output = ROOT / "build/battle-profile.json"
        output.parent.mkdir(parents=True, exist_ok=True)
        encoded = json.dumps(report, indent=2) + "\n"
        output.write_text(encoded)
        suffix = "video" if hasattr(self.remote, "frame") else "qt"
        (ROOT / ("build/battle-profile-" + suffix + ".json")).write_text(encoded)


def exercise_battle(remote, capture, check):
    """Start at pending scene113 encounter; win and physically exit to112."""
    probe = BattleProbe(remote, check)
    completed = False
    error = None
    try:
        probe.wait(
            lambda b: b[0] == 0x4C544142 and b[1] == RUNNING,
            400,
            "original D8 request enters the native combat host",
        )
        check(
            probe.battle[10] & 0x7F8 == 0x38,
            "the original canyon encounter contains exactly three Blue Imps",
        )
        initial_gold = probe.opening[7]
        vm = probe.opening[31]
        check(
            remote.read(vm + 0x2989, 1) == b"\x88",
            "the original mandatory encounter retains its no-escape flag",
        )
        check(
            not remote.read(vm + 0x4000 + 0x146, 1)[0] & 1,
            "the canyon victory flag stays clear before a real battle outcome",
        )
        probe.sample(label="blue-imp-battle")
        capture("blue-imp-battle")

        probe.edge(START)
        check(probe.battle[27] == 1, "Start pauses native combat")
        paused_units = probe.battle[16:27]
        paused_attacks = probe.battle[3:5]
        audio_frames = probe.audio[11]
        probe.tick(0, 20)
        check(
            probe.battle[27] == 1
            and probe.battle[16:27] == paused_units
            and probe.battle[3:5] == paused_attacks,
            "twenty paused frames preserve every HP/ATB gauge and action count",
        )
        check(probe.audio[11] > audio_frames, "music mixing continues while combat is paused")
        probe.edge(START)
        check(probe.battle[27] == 0, "Start resumes native combat")
        probe.wait(
            lambda b: b[5] < 3 and not b[8], 1200, "Crono receives a real ready ATB command window"
        )

        # Key items (including the picked-up Pendant D6) stay in inventory.
        # The source item table's battle-usable bit, rather than a broad item
        # ID interval, controls whether the combat Item list should be empty.
        inventory = remote.read(vm + 0x2400, 512)
        bank = symbol(GAME_SYMBOLS, "ct_battle_bank_cc")
        item_table = remote.read(bank + 0x0ABC, 54 * 3)
        usable = any(
            qty and 0xBC <= item < 0xF2 and item_table[(item - 0xBC) * 3] & 0x80
            for item, qty in zip(inventory[:256], inventory[256:])
        )
        check(not usable, "the opening route has no battle-usable consumables")
        # A opens the ready member's in-panel menu. Item, below Attack, is
        # greyed while the bag holds nothing to use, so Down stays on Attack.
        probe.edge(A)
        probe.edge(DOWN)
        check(
            probe.battle[6] == COMMAND and probe.battle[31] & 255 == 0,
            "the cursor does not reach Item with an empty bag",
        )
        probe.edge(A)
        check(
            probe.battle[6] == TARGET and 3 <= probe.battle[7] < 11,
            "Attack selects an original living enemy target",
        )
        probe.edge(B)
        check(probe.battle[6] == COMMAND, "B cancels Attack targeting without consuming a turn")

        probe.tick(L | R, 130)
        check(
            probe.battle[1] == RUNNING and remote.read(vm + 0x117, 1)[0] & 1,
            "holding L+R cannot escape the original mandatory battle",
        )
        check(
            (probe.battle[31] >> 16) & 255 == 2,
            "the rejected escape displays the native cannot-run message",
        )
        probe.tick(0)

        hit_seen = False
        for frame in range(12000):
            if probe.battle[1] == VICTORY:
                break
            # Separate A edges select Attack and confirm its original target.
            # Never mash during victory: retain the results for inspection.
            probe.tick(A if frame % 8 == 0 else 0)
            if (
                not hit_seen
                and probe.battle[3]
                and any((probe.battle[16 + i] & 65535) < 13 for i in range(3, 6))
            ):
                hit_seen = True
                # The libretro callback has the just-finished visible frame;
                # let one ordinary neutral frame show the committed HP change.
                probe.tick(0)
                probe.sample(label="blue-imp-hit")
                capture("blue-imp-hit")
        else:
            check(False, "ordinary Attack/confirm controls win the first Blue Imp fight")
        # The battle vector is published before the main debug snapshot. At a
        # libretro VBlank boundary victory can therefore be prepared while the
        # opening vector still describes the preceding 400G frame. Show the
        # committed native outcome before comparing the two debug producers.
        probe.tick(0)
        probe.sample(label="blue-imp-reward-commit")
        check(hit_seen, "an ordinary confirmed attack changes original enemy HP")
        check(
            probe.battle[3] > 0 and probe.battle[4] > 0,
            "Crono and the original enemy AI both execute real combat actions",
        )
        check(
            probe.battle[11:14] == [6, 36, 3],
            "three defeated Blue Imps grant their original XP/gold/TP records exactly once",
        )
        check(
            probe.opening[7] == initial_gold + 36,
            "the gold total increases only after all three enemies are defeated",
        )
        check(
            all(probe.battle[16 + i] & 65535 == 0 for i in range(3, 6)),
            "victory follows three real zero-HP enemy outcomes",
        )
        probe.tick(0, 60)
        probe.sample(label="blue-imp-victory")
        capture("blue-imp-victory")
        check(
            probe.animation[9] > 0 and probe.animation[10] > 0,
            "native choreography reaches real strike and completion events",
        )

        probe.edge(A)
        for _ in range(1200):
            state, opening = probe.state, probe.opening
            if (
                remote.read(opening[31] + 0x4000 + 0x146, 1)[0] & 1
                and not state[28] & 257
                and not remote.read(opening[31] + 0x117, 1)[0] & 1
            ):
                break
            probe.tick(0)
        else:
            check(False, "victory acknowledges D8 and the original event restores field control")
        check(
            probe.state[25] == 113 and probe.opening[2] == 12,
            "the source victory script resumes in Truce Canyon with story12",
        )
        probe.sample(label="canyon-battle-finished")
        if probe.frame_cost_address:
            check(
                probe.net_cost_samples > 0,
                "native commit ring supplies combat main-work/IRQ measurements",
            )
            check(
                probe.setup.get("net_plus_irq_cycles", 0) < 2 * FRAME_CYCLES,
                "setting the encounter up repeats one picture at most",
            )
            check(
                probe.maxima["net_plus_irq_cycles"] < FRAME_CYCLES,
                "IRQ-excluded combat work plus the complete VBlank IRQ stays inside one GBA frame",
            )
        else:
            check(
                probe.maxima["frame_plus_audio_cycles"] < FRAME_CYCLES,
                "legacy elapsed combat/audio bound stays inside one GBA frame",
            )
        if probe.max_delta_source != "unavailable":
            check(
                probe.maxima["frame_delta"] <= 1,
                "every observed combat update finishes within one VBlank interval",
            )

        # The source encounter stages Crono at (128,143), aligned to the west
        # exit (x0..15,y112..175). Navigate live coordinates if his final feet
        # differ, without changing positions or triggering a direct scene load.
        for _ in range(500):
            if probe.state[25] == 112:
                break
            if probe.state[25] != 113:
                check(False, "the physical canyon exit follows its original destination")
            x, y = probe.state[6:8]
            keys = UP if y > 160 else DOWN if y < 128 else LEFT
            probe.tick(keys)
        else:
            check(False, "ordinary westward movement reaches original lower canyon scene112")
        probe.tick(0, 30)
        check(
            probe.state[25] == 112 and probe.opening[2] == 12,
            "the original west exit reaches scene112 after a real victory",
        )
        completed = True
        return probe.state, probe.opening
    except BaseException as caught:
        error = str(caught)
        raise
    finally:
        probe.save("passed" if completed else "failed", error)
