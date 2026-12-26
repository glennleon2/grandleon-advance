"""Headless mGBA libretro runner capturing the emulator's real video output.

Uses normal GBA controller input; memory inspection is read-only. The optional
input override writes only the game's existing input-mode/input-mask mailbox.
No game state, story flags, coordinates, VRAM or ROM are patched. The caller
owns build/replay mutual exclusion. No emulator starts merely by importing this.
"""

from __future__ import annotations

import argparse
import ctypes as C
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import struct

from fix_header import LOGO
from cartridge import GAME
import host
from snes_oracle import (
    AUDIO,
    AUDIO_BATCH,
    ENV,
    GameInfo,
    INPUT_POLL,
    INPUT_STATE,
    SystemInfo,
    Variable,
    VIDEO,
    write_png,
)

ROOT = Path(__file__).resolve().parents[1]
MAILBOX = 0x02000000
BUTTON = dict(
    zip(("A", "B", "SELECT", "START", "RIGHT", "LEFT", "UP", "DOWN", "R", "L"), range(10))
)
RETROPAD = (8, 0, 2, 3, 7, 6, 4, 5, 11, 10)
MAX_RUN_FRAMES = 100000
MAX_READ = 0x100000


class MemoryDescriptor(C.Structure):
    _fields_ = [
        ("flags", C.c_uint64),
        ("ptr", C.c_void_p),
        ("offset", C.c_size_t),
        ("start", C.c_size_t),
        ("select", C.c_size_t),
        ("disconnect", C.c_size_t),
        ("length", C.c_size_t),
        ("addrspace", C.c_char_p),
    ]


class MemoryMap(C.Structure):
    _fields_ = [("descriptors", C.POINTER(MemoryDescriptor)), ("count", C.c_uint)]


@dataclass(frozen=True)
class Mapping:
    pointer: int
    offset: int
    start: int
    select: int
    disconnect: int
    length: int
    flags: int = 0
    addrspace: str = ""

    def physical(self, address):
        """Apply the libretro descriptor's address-pin and mirroring rules.

        Return an offset within the advertised chip, or None if unclaimed.
        Infinite/unknown-size mappings are deliberately not dereferenced.
        """
        if self.addrspace or not self.length:
            return None
        if self.select:
            if (address ^ self.start) & self.select:
                return None
        elif not self.start <= address < self.start + self.length:
            return None
        if address < self.start:
            return None
        value = address - self.start
        if self.disconnect:
            packed = shift = 0
            for bit in range(32):
                if not self.disconnect & (1 << bit):
                    packed |= ((value >> bit) & 1) << shift
                    shift += 1
            value = packed
        # ABI: remove the highest address bit until it fits the chip.
        while value >= self.length:
            value ^= 1 << (value.bit_length() - 1)
        return self.offset + value


def gba_mask(keys):
    if isinstance(keys, int):
        if keys < 0 or keys & ~0x3FF:
            raise ValueError("GBA input mask must contain only ten hardware buttons")
        return keys
    if isinstance(keys, str):
        keys = [key for key in keys.split(",") if key]
    mask = 0
    for key in keys:
        try:
            mask |= 1 << BUTTON[key.upper()]
        except (KeyError, AttributeError):
            raise ValueError(f"Unknown GBA button {key!r}") from None
    return mask


def inspect_rom(path):
    data = Path(path).read_bytes()
    if not 0xC0 <= len(data) <= 0x2000000:
        raise ValueError("GBA ROM size outside cartridge bounds")
    if data[4:160] != LOGO or data[0xB2] != 0x96:
        raise ValueError("Invalid GBA boot header")
    if (sum(data[0xA0:0xBE]) + 0x19) & 255:
        raise ValueError("Invalid GBA header checksum")
    return data, {
        "rom_sha256": hashlib.sha256(data).hexdigest(),
        "rom_size": len(data),
        "rom_title": data[0xA0:0xAC].decode("ascii", "replace").rstrip("\0"),
        "game_code": data[0xAC:0xB0].decode("ascii", "replace"),
        "header_hex": data[:0xC0].hex(),
    }


class GbaOracle:
    def __init__(
        self,
        rom=GAME,
        core=host.emulator_core("mgba"),
        directory=ROOT / "build/oracle/gba",
    ):
        self.rom_path, self.core_path = Path(rom).resolve(), Path(core).resolve()
        rom_data, identity = inspect_rom(self.rom_path)
        self.frame = self.keys = self.pixel_format = 0
        self.video = None
        self.mappings = []
        self.variables = {}
        self.callback_error = None
        self.shutdown = self._initialized = self._loaded = self._closed = False
        self._override_mode = 0
        self._directory = str(Path(directory).resolve()).encode()
        Path(directory).mkdir(parents=True, exist_ok=True)
        self.system = {
            **identity,
            "rom_path": str(self.rom_path),
            "core_path": str(self.core_path),
            "core_sha256": hashlib.sha256(self.core_path.read_bytes()).hexdigest(),
            "capture_source": "mGBA libretro video-refresh callback",
            "input_timing": "Nonzero ordinary tick calls include one extra neutral game update to flush the prepared input frame; zero-input tick calls retain the requested update count.",
            "neutral_input_flushes": 0,
        }
        self.lib = C.CDLL(str(self.core_path))
        self._callbacks = [
            ENV(self._environment),
            VIDEO(self._video),
            AUDIO(lambda l, r: None),
            AUDIO_BATCH(lambda data, count: count),
            INPUT_POLL(lambda: None),
            INPUT_STATE(self._input),
        ]
        for name, callback in zip(
            (
                "environment",
                "video_refresh",
                "audio_sample",
                "audio_sample_batch",
                "input_poll",
                "input_state",
            ),
            self._callbacks,
        ):
            fn = getattr(self.lib, "retro_set_" + name)
            fn.argtypes, fn.restype = [type(callback)], None
            fn(callback)
        for name in ("retro_init", "retro_deinit", "retro_run", "retro_unload_game"):
            getattr(self.lib, name).argtypes, getattr(self.lib, name).restype = [], None
        self.lib.retro_api_version.argtypes, self.lib.retro_api_version.restype = [], C.c_uint
        self.lib.retro_get_system_info.argtypes = [C.POINTER(SystemInfo)]
        self.lib.retro_get_system_info.restype = None
        self.lib.retro_load_game.argtypes, self.lib.retro_load_game.restype = (
            [C.POINTER(GameInfo)],
            C.c_bool,
        )
        self.lib.retro_set_controller_port_device.argtypes = [C.c_uint, C.c_uint]
        self.lib.retro_set_controller_port_device.restype = None
        info = SystemInfo()
        self.lib.retro_get_system_info(C.byref(info))
        self.system.update(
            name=info.name.decode(), version=info.version.decode(), api=self.lib.retro_api_version()
        )
        if self.system["api"] != 1 or "mgba" not in self.system["name"].lower():
            raise ValueError(f"Expected mGBA libretro ABI1, got {self.system['name']!r}")
        try:
            self.lib.retro_init()
            self._initialized = True
            self._check_callback()
            self._rom_data = C.create_string_buffer(rom_data)
            self._rom_name = str(self.rom_path).encode()
            game = GameInfo(self._rom_name, C.cast(self._rom_data, C.c_void_p), len(rom_data), None)
            if not self.lib.retro_load_game(C.byref(game)):
                raise RuntimeError("mGBA rejected the GBA cartridge")
            self._loaded = True
            self._check_callback()
            self.lib.retro_set_controller_port_device(0, 1)
            # Current libretro/mGBA defers reset and _setupMaps until its
            # first retro_run. That real frame publishes the descriptors;
            # the upstream0.10.5 integration may publish them earlier.
            if not self.mappings:
                self._run_one()
            if not self.mappings:
                raise RuntimeError("mGBA did not provide memory descriptors")
        except BaseException:
            self.close()
            raise

    def _environment(self, command, data):
        try:
            return self._environment_impl(command & 0xFFFF, data)
        except Exception as error:
            self.callback_error = error
            return False

    def _environment_impl(self, command, data):
        if command in (9, 31):
            C.cast(data, C.POINTER(C.c_char_p))[0] = self._directory
            return True
        if command in (3, 17, 51):
            if data:
                C.cast(data, C.POINTER(C.c_bool))[0] = command != 17
            return True
        if command == 10:
            self.pixel_format = C.cast(data, C.POINTER(C.c_int))[0]
            return self.pixel_format in (0, 1, 2)
        if command in (39, 52, 59):
            C.cast(data, C.POINTER(C.c_uint))[0] = 0
            return True
        if command == 47:
            C.cast(data, C.POINTER(C.c_int))[0] = 3
            return True
        if command == 15:
            variable = C.cast(data, C.POINTER(Variable))[0]
            variable.value = self.variables.get(variable.key)
            return variable.value is not None
        if command == 16:
            variables = C.cast(data, C.POINTER(Variable))
            for i in range(2048):
                if not variables[i].key:
                    return True
                text = variables[i].value or b""
                if b"; " in text:
                    self.variables[variables[i].key] = text.split(b"; ", 1)[1].split(b"|", 1)[0]
            raise ValueError("Unterminated libretro option list")
        if command == 36:
            memory = C.cast(data, C.POINTER(MemoryMap))[0]
            if not 0 < memory.count <= 64 or not memory.descriptors:
                raise ValueError("Invalid mGBA memory descriptor count")
            copied = []
            for i in range(memory.count):
                d = memory.descriptors[i]
                if d.length > 0x2000000 or d.offset > 0x2000000:
                    raise ValueError("Memory descriptor exceeds GBA cartridge bounds")
                copied.append(
                    Mapping(
                        d.ptr or 0,
                        d.offset,
                        d.start,
                        d.select,
                        d.disconnect,
                        d.length,
                        d.flags,
                        (d.addrspace or b"").decode("ascii"),
                    )
                )
            self.mappings = copied
            return True
        if command == 7:
            self.shutdown = True
            return True
        if command in (1, 11, 18, 34, 35, 37, 42):
            return True
        return False

    def _check_callback(self):
        if self.callback_error is not None:
            raise RuntimeError("mGBA libretro callback failed") from self.callback_error

    def _video(self, data, width, height, pitch):
        try:
            if not data:
                return
            if data == C.c_void_p(-1).value:
                raise RuntimeError("Hardware-rendered libretro frames are unsupported")
            bpp = 4 if self.pixel_format == 1 else 2
            if not (0 < width <= 512 and 0 < height <= 512 and width * bpp <= pitch <= 4096):
                raise ValueError("Invalid mGBA video dimensions/pitch")
            self.video = (width, height, pitch, C.string_at(data, height * pitch))
        except Exception as error:
            self.callback_error = error

    def _input(self, port, device, index, button):
        if port or index or device & 255 != 1:
            return 0
        mask = sum(1 << retro for gba, retro in enumerate(RETROPAD) if self.keys & (1 << gba))
        return mask if button == 256 else int(button < 16 and bool(mask & (1 << button)))

    def _resolve(self, address):
        if not isinstance(address, int) or not 0 <= address <= 0xFFFFFFFF:
            raise ValueError("GBA address outside32-bit bus")
        for mapping in self.mappings:
            offset = mapping.physical(address)
            if offset is not None:
                if not mapping.pointer:
                    raise ValueError(f"GBA address {address:08X} has no readable backing memory")
                return mapping, offset
        raise ValueError(f"GBA address {address:08X} is not mapped")

    def read(self, address, count):
        if (
            not isinstance(address, int)
            or not 0 <= address <= 0xFFFFFFFF
            or not isinstance(count, int)
            or not 0 <= count <= MAX_READ
            or address + count > 0x100000000
        ):
            raise ValueError("Memory read outside bounded GBA range")
        result = bytearray()
        while len(result) < count:
            at = address + len(result)
            mapping, offset = self._resolve(at)
            # Canonical unmirrored spans can be copied in one call. Complex
            # pin maps use individual bytes to avoid crossing discontinuities.
            if not mapping.disconnect and mapping.start <= at < mapping.start + mapping.length:
                amount = min(count - len(result), mapping.start + mapping.length - at)
            else:
                amount = 1
            result += C.string_at(mapping.pointer + offset, amount)
        return bytes(result)

    def write(self, address, data):
        for at, value in enumerate(data, address):
            mapping, offset = self._resolve(at)
            C.memset(mapping.pointer + offset, value, 1)

    def _mailbox_word(self, address, value):
        if address not in (MAILBOX + 12, MAILBOX + 16):
            raise ValueError("Only existing input override mailbox writes are allowed")
        mapping, offset = self._resolve(address)
        end_mapping, end_offset = self._resolve(address + 3)
        if mapping != end_mapping or end_offset != offset + 3 or mapping.flags & 1:
            raise ValueError("Input mailbox is not a contiguous writable mapping")
        C.memmove(mapping.pointer + offset, struct.pack("<I", value), 4)

    def state(self):
        words = struct.unpack("<32I", self.read(MAILBOX, 128))
        if words[:2] != (0x43544144, 1):
            raise RuntimeError("Missing or incompatible GBA game debug mailbox")
        return words

    def opening(self, state=None):
        return struct.unpack("<64I", self.read((state or self.state())[27], 256))

    def override_input(self, keys=0, mode=1):
        if mode not in (0, 1, 2):
            raise ValueError("Input override mode must be0,1 or2")
        self.state()
        self._mailbox_word(MAILBOX + 16, gba_mask(keys))
        self._mailbox_word(MAILBOX + 12, mode)
        self._override_mode = mode

    def _run_one(self):
        if self._closed or self.shutdown:
            raise RuntimeError("mGBA core has stopped")
        self.lib.retro_run()
        self.frame += 1
        self._check_callback()

    def run(self, frames, keys=()):
        """Advance a bounded number of PPU frames with normal GBA buttons."""
        if not isinstance(frames, int) or not 0 <= frames <= MAX_RUN_FRAMES:
            raise ValueError("GBA frame count outside0..100000")
        self.keys = gba_mask(keys)
        try:
            for _ in range(frames):
                self._run_one()
        finally:
            self.keys = 0
        return self.status()

    def tick(self, keys=0, frames=1):
        """Remote-compatible field input, counted by completed game snapshots.

        A libretro PPU boundary differs from a GDB instruction breakpoint.
        This waits for snapshots rather than assuming one game update per PPU
        frame. Ordinary nonzero input gets one additional neutral game update
        so its final prepared movement reaches the returned snapshot. This
        adds an idle update per such call and is counted in the report. Zero
        input and mailbox-override calls retain the requested update count.
        Direct VM/shadow-video reads can already describe the next update;
        the copied video callback remains the just-finished visible frame.
        """
        if not isinstance(frames, int) or not 1 <= frames <= 10000:
            raise ValueError("Game update count outside1..10000")
        before = self.state()[11]
        self.keys = gba_mask(keys)
        flush = bool(self.keys and not self._override_mode)
        flushed = False
        target = frames
        try:
            for _ in range(min(MAX_RUN_FRAMES, frames * 16 + 256)):
                self._run_one()
                state = self.state()
                if ((state[11] - before) & 0xFFFFFFFF) >= target:
                    if flush and not flushed:
                        self.keys = 0
                        target = frames + 1
                        flushed = True
                        continue
                    if flushed:
                        self.system["neutral_input_flushes"] += 1
                    return state
        finally:
            self.keys = 0
        raise TimeoutError(f"GBA did not finish {frames} game updates; {self.status()}")

    def pulse(self, keys, frames):
        """Use the same eight-update A-pulse input override as the GDB runner."""
        self.override_input(keys, 2)
        try:
            return self.tick(0, frames)
        finally:
            self.override_input(0, 0)

    def status(self):
        result = {
            "frame": self.frame,
            "pixel_format": self.pixel_format,
            "video_dimensions": list(self.video[:2]) if self.video else None,
        }
        try:
            state = self.state()
        except RuntimeError:
            return result
        result.update(
            game_frame=state[2],
            snapshot=state[11],
            mode=state[5],
            scene=state[25],
            x=state[6],
            y=state[7],
            fault=state[26],
        )
        if state[27] and state[25] != 0xFFFF:
            opening = self.opening(state)
            result.update(
                story=opening[2],
                control=opening[28],
                dialogue=bool(state[28] & 256),
                frontier=opening[30],
            )
        return result

    def screenshot(self, path):
        if self.video is None:
            raise RuntimeError("Run at least one mGBA video frame before capturing")
        width, height, pitch, raw = self.video
        rgb = bytearray(width * height * 3)
        for y in range(height):
            for x in range(width):
                if self.pixel_format == 1:
                    b, g, r = raw[y * pitch + x * 4 : y * pitch + x * 4 + 3]
                else:
                    at = y * pitch + x * 2
                    value = int.from_bytes(raw[at : at + 2], "little")
                    if self.pixel_format == 2:
                        r, g, b = (
                            (value >> 11) * 255 // 31,
                            ((value >> 5) & 63) * 255 // 63,
                            (value & 31) * 255 // 31,
                        )
                    else:
                        r, g, b = (
                            ((value >> 10) & 31) * 255 // 31,
                            ((value >> 5) & 31) * 255 // 31,
                            (value & 31) * 255 // 31,
                        )
                at = (y * width + x) * 3
                rgb[at : at + 3] = bytes((r, g, b))
        write_png(Path(path), width, height, rgb)

    def battery_save(self):
        """Export the cartridge's battery chip through the libretro save API."""
        self.lib.retro_get_memory_size.argtypes = [C.c_uint]
        self.lib.retro_get_memory_size.restype = C.c_size_t
        self.lib.retro_get_memory_data.argtypes = [C.c_uint]
        self.lib.retro_get_memory_data.restype = C.c_void_p
        size = self.lib.retro_get_memory_size(0)  # RETRO_MEMORY_SAVE_RAM
        pointer = self.lib.retro_get_memory_data(0)
        if size != 32768 or not pointer:
            raise ValueError(f"Expected the cartridge's 32 KiB SRAM, got {size} bytes")
        return C.string_at(pointer, size)

    def load_battery_save(self, data):
        """Mount a .sav before title selection, as a frontend does at power-on.

        This writes only RETRO_MEMORY_SAVE_RAM, never live game state or VRAM.
        """
        if self.frame > 2:
            raise RuntimeError("Mount battery SRAM immediately after loading the cartridge")
        if len(data) != 32768:
            raise ValueError("Battery SRAM must be exactly 32 KiB")
        self.lib.retro_get_memory_size.argtypes = [C.c_uint]
        self.lib.retro_get_memory_size.restype = C.c_size_t
        self.lib.retro_get_memory_data.argtypes = [C.c_uint]
        self.lib.retro_get_memory_data.restype = C.c_void_p
        size = self.lib.retro_get_memory_size(0)
        pointer = self.lib.retro_get_memory_data(0)
        # mGBA advertises its maximum 128 KiB save backing before the first
        # cartridge-bus access resolves autodetection. Only mount the 32 KiB
        # image at its start; the game then selects its byte-wide save bus.
        if size not in (32768, 131072) or not pointer:
            raise ValueError(f"Unexpected frontend save backing: {size} bytes")
        C.memmove(pointer, data, len(data))

    def save(self, prefix):
        """Save an actual framebuffer PNG and identity/state JSON, without RAM writes."""
        prefix = Path(prefix)
        self.screenshot(prefix.with_suffix(".png"))
        report = {
            **self.system,
            **self.status(),
            "rom_matches_current_file": hashlib.sha256(self.rom_path.read_bytes()).hexdigest()
            == self.system["rom_sha256"],
        }
        prefix.with_suffix(".json").write_text(json.dumps(report, indent=2) + "\n")
        return report

    def close(self):
        if self._closed:
            return
        self._closed = True
        if self._loaded:
            self.lib.retro_unload_game()
        if self._initialized:
            self.lib.retro_deinit()
        self.mappings = []

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--core", type=Path, default=host.emulator_core("mgba"))
    parser.add_argument("--frames", type=int, default=1)
    parser.add_argument("--keys", default="", help="Comma-separated ordinary GBA buttons")
    parser.add_argument("--capture", type=Path, default=ROOT / "build/oracle/gba/current")
    args = parser.parse_args()
    with GbaOracle(args.rom, args.core) as oracle:
        oracle.run(args.frames, args.keys)
        print(json.dumps(oracle.save(args.capture), indent=2))


if __name__ == "__main__":
    main()
