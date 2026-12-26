"""Read-only original-ROM baseline runner using the official SNES9x libretro core.

The core is portable, headless and isolated from the GBA build. No ROM patches or
WRAM writes are made. Captures/states go under ignored build/oracle/. Run --help.
libretro ABI: https://github.com/libretro/libretro-common/blob/master/include/libretro.h
Core: https://github.com/libretro/snes9x (libretro/libretro.cpp).
"""

from __future__ import annotations

import argparse
import ctypes as C
import hashlib
import json
import re
import struct
import sys
import zlib
from pathlib import Path
from roms import snes_rom
import host

ROOT = Path(__file__).resolve().parents[1]
CORE = host.emulator_core("snes9x")
# The build of the core that every capture was checked with. Another build works
# as long as it draws the same frames; only its download changes over time.
TESTED_CORE_SHA256 = "94ea280e5740ef2def437e8b8a01dc0c840a51db20caae7823bdf92df5471e20"
BUTTON = dict(
    zip(("B", "Y", "SELECT", "START", "UP", "DOWN", "LEFT", "RIGHT", "A", "X", "L", "R"), range(12))
)


class GameInfo(C.Structure):
    _fields_ = [
        ("path", C.c_char_p),
        ("data", C.c_void_p),
        ("size", C.c_size_t),
        ("meta", C.c_char_p),
    ]


class SystemInfo(C.Structure):
    _fields_ = [
        ("name", C.c_char_p),
        ("version", C.c_char_p),
        ("extensions", C.c_char_p),
        ("need_fullpath", C.c_bool),
        ("block_extract", C.c_bool),
    ]


class Variable(C.Structure):
    _fields_ = [("key", C.c_char_p), ("value", C.c_char_p)]


ENV = C.CFUNCTYPE(C.c_bool, C.c_uint, C.c_void_p)
VIDEO = C.CFUNCTYPE(None, C.c_void_p, C.c_uint, C.c_uint, C.c_size_t)
AUDIO = C.CFUNCTYPE(None, C.c_int16, C.c_int16)
AUDIO_BATCH = C.CFUNCTYPE(C.c_size_t, C.c_void_p, C.c_size_t)
INPUT_POLL = C.CFUNCTYPE(None)
INPUT_STATE = C.CFUNCTYPE(C.c_int16, C.c_uint, C.c_uint, C.c_uint, C.c_uint)


def write_png(path: Path, width: int, height: int, rgb: bytes) -> None:
    def chunk(kind, data):
        return (
            struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
        )

    rows = b"".join(b"\0" + rgb[y * width * 3 : (y + 1) * width * 3] for y in range(height))
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(rows, 6))
        + chunk(b"IEND", b"")
    )


class SnesOracle:
    def __init__(self, rom: Path, core: Path = CORE, patches=()):
        """patches: (file offset, bytes) applied in memory after the ROM is verified,
        for diagnostic hooks; they are listed in self.system["rom_patches"]."""
        self.core_path = Path(core).resolve()
        self.rom_path = Path(rom).resolve()
        self.lib = C.CDLL(str(self.core_path))
        self.frame = 0
        self.pixel_format = 0
        self.keys = 0
        self.video = None
        self._directory = str(ROOT / "build/oracle").encode()
        Path(self._directory.decode()).mkdir(parents=True, exist_ok=True)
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
            fn.argtypes = [type(callback)]
            fn(callback)
        self.lib.retro_get_system_info.argtypes = [C.POINTER(SystemInfo)]
        self.lib.retro_load_game.argtypes = [C.POINTER(GameInfo)]
        self.lib.retro_load_game.restype = C.c_bool
        self.lib.retro_get_memory_data.argtypes = [C.c_uint]
        self.lib.retro_get_memory_data.restype = C.c_void_p
        self.lib.retro_get_memory_size.argtypes = [C.c_uint]
        self.lib.retro_get_memory_size.restype = C.c_size_t
        self.lib.retro_serialize_size.restype = C.c_size_t
        self.lib.retro_serialize.argtypes = [C.c_void_p, C.c_size_t]
        self.lib.retro_serialize.restype = C.c_bool
        self.lib.retro_unserialize.argtypes = [C.c_void_p, C.c_size_t]
        self.lib.retro_unserialize.restype = C.c_bool
        info = SystemInfo()
        self.lib.retro_get_system_info(C.byref(info))
        self.system = {
            "name": info.name.decode(),
            "version": info.version.decode(),
            "core_sha256": self._core_sha256(),
        }
        self.lib.retro_init()
        rom_data = self.rom_path.read_bytes()
        if len(rom_data) == 4194304 + 512:
            rom_data = rom_data[512:]
        rom_digest = hashlib.sha256(rom_data).hexdigest()
        if (
            len(rom_data) != 4194304
            or rom_digest != "06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9"
        ):
            raise ValueError("Original opening oracle requires the verified USA revision")
        self.system["rom_sha256"] = rom_digest
        rom_data = bytearray(rom_data)
        for offset, data in patches:
            rom_data[offset : offset + len(data)] = data
        self.system["rom_patches"] = [(offset, bytes(data).hex()) for offset, data in patches]
        self._rom_data = C.create_string_buffer(bytes(rom_data))
        self._rom_name = str(self.rom_path).encode()
        game = GameInfo(
            self._rom_name, C.cast(self._rom_data, C.c_void_p), len(self._rom_data) - 1, None
        )
        if not self.lib.retro_load_game(C.byref(game)):
            raise RuntimeError("SNES9x rejected the verified local ROM")
        self.lib.retro_set_controller_port_device(0, 1)

    def _core_sha256(self):
        found = hashlib.sha256(self.core_path.read_bytes()).hexdigest()
        if found != TESTED_CORE_SHA256:
            print(f"{self.core_path.name} is not the tested build ({found}).", file=sys.stderr)
        return found

    def _environment(self, command, data):
        if command in (9, 31):  # GET_SYSTEM_DIRECTORY / GET_SAVE_DIRECTORY
            C.cast(data, C.POINTER(C.c_char_p))[0] = self._directory
            return True
        if command in (3, 17):  # GET_CAN_DUPE / GET_VARIABLE_UPDATE
            C.cast(data, C.POINTER(C.c_bool))[0] = command == 3
            return True
        if command == 10:  # SET_PIXEL_FORMAT
            self.pixel_format = C.cast(data, C.POINTER(C.c_int))[0]
            return self.pixel_format in (0, 1, 2)
        if command in (39, 52, 59):  # language / options ABI / messages ABI
            C.cast(data, C.POINTER(C.c_uint))[0] = 0
            return True
        if command == 47:  # GET_AUDIO_VIDEO_ENABLE
            C.cast(data, C.POINTER(C.c_int))[0] = 3
            return True
        if command == 15:  # GET_VARIABLE: use core's documented defaults
            C.cast(data, C.POINTER(Variable))[0].value = None
            return False
        if command in (1, 11, 16, 18, 34, 35, 37):
            return True
        return False

    def _video(self, data, width, height, pitch):
        if data:
            self.video = (width, height, pitch, C.string_at(data, height * pitch))

    def _input(self, port, device, index, button):
        if port or index or device != 1:
            return 0
        if button == 256:
            return self.keys
        return 1 if self.keys & (1 << button) else 0

    def run(self, frames, keys=()):
        self.keys = sum(1 << BUTTON[key.upper()] for key in keys)
        for _ in range(frames):
            self.lib.retro_run()
            self.frame += 1
        self.keys = 0
        return self.status()

    def run_pad(self, expression):
        """Replay audited SNES pad recipes: hex-mask:frames, (sequence)*count.

        Mask convention: B=1, Start=8, Up=10, Down=20, Left=40,
        Right=80, A=100, X=200, L=400, R=800 (all hexadecimal).
        Parsing is deliberately bounded and never evals recipe text.
        """
        if len(expression) > 10000:
            raise ValueError("Original input recipe is too long")

        def repeat(match):
            count = int(match[2])
            if count < 1 or count > 100:
                raise ValueError("Original input repeat count outside bounds")
            return ",".join([match[1]] * count)

        while "(" in expression:
            expanded = re.sub(r"\(([^()]+)\)\*(\d+)", repeat, expression)
            if expanded == expression or len(expanded) > 100000:
                raise ValueError("Malformed/boundless original input recipe")
            expression = expanded
        mask_names = (
            (1, "B"),
            (2, "Y"),
            (4, "SELECT"),
            (8, "START"),
            (16, "UP"),
            (32, "DOWN"),
            (64, "LEFT"),
            (128, "RIGHT"),
            (256, "A"),
            (512, "X"),
            (1024, "L"),
            (2048, "R"),
        )
        for item in expression.split(","):
            mask, frames = item.split(":")
            mask, frames = int(mask, 16), int(frames)
            if frames < 0 or frames > 10000 or mask & ~4095:
                raise ValueError("Original input recipe outside bounds")
            self.run(frames, [name for bit, name in mask_names if mask & bit])
        return self.status()

    def wram(self):
        size = self.lib.retro_get_memory_size(2)
        if size != 0x20000:
            raise RuntimeError(f"Unexpected original WRAM extent {size}")
        return C.string_at(self.lib.retro_get_memory_data(2), size)

    def status(self):
        ram = self.wram()

        def word(address):
            return ram[address] | ram[address + 1] << 8

        lead = ram[0x197]
        result = {
            "frame": self.frame,
            "scene": word(0x100),
            "player_actor": lead,
            "x_12_4": word(0x1800 + lead),
            "y_12_4": word(0x1880 + lead),
            "control": ram[0x11F],
            "dialogue": ram[0x129],
            "plane": ram[0x155],
            "story": ram[0x10000],
            "mother": ram[0x10140],
            "fair_55": ram[0x10055],
            "party": list(ram[0x2980:0x2983]),
            "gold": int.from_bytes(ram[0x2C53:0x2C56], "little"),
            "wram_sha256": hashlib.sha256(ram).hexdigest(),
        }
        if 0x1F0 <= word(0x100) <= 0x1F7:
            for base in range(0xD00, 0x1200):
                if word(base) == 0x3404:
                    result.update(
                        world_lead=base,
                        world_x=word(base + 0x14),
                        world_y=word(base + 0x18),
                        world_facing=ram[base + 0x28] & 3,
                    )
                    break
        return result

    def save(self, prefix):
        if not self.video:
            raise RuntimeError("Run at least one original frame before capturing a restored state")
        prefix = Path(prefix)
        prefix.parent.mkdir(parents=True, exist_ok=True)
        size = self.lib.retro_serialize_size()
        data = C.create_string_buffer(size)
        if not self.lib.retro_serialize(data, size):
            raise RuntimeError("Original oracle state capture failed")
        prefix.with_suffix(".state").write_bytes(data.raw)
        prefix.with_suffix(".wram").write_bytes(self.wram())
        prefix.with_suffix(".json").write_text(
            json.dumps({**self.system, **self.status()}, indent=2)
        )
        self.screenshot(prefix.with_suffix(".png"))

    def load(self, path):
        path = Path(path)
        data = path.read_bytes()
        buf = C.create_string_buffer(data)
        if not self.lib.retro_unserialize(buf, len(data)):
            raise RuntimeError("Original oracle state restore failed")
        self.video = None  # A core state restores PPU memory, not a frontend video callback.
        metadata = path.with_suffix(".json")
        if metadata.exists():
            self.frame = json.loads(metadata.read_text()).get("frame", 0)

    def screenshot(self, path):
        if not self.video:
            raise RuntimeError("No original video frame yet")
        width, height, pitch, raw = self.video
        rgb = bytearray(width * height * 3)
        for y in range(height):
            for x in range(width):
                if self.pixel_format == 1:
                    b, g, r = raw[y * pitch + x * 4 : y * pitch + x * 4 + 3]
                else:
                    pos = y * pitch + x * 2
                    value = raw[pos] | raw[pos + 1] << 8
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
                pos = (y * width + x) * 3
                rgb[pos : pos + 3] = bytes((r, g, b))
        write_png(Path(path), width, height, rgb)

    def close(self):
        self.lib.retro_unload_game()
        self.lib.retro_deinit()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--core", type=Path, default=host.emulator_core("snes9x"))
    parser.add_argument("--load", type=Path)
    parser.add_argument("--route", type=Path, help="JSON list of {frames,keys} or {capture} steps")
    parser.add_argument("--frames", type=int, default=0)
    parser.add_argument("--keys", default="", help="comma-separated SNES buttons")
    parser.add_argument("--capture", type=Path, default=ROOT / "build/oracle/current")
    args = parser.parse_args()
    oracle = SnesOracle(args.rom, args.core)
    try:
        if args.load:
            oracle.load(args.load)
        if args.route:
            for step in json.loads(args.route.read_text()):
                if "pad" in step:
                    oracle.run_pad(step["pad"])
                elif "frames" in step:
                    oracle.run(step["frames"], step.get("keys", []))
                if "expect" in step:
                    actual = oracle.status()
                    for key, expected in step["expect"].items():
                        if actual.get(key) != expected:
                            raise AssertionError(
                                f"Original baseline {key}: expected {expected}, got {actual.get(key)}"
                            )
                if "capture" in step:
                    oracle.save(ROOT / "build/oracle" / step["capture"])
        oracle.run(args.frames, [key for key in args.keys.split(",") if key])
        if not oracle.video:
            oracle.run(1)
        oracle.save(args.capture)
        print(json.dumps({**oracle.system, **oracle.status()}, indent=2))
    finally:
        oracle.close()


if __name__ == "__main__":
    main()
