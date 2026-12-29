"""Run the actual ARM ROM in mGBA and inspect RAM through GDB remote protocol.

This does not simulate the game in Python. Only the mailbox input override is
written; all state updates, rendering and tests execute on the emulated ARM7.
"""

from __future__ import annotations
import argparse
import hashlib
import json
import os
from pathlib import Path
import socket
import struct
import subprocess
import time
import zlib
import toolpath  # noqa: F401
import host
from cartridge import TITLE, build_lock

ROOT = Path(__file__).resolve().parents[2]
MAILBOX = 0x02000000
_symbol_snapshots = {}


class Remote:
    def __init__(self, sock):
        self.sock = sock
        self.sock.settimeout(60)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)

    def byte(self):
        value = self.sock.recv(1)
        if not value:
            raise ConnectionError("mGBA closed the debugger connection")
        return value

    def packet(self):
        while self.byte() != b"$":
            pass
        payload = bytearray()
        while True:
            char = self.byte()
            if char == b"#":
                break
            payload += char
        checksum = self.byte() + self.byte()
        if int(checksum, 16) != sum(payload) & 255:
            self.sock.sendall(b"-")
            raise ValueError("Debugger packet checksum mismatch")
        self.sock.sendall(b"+")
        return bytes(payload)

    def command(self, payload):
        if isinstance(payload, str):
            payload = payload.encode("ascii")
        self.sock.sendall(b"$" + payload + b"#" + f"{sum(payload) & 255:02x}".encode())
        try:
            response = self.packet()
        except TimeoutError:
            if payload == b"c":
                self.sock.sendall(b"\x03")
                stop = self.packet()
                registers = self.command("g")
                words = [
                    int.from_bytes(bytes.fromhex(registers[i : i + 8].decode()), "little")
                    for i in range(0, min(128, len(registers)), 8)
                ]
                raise TimeoutError(
                    f"ARM did not reach breakpoint; stop={stop!r} r0-r15={list(map(hex, words))}; mailbox={self.read(MAILBOX, 96).hex()}"
                ) from None
            raise
        while response.startswith(b"O") and response != b"OK":
            response = self.packet()
        if response.startswith(b"E"):
            raise RuntimeError(f"GDB command {payload[:60]!r}: {response!r}")
        return response

    def read(self, address, count):
        data = bytearray()
        while count:
            chunk = min(count, 512)
            result = bytes.fromhex(self.command(f"m{address:x},{chunk:x}").decode())
            if len(result) != chunk:
                raise ValueError("Truncated debugger memory read")
            data += result
            address += chunk
            count -= chunk
        return bytes(data)

    def write32(self, address, value):
        result = self.command(f"M{address:x},4:" + struct.pack("<I", value).hex())
        if result != b"OK":
            raise RuntimeError(f"Memory write failed: {result!r}")

    def state(self):
        words = struct.unpack("<32I", self.read(MAILBOX, 128))
        if words[0] != 0x43544144 or words[1] != 1:
            raise AssertionError("Missing or incompatible game debug mailbox")
        return words

    def tick(self, keys=0, frames=1):
        self.write32(MAILBOX + 12, 1)
        self.write32(MAILBOX + 16, keys)
        self.write32(MAILBOX + 96, frames)
        stopped = self.command("c")
        if not stopped.startswith((b"S", b"T")):
            raise RuntimeError(f"Game did not reach frame breakpoint: {stopped!r}")
        return self.state()

    def opening(self, state=None):
        return struct.unpack("<64I", self.read((state or self.state())[27], 256))

    def pulse(self, keys, frames):
        self.write32(MAILBOX + 12, 2)
        self.write32(MAILBOX + 16, keys)
        self.write32(MAILBOX + 96, frames)
        self.command("c")
        return self.state()


def symbol(path, name):
    source = _symbol_snapshots.get(path)
    if source is None:
        source = path.read_text()
    for line in source.splitlines():
        words = line.split()
        if len(words) == 3 and words[2] == name:
            return int(words[0], 16)
    raise ValueError(f"Missing ELF symbol {name}")


def png(path, width, height, rgb):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    scanlines = b"".join(b"\0" + rgb[y * width * 3 : (y + 1) * width * 3] for y in range(height))
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(scanlines))
        + chunk(b"IEND", b"")
    )


OBJ_SIZES = (
    ((8, 8), (16, 16), (32, 32), (64, 64)),
    ((16, 8), (32, 8), (32, 16), (64, 32)),
    ((8, 16), (8, 32), (16, 32), (32, 64)),
)


def compose_tiles(display, video, vram, palette, oam, window=None):
    """GBA text-mode BGs, OBJs and alpha blending, as mGBA composes them.

    Only the features the cartridge uses: 4bpp 256x256 BGs, 1D 4bpp regular
    OBJs and BLDCNT alpha mode. Scroll and blend registers are write-only in
    hardware; the cartridge's applied shadow (g_video) supplies them.
    """
    bgcnt = video[1:5]
    scroll = [(video[5 + i * 2], video[6 + i * 2]) for i in range(4)]
    bldcnt, bldalpha = video[13], video[14]

    def pal(i):
        return palette[i]

    layers = []  # (priority, bg, pixels or None)
    for bg in range(4):
        if not display & (0x100 << bg):
            continue
        cnt = bgcnt[bg]
        char = ((cnt >> 2) & 3) * 0x4000
        screen = ((cnt >> 8) & 31) * 0x800
        hofs, vofs = scroll[bg]
        rows = []
        for y in range(160):
            sy = (y + vofs) & 255
            row = []
            for x in range(240):
                sx = (x + hofs) & 255
                e = vram[screen // 2 + (sy >> 3) * 32 + (sx >> 3)]
                tx, ty = sx & 7, sy & 7
                if e & 1024:
                    tx = 7 - tx
                if e & 2048:
                    ty = 7 - ty
                byte = vram8(vram, char + (e & 1023) * 32 + ty * 4 + tx // 2)
                v = (byte >> (4 * (tx & 1))) & 15
                row.append(pal((e >> 12) * 16 + v) if v else None)
            rows.append(row)
        layers.append((cnt & 3, bg, rows))
    obj = [[None] * 240 for _ in range(160)]  # (color, priority)
    if display & 0x1000:
        for i in range(128):
            a0, a1, a2 = oam[i * 4 : i * 4 + 3]
            if a0 & 0x0300 == 0x0200:
                continue
            w, h = OBJ_SIZES[a0 >> 14][a1 >> 14]
            y0, x0 = a0 & 255, a1 & 511
            if y0 >= 160:
                y0 -= 256
            if x0 >= 240:
                x0 -= 512
            prio, palette_row, tile = (a2 >> 10) & 3, (a2 >> 12) * 16, a2 & 1023
            for y in range(max(0, y0), min(160, y0 + h)):
                for x in range(max(0, x0), min(240, x0 + w)):
                    px, py = x - x0, y - y0
                    if a1 & 0x1000:
                        px = w - 1 - px
                    if a1 & 0x2000:
                        py = h - 1 - py
                    t = tile + (py >> 3) * (w >> 3) + (px >> 3)
                    byte = vram8(vram, 0x10000 + (t & 1023) * 32 + (py & 7) * 4 + (px & 7) // 2)
                    v = (byte >> (4 * (px & 1))) & 15
                    current = obj[y][x]
                    if current is not None and current[1] <= prio:
                        continue
                    if v:
                        obj[y][x] = (palette[256 + palette_row + v], prio)
                    elif current is not None:
                        obj[y][x] = (current[0], prio)
    target1, target2 = bldcnt & 0x3F, (bldcnt >> 8) & 0x3F
    eva, evb = min(16, bldalpha & 31), min(16, (bldalpha >> 8) & 31)
    out = bytearray()
    for y in range(160):
        for x in range(240):
            mask = 0x3F
            if window is not None:
                winin, winout, win0v, bounds = window
                top, bottom = win0v >> 8, win0v & 255
                left, right = bounds[y] >> 8, bounds[y] & 255
                vertical = (top <= y < bottom) if top <= bottom else (y >= top or y < bottom)
                horizontal = (left <= x < right) if left <= right else (x >= left or x < right)
                mask = winin if vertical and horizontal else winout
            # Front to back: priority, then OBJ before BGs, then BG number.
            stack = [
                (prio, bg, rows[y][x])
                for prio, bg, rows in layers
                if mask & (1 << bg) and rows[y][x] is not None
            ]
            if mask & 16 and obj[y][x]:
                stack.append((obj[y][x][1], -1, obj[y][x][0]))
            stack.sort(key=lambda item: (item[0], item[1]))
            stack += [(4, 5, palette[0])] * 2
            _, layer, color = stack[0]
            layer = 4 if layer < 0 else layer
            under_layer = 4 if stack[1][1] < 0 else stack[1][1]
            if (
                mask & 32
                and (bldcnt >> 6) & 3 == 1
                and target1 >> layer & 1
                and target2 >> under_layer & 1
            ):
                under = stack[1][2]
                color = sum(
                    min(31, (((color >> s) & 31) * eva + ((under >> s) & 31) * evb) >> 4) << s
                    for s in (0, 5, 10)
                )
            out += bytes(((color >> s) & 31) * 255 // 31 for s in (0, 5, 10))
    return bytes(out)


def vram8(vram, offset):
    word = vram[offset >> 1]
    return word & 255 if offset & 1 == 0 else word >> 8


def screenshot(remote, path, stem=TITLE):
    path.parent.mkdir(parents=True, exist_ok=True)
    (display,) = struct.unpack("<H", remote.read(0x04000000, 2))
    if display & 7 == 2:
        raise NotImplementedError(
            "Affine raster screenshots use tools/checks/gba_route_test.py and actual mGBA video"
        )
    palette = struct.unpack("<512H", remote.read(0x05000000, 1024))
    if display & 7 == 3:
        pixels = struct.unpack("<38400H", remote.read(0x06000000, 240 * 160 * 2))
        path.with_suffix(".rgb555").write_bytes(struct.pack("<38400H", *pixels))
        video = struct.unpack(
            "<16H", remote.read(symbol(ROOT / "build" / (stem + ".sym"), "g_video"), 32)
        )
        evy = min(16, video[15]) if video[13] & 0xC0 == 0xC0 else 0
        rgb = bytes(
            (c - ((c * evy) >> 4)) * 255 // 31
            for word in pixels
            for shift in (0, 5, 10)
            for c in [(word >> shift) & 31]
        )
    elif display & 7 == 4:
        address = 0x0600A000 if display & 16 else 0x06000000
        pixels = remote.read(address, 240 * 160)
        # BLDY is write-only on the GBA; reading it yields open bus. Use the
        # brightness the renderer wrote, rather than mistaking open bus for black.
        state = remote.state()
        opening = remote.opening(state)
        brightness = remote.read(opening[31] + 0x119, 1)[0] & 15
        if state[28] >> 24 or opening[30]:
            brightness = 15
        factor = brightness * 16 // 15
        rgb = bytes(
            (((palette[index] >> shift) & 31) * factor // 16) * 255 // 31
            for index in pixels
            for shift in (0, 5, 10)
        )
    else:
        # Field frames fade through the palette, which is read as displayed.
        video = struct.unpack(
            "<16H", remote.read(symbol(ROOT / "build" / (stem + ".sym"), "g_video"), 32)
        )
        vram = struct.unpack("<49152H", remote.read(0x06000000, 0x18000))
        oam = struct.unpack("<512H", remote.read(0x07000000, 1024))
        window = None
        if display & 0x2000:
            extra = remote.read(symbol(ROOT / "build" / (stem + ".sym"), "g_video") + 32, 12)
            winin, winout, win0v, pointer = struct.unpack("<HHH2xI", extra)
            bounds = struct.unpack("<160H", remote.read(pointer, 320))
            window = (winin, winout, win0v, bounds)
        rgb = compose_tiles(display, video, vram, palette, oam, window)
        # OAM listing beside the preview, for reviewing sprite order/priority.
        rows = [
            f"{i:3} y={oam[i * 4] & 255:3} x={oam[i * 4 + 1] & 511:3} shape={oam[i * 4] >> 14} size={oam[i * 4 + 1] >> 14} "
            f"tile={oam[i * 4 + 2] & 1023:4} prio={(oam[i * 4 + 2] >> 10) & 3} pal={oam[i * 4 + 2] >> 12}"
            for i in range(128)
            if oam[i * 4] & 0x300 != 0x200
        ]
        path.with_suffix(".oam.txt").write_text("\n".join(rows) + "\n")
    png(path, 240, 160, rgb)


def exercise(remote, stem, boot_only=False, capture_labels=None, opening_skipped=False):
    checks, checkpoints, dialogues = [], [], []
    seen_sleep = False

    def check(condition, label):
        if not condition:
            state = remote.state()
            raise AssertionError(f"{label}; mailbox={state}; opening={remote.opening()}")
        checks.append(label)

    def capture(label):
        state = remote.state()
        opening = remote.opening()
        text = (
            remote.read(opening[26], opening[27]).decode("ascii", "replace") if opening[27] else ""
        )
        record = dict(
            label=label,
            frame=state[2],
            scene=state[25],
            story=opening[2],
            position=list(state[6:8]),
            gold=opening[7],
            flags=list(opening[4:7]),
            party=opening[8],
            dialogue=text,
            frame_cycles=state[17],
            peak_cycles=state[19],
        )
        if opening[12] < 64:
            record["obj_priority_pair"] = list(
                remote.read(opening[31] + 0x0C00 + opening[12] * 2, 2)
            )
        record["boot"] = list(
            struct.unpack(
                "<16I", remote.read(symbol(ROOT / "build" / (stem + ".sym"), "g_boot_debug"), 64)
            )
        )
        record["render_profile"] = list(
            struct.unpack(
                "<8I", remote.read(symbol(ROOT / "build" / (stem + ".sym"), "g_render_profile"), 32)
            )
        )
        try:
            record["actor_profile"] = list(
                struct.unpack(
                    "<32I",
                    remote.read(symbol(ROOT / "build" / (stem + ".sym"), "g_actor_profile"), 128),
                )
            )
        except ValueError:
            record["actor_profile"] = []  # Available only with -ProfileActors.
        record["gate"] = list(
            struct.unpack(
                "<8I", remote.read(symbol(ROOT / "build" / (stem + ".sym"), "g_gate_debug"), 32)
            )
        )
        if hasattr(remote, "screenshot"):
            record["video_source"] = "actual mGBA video callback"
            record["gate_counter_is_prepared"] = True
        sound = audio()
        record.update(song=sound[1], audio_frames=sound[11], audio_peak_cycles=sound[5])
        checkpoints.append(record)
        if capture_labels is None or label in capture_labels:
            path = ROOT / "build/previews" / f"emulator-{label}.png"
            if hasattr(remote, "screenshot"):
                remote.screenshot(path)
            elif int.from_bytes(remote.read(0x04000000, 2), "little") & 7 == 2:
                record["screenshot"] = (
                    "Actual affine video is captured separately by gba_route_test.py"
                )
            else:
                screenshot(remote, path, stem)
        (ROOT / "build/previews" / f"emulator-{label}.json").write_text(
            json.dumps(record, indent=2) + "\n"
        )
        print(json.dumps(record), flush=True)

    def audio():
        words = struct.unpack(
            "<24I", remote.read(symbol(ROOT / "build" / (stem + ".sym"), "g_audio_debug"), 96)
        )
        if words[0] != 0x4F445541:
            raise AssertionError("audio debug mailbox is missing")
        return words

    def pump_until(predicate, limit=4000, step=8, observe=None):
        nonlocal seen_sleep
        for _ in range(limit // step):
            state = remote.state()
            opening = remote.opening(state)
            if observe is not None:
                observe(state, opening)
            check(not state[26], "original event VM remains free of unsupported opcodes") if state[
                26
            ] else None
            if state[25] == 2 and opening[2] < 3 and not seen_sleep:
                remote.tick(0, 80)
                capture("sleeping")
                seen_sleep = True
            if predicate(state, opening):
                return state, opening
            if state[28] & 256:
                text = remote.read(opening[26], opening[27]).decode("ascii", "replace")
                if text and text not in dialogues:
                    dialogues.append(text)
            # A name-entry screen types with A, as on the SNES: Start (after
            # the prompt's dismissal) keeps the original default name.
            if state[28] >> 24 == 1:
                remote.pulse(8, step)
            elif state[28] & 512:
                # The page is still opening or typing; A would be ignored.
                remote.tick(0, step)
            else:
                # One press right after this check, so a name screen that
                # opens during the step is seen before the next press.
                remote.tick(1, 1)
                remote.tick(0, step - 1)
        check(False, "opening reaches expected control/story checkpoint")

    def route(steps, stop_scene=None, observe=None):
        for keys, frames in steps:
            if stop_scene:
                for _ in range(frames):
                    state = remote.tick(keys, 1)
                    if observe:
                        observe(state)
                    if state[25] == stop_scene:
                        remote.tick(0, 120)
                        return
            else:
                state = remote.tick(keys, frames)
            check(not state[26], "navigation executes original events without a VM fault") if state[
                26
            ] else None

    initial = remote.state()
    if initial[25] == 0xFFFF:
        boot_address = symbol(ROOT / "build" / (stem + ".sym"), "g_boot_debug")

        def boot_state():
            return struct.unpack("<16I", remote.read(boot_address, 64))

        def title_until(frame):
            for _ in range(500):
                b = boot_state()
                if b[1] == 2 and b[3] < 0x80000000 and b[3] >= frame:
                    return b
                check(b[1] <= 2, "unattended title remains in the boot sequence")
                remote.tick(0, min(30, max(1, (frame - b[3]) // 8)))
            check(False, "title animation reaches its expected frame")

        pass_health_warning(remote, ROOT / "build" / (stem + ".sym"))
        title_until(60)
        capture("pendulum")
        check(audio()[1] == 0x30, "title plays its original song $30")
        title_until(620)
        capture("clock-spiral")
        title_until(700)
        capture("clock-parked")
        title_until(800)
        capture("chrono-letters")
        title_until(990)
        capture("trigger-wave")
        title_until(1450)
        capture("title")
        # Idle, the original fades into its attract demo at title tick 2010.
        attract_mode = 5  # BOOT_PLAY in src/core/main.c
        for _ in range(200):
            b = boot_state()
            if b[1] == attract_mode:
                break
            check(b[1] == 2, "unattended title remains in the boot sequence")
            remote.tick(0, 8)
        else:
            check(False, "idle title fades into the attract demo")
        remote.tick(0, 400)
        capture("attract-zeal")
        check(audio()[1] == 0x18, "attract demo plays its original song $18")
        remote.tick(8, 4)
        for _ in range(60):
            if boot_state()[1] == 2:
                break
            remote.tick(0, 4)
        check(boot_state()[1] == 2, "a button during the demo restarts the title")
        title_until(120)
        remote.tick(8, 40)
        boot = boot_state()
        check(boot[1] == 7, "title reaches the New Game / Continue selection")
        check(remote.state()[5] == 9, "held title input cannot also confirm the start selection")
        capture("new-game-select")
        # Always choose New Game, even when a previous test left valid SRAM.
        remote.tick(0)
        for _ in range(4):
            if not boot_state()[15]:
                break
            remote.tick(64)
            remote.tick(0)
        remote.tick(1, 8)
        check(boot_state()[1] == 3, "New Game opens the battle mode prompt")
        capture("battle-mode")
        remote.tick(128)
        remote.tick(0)
        remote.tick(1, 8)
        boot = boot_state()
        check(boot[1] == 4, "battle mode confirmation opens Crono name entry")
        check(boot[9] == 0x84, "Wait selection persists in the original configuration byte")
        capture("crono-name")
        check(
            boot_state()[1] == 4,
            "holding name confirm cannot skip the editor without a fresh press",
        )
        remote.tick(0)
        remote.tick(8)
        remote.tick(0)
        check(boot_state()[1] == 4, "the first press only dismisses the original name prompt")
        capture("crono-keyboard")
        remote.tick(8)
        remote.tick(0)
        boot = boot_state()
        check(boot[1] == 5, "confirming the default Crono name starts original opening events")
        initial = remote.state()
    # Scene 0 enters the 1000 A.D. world map first; its script pans the
    # opening (about 1,555 frames), then leaves for scene 271.
    if opening_skipped:
        check(
            initial[25] == 271,
            "controller startup skip has already completed the world-map opening",
        )
    else:
        check(initial[25] == 496, "New Game starts with the original 1000 A.D. world-map opening")
        remote.tick(0, 600)
        capture("world-opening")
        for _ in range(2000 // 8):
            if remote.state()[25] != 496:
                break
            remote.tick(0, 8)
    initial = remote.state()
    check(initial[25] == 271, "the world-map opening ends at the original black-screen opening")
    capture("opening")
    if boot_only:
        state = remote.state()
        sound = audio()
        return dict(
            checks=checks,
            checkpoints=checkpoints,
            frame=state[2],
            ewram_bytes=state[12],
            iwram_code_bytes=state[23],
            rom_payload_bytes=state[13],
            audio=dict(song=sound[1], frames_mixed=sound[11], peak_cycles=sound[5]),
        )
    state, opening = pump_until(lambda s, o: s[25] == 2 and o[2] == 3 and not s[28] & 257, step=32)
    capture("bedroom")
    check(state[17] < 280896, "steady bedroom update/render fits one GBA frame with music enabled")
    check(opening[9] == 1, "bedroom starts on the original walk plane")
    check(
        audio()[11] >= checkpoints[-1]["frame"] // 2,
        "VBlank DMA audio mixes a frame for every presented frame",
    )
    wake_position = state[6:8]
    remote.tick(66, 28)
    remote.tick(0, 1)
    window_state = remote.state()
    window_opening = remote.opening(window_state)
    curtain_address = window_opening[31] + 0x4000 + 0x142
    window_flag = remote.read(curtain_address, 1)[0] & 64
    for n in range(2):
        remote.tick(1)
        remote.tick(0, 120)
        state = remote.state()
        opening = remote.opening(state)
        check(state[6:8] == window_state[6:8], "curtain interaction preserves Crono position")
        check(
            opening[10:12] == window_opening[10:12], "curtain interaction preserves camera position"
        )
        check(not state[28] & 257, "curtain animation releases player control")
        check(
            (remote.read(curtain_address, 1)[0] & 64) == (window_flag if n else window_flag ^ 64),
            "curtain map state toggles correctly",
        )
        capture("curtain-open" if n else "curtain-closed")
        check(state[17] < 280896, "steady curtain state renders within one GBA frame")
    while remote.state()[7] < wake_position[1]:
        delta = wake_position[1] - remote.state()[7]
        remote.tick(130 if delta > 1 else 128)
    check(
        remote.state()[6:8] == wake_position,
        "ordinary movement returns to the stairs test starting point",
    )
    remote.tick(0, 20)
    stair_captures = set()

    def observe_stairs(state):
        if state[25] != 2:
            return
        opening = remote.opening(state)
        if (
            320 <= state[6] <= 344
            and 192 <= state[7] <= 224
            and "bedroom-railing" not in stair_captures
        ):
            stair_captures.add("bedroom-railing")
            capture("bedroom-railing")
        if (
            320 <= state[6] <= 352
            and 200 <= state[7] <= 240
            and "bedroom-stair-descent" not in stair_captures
        ):
            stair_captures.add("bedroom-stair-descent")
            capture("bedroom-stair-descent")
        if opening[9] == 2 and "stairs-on-plane2" not in stair_captures:
            stair_captures.add("stairs-on-plane2")
            capture("stairs-on-plane2")

    route(
        [
            (130, 16),
            (34, 16),
            (130, 16),
            (18, 16),
            (34, 16),
            (18, 16),
            (66, 16),
            (34, 16),
            (18, 32),
            (130, 16),
            (34, 32),
            (130, 16),
            (18, 16),
            (130, 16),
            (18, 16),
            (130, 16),
            (66, 16),
            (18, 48),
            (66, 16),
            (0, 120),
        ],
        stop_scene=1,
        observe=observe_stairs,
    )
    capture("stairs")
    check(remote.state()[25] == 1, "walk through original bedroom staircase into downstairs")
    check(audio()[1] == 0x1E, "downstairs keeps the original house song $1E")
    remote.tick(130, 40)
    capture("dialogue")
    state, opening = pump_until(lambda s, o: o[3] & 1 and not s[28] & 257)
    capture("mother")
    check(opening[7] == 400, "first Mother conversation does not grant the optional allowance")
    route([(130, 48), (34, 16), (130, 16), (18, 16), (0, 200)], stop_scene=496)
    # Actor scheduling can change where the walking route meets Mother.
    # Approach the real doorway's centre with buttons before the final descent.
    if remote.state()[25] == 1:
        for _ in range(24):
            if remote.state()[7] <= 200:
                break
            remote.tick(64)
        for _ in range(32):
            x = remote.state()[6]
            if abs(x - 192) <= 1:
                break
            remote.tick(32 if x > 192 else 16)
    # With original NPC collision, an actor in the hall can cost Crono a few
    # steps; finish the walk into the doorway (exit y>=208) by position.
    for _ in range(40):
        if remote.state()[25] == 496:
            break
        remote.tick(128, 4)
    else:
        remote.tick(0, 1)
    if remote.state()[25] == 496:
        remote.tick(0, 120)
    capture("truce")
    check(remote.state()[25] == 496, "front door enters original Truce world map")
    check(audio()[1] == 0x01, "Truce world map plays its original record song $01")
    route([(64, 16), (32, 16), (64, 16), (32, 16), (64, 32), (16, 16), (64, 16), (1, 2), (0, 150)])
    capture("fair-entry")
    check(remote.state()[25] == 5, "original overworld path and A enter the Millennial Fair")
    check(audio()[1] == 0x06, "Leene Square plays its original record song $06")
    from opening_route_test import exercise_fair

    exercise_fair(remote, capture, check, pump_until)
    sound = audio()
    state = remote.state()
    check(state[12] <= 256 * 1024, "linked EWRAM fits actual GBA hardware")
    check(state[13] <= 32 * 1024 * 1024, "linked cartridge fits actual GBA hardware")
    check(state[23] <= 30 * 1024, "hot code fits internal RAM with stack reserve")
    return dict(
        checks=checks,
        checkpoints=checkpoints,
        dialogues=dialogues,
        frame=state[2],
        ewram_bytes=state[12],
        iwram_code_bytes=state[23],
        rom_payload_bytes=state[13],
        field_cycles=state[17],
        peak_cycles=state[19],
        audio=dict(
            song=sound[1], frames_mixed=sound[11], peak_cycles=sound[5], clipped_samples=sound[12]
        ),
    )


HEALTH_WARNING_PHASE_OFFSET = 4  # CtHealthWarning.phase (src/core/health_warning.h)
HEALTH_WARNING_DONE = 3
START_PAGE_FADE = 120  # updates; Battle Mode and the naming screen fade out in fewer


def pass_health_warning(machine, symbols):
    """Press A on the power-on health and safety page until it has faded out.

    The page takes a button only once its prompt shows, 120 updates in."""
    address = symbol(symbols, "health_warning") + HEALTH_WARNING_PHASE_OFFSET
    for _ in range(64):
        if machine.read(address, 1)[0] == HEALTH_WARNING_DONE:
            return
        machine.pulse(1, 8)
    raise AssertionError("The health and safety page did not take a button")


def skip_startup(remote, stem):
    """Take the ordinary Start/confirm path when testing field changes."""
    address = symbol(ROOT / "build" / (stem + ".sym"), "g_boot_debug")

    def phase():
        return struct.unpack("<16I", remote.read(address, 64))[1]

    for _ in range(180):
        if phase() >= 3:
            break
        remote.pulse(8, 8)
    else:
        raise AssertionError("Ordinary Start input did not leave the title")
    remote.tick(0)
    if phase() == 7:
        # Up selects New Game independently of the persisted Continue default.
        for _ in range(4):
            if not struct.unpack("<16I", remote.read(address, 64))[15]:
                break
            remote.tick(64)
            remote.tick(0)
        remote.tick(1, 2)
        remote.tick(0)
    if phase() == 3:
        remote.tick(128)
        remote.tick(0)
        remote.tick(1, 2)
        for _ in range(START_PAGE_FADE):
            if phase() != 3:
                break
            remote.tick(0)
    for _ in range(3):
        if phase() != 4:
            break
        remote.tick(8)
        for _ in range(START_PAGE_FADE):
            if phase() != 4:
                break
            remote.tick(0)
    # The 1000 A.D. world-map opening runs before scene 271.
    for _ in range(2000 // 8):
        if phase() != 5 or remote.state()[25] != 496:
            break
        remote.tick(0, 8)
    if phase() != 5 or remote.state()[25] != 271:
        raise AssertionError("Ordinary new-game confirmation did not start scene271")


# A second debugger connection interrupts the first, so replays take turns.
emulator_lock = build_lock


def run(
    stem,
    unit=False,
    boot_only=False,
    skip_title=False,
    capture_labels=None,
    event_only=False,
    logic_only=False,
):
    # A focused replay can finish while verify.ps1 runs its asset checks.
    # Wait for that owner rather than failing and restarting a full build.
    with emulator_lock(wait_seconds=60):
        return _run(stem, unit, boot_only, skip_title, capture_labels, event_only, logic_only)


def _run(
    stem,
    unit=False,
    boot_only=False,
    skip_title=False,
    capture_labels=None,
    event_only=False,
    logic_only=False,
):
    exe = host.emulator()
    rom = ROOT / ("build/tests" if unit else "build") / (stem + ".gba")
    if not exe.exists() or not rom.exists():
        raise FileNotFoundError("Build the ROM and install mGBA first")
    launched_hash = hashlib.sha256(rom.read_bytes()).hexdigest()
    symbols = ROOT / "build" / (stem + ".sym")
    _symbol_snapshots[symbols] = symbols.read_text()
    with socket.socket() as probe:
        try:
            probe.bind(("127.0.0.1", 2345))
        except OSError:
            raise RuntimeError("GDB port 2345 is already in use; close the other debug emulator")
    environment = dict(os.environ)
    startup = None
    if os.name == "nt":
        startup = subprocess.STARTUPINFO()
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = 0
    log = ROOT / "build" / (stem + "-emulator.log")
    with log.open("w") as output:
        args = [str(exe), "-g", "-C", "videoRenderer=0", "-l", "0"]
        if unit:
            # The exhaustive FRAM suite does not inspect video or timing.
            # Run that ROM unthrottled; retain normal timing for play routes.
            args += ["-C", "fpsTarget=1000", "-C", "audioSync=0", "-C", "videoSync=0"]
        process = subprocess.Popen(
            args + [str(rom)],
            cwd=ROOT,
            env=environment,
            stdout=output,
            stderr=subprocess.STDOUT,
            startupinfo=startup,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        )
        try:
            deadline = time.monotonic() + 20
            while True:
                try:
                    sock = socket.create_connection(("127.0.0.1", 2345), timeout=1)
                    break
                except OSError:
                    if process.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError(f"mGBA debugger did not start: {log.read_text()}")
                    time.sleep(0.1)
            with sock:
                remote = Remote(sock)
                if unit:
                    # The FRAM suite exhausts every physical write boundary
                    # for all three files on the actual ARM, rather than
                    # skipping the byte bus or replacing it with a host mock.
                    # The whole suite runs between two breakpoints (about
                    # 314 s under mGBA), so the wait leaves room to grow.
                    sock.settimeout(900)
                remote.command("qSupported")
                remote.command("?")
                # Focused event debugging stops after main has committed the
                # game/collision/event suite counters. The default still runs
                # every suite, including every interrupted FRAM write.
                breakpoint = (
                    symbol(
                        ROOT / "build" / (stem + ".sym"),
                        "party_run_tests"
                        if event_only
                        else "save_run_tests"
                        if logic_only
                        else "debug_frame",
                    )
                    & ~1
                )
                if remote.command(f"Z0,{breakpoint:x},2") != b"OK":
                    raise RuntimeError("mGBA rejected frame breakpoint")
                stopped = remote.command("c")
                if unit:
                    state = remote.state()
                    if (
                        (not (event_only or logic_only) and state[22] != 0x54455354)
                        or state[14]
                        or not state[20]
                    ):
                        traces = {}
                        for trace_name in (
                            "event_test_trace",
                            "event_test_failures",
                            "world_test_trace",
                            "title_test_trace",
                            "world_fair_trace",
                            "world_telepod_trace",
                        ):
                            try:
                                address = symbol(ROOT / "build" / (stem + ".sym"), trace_name)
                                count = (
                                    8
                                    if trace_name == "title_test_trace"
                                    else 64
                                    if trace_name in ("world_fair_trace", "world_telepod_trace")
                                    else 32
                                )
                                traces[trace_name] = list(
                                    struct.unpack(f"<{count}I", remote.read(address, count * 4))
                                )
                            except ValueError:
                                pass
                        registers = remote.command("g")
                        traces["suite_failures"] = {}
                        for suite in (
                            "event",
                            "party",
                            "world",
                            "gate",
                            "iris",
                            "title",
                            "battle",
                            "battle_math",
                            "battle_stats",
                            "battle_ai",
                            "battle_items",
                            "battle_escape",
                            "battle_anim",
                            "save",
                            "start_menu",
                            "settings",
                            "shop",
                            "checkpoint",
                        ):
                            try:
                                address = symbol(
                                    ROOT / "build" / (stem + ".sym"), suite + "_test_fail_line"
                                )
                                line = int.from_bytes(remote.read(address, 4), "little")
                                if line:
                                    traces["suite_failures"][suite] = line
                            except ValueError:
                                pass
                        raise AssertionError(
                            f"ARM unit tests failed: failures={state[14]} line={state[21]} assertions={state[20]} signature={state[22]:08x} stop={stopped!r} registers={registers!r} traces={traces}"
                        )
                    result = {
                        "failed_suites": state[14],
                        "assertions": state[20],
                        "first_failure_line": state[21],
                    }
                    if event_only:
                        result["scope"] = (
                            "game, collision and event VM only; full FRAM/world/menu suites not executed"
                        )
                    if logic_only:
                        result["scope"] = (
                            "native logic through battle animation; FRAM, menus and checkpoints not executed"
                        )
                else:
                    if skip_title:
                        skip_startup(remote, stem)
                    result = exercise(
                        remote, stem, boot_only, capture_labels, opening_skipped=skip_title
                    )
                    result["title_skipped_with_controller"] = skip_title
                result.update(
                    emulator="mGBA 0.10.5 Qt",
                    rom=rom.name,
                    rom_sha256=launched_hash,
                    rom_matches_current_file=launched_hash
                    == hashlib.sha256(rom.read_bytes()).hexdigest(),
                    executed_on="emulated ARM7TDMI",
                )
                suffix = (
                    "-logic-test-report.json"
                    if logic_only
                    else "-event-test-report.json"
                    if event_only
                    else "-boot-test-report.json"
                    if boot_only
                    else "-test-report.json"
                )
                (ROOT / "build" / (stem + suffix)).write_text(json.dumps(result, indent=2) + "\n")
                print(json.dumps(result, indent=2))
        finally:
            if process.poll() is None:
                process.terminate()
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--unit", action="store_true")
    parser.add_argument(
        "--event-only",
        action="store_true",
        help="run ARM game/collision/event suites without the later full regression suites",
    )
    parser.add_argument(
        "--logic-only",
        action="store_true",
        help="run ARM logic through battle animation before the exhaustive FRAM suite",
    )
    parser.add_argument(
        "--boot-only", action="store_true", help="verify the full title and new-game handoff"
    )
    parser.add_argument(
        "--skip-title",
        action="store_true",
        help="take ordinary Start/confirm inputs before the complete field replay",
    )
    parser.add_argument(
        "--capture-only",
        help="comma-separated PNG checkpoint labels; all gameplay assertions still run",
    )
    args = parser.parse_args()
    run(
        "core-tests" if args.unit or args.event_only or args.logic_only else TITLE,
        args.unit or args.event_only or args.logic_only,
        args.boot_only,
        args.skip_title,
        set(args.capture_only.split(",")) if args.capture_only is not None else None,
        args.event_only,
        args.logic_only,
    )
