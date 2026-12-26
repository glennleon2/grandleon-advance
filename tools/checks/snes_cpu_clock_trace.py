"""Capture original battle CPU clocks without adding instructions to the SNES ROM.

A process-local hook in the pinned Windows x64 SNES9x interpreter records the
emulated PC, scanline, master cycles and registers at selected ROM boundaries.
The hook preserves native registers/flags and replays the displaced dispatch
instructions. Every capture runs an uninstrumented control and requires equal
WRAM, video, emulated registers/clocks and final serialized machine state.
Neither the original ROM nor the core DLL file is edited. No GBA code changes.
"""

from __future__ import annotations

import argparse
import ctypes as C
import hashlib
import json
import os
import struct
from pathlib import Path

import toolpath  # noqa: F401
from roms import snes_rom
from snes_oracle import TESTED_CORE_SHA256, SnesOracle

DISPATCH_RVA = 0x2FD33
DISPATCH_INSTRUCTIONS = bytes.fromhex("83c20166895510")
TRACE_POINTS = [
    0xC1007E,
    0xC140A6,
    0xC140B0,
    0xC140B6,
    0xC140B9,
    0xC140BD,
    0xC140C1,
    0xC140C4,
    0xC140C8,
    0xC140CB,
    0xC1109D,
    0xC110BD,
    0xC18120,
    0xC182A2,
    0xCD11E4,
    0xCD0FED,
    0xCD1000,
    0xD1E77C,
    0xD1E898,
    0xD1FE97,
    0xD1FEF3,
    0xC1423A,
    0xC14283,
    0xC11C4A,
    0xC1430A,
    0xCD1609,
    0xCFEFAF,
    0xCFEFED,
    0xCFF978,
    0xC14833,
    0xC14841,
    0xC1485B,
    0xC14864,
    0xC1488D,
    0xC14943,
    0xC14BBE,
    0xCD3E75,
    0xCD3ED2,
    0xCD1368,
    0xCD133D,
    0xCD1367,
    0xCD1323,
    0xCD1314,
    0xCD3E3B,
    0xCD0D28,
    0xCD0EBD,
    0xCD0D33,
]


def windows_api():
    if os.name != "nt" or C.sizeof(C.c_void_p) != 8:
        raise RuntimeError("CPU clock tracing requires Windows x64")
    kernel = C.WinDLL("kernel32", use_last_error=True)
    kernel.VirtualAlloc.argtypes = [C.c_void_p, C.c_size_t, C.c_uint32, C.c_uint32]
    kernel.VirtualAlloc.restype = C.c_void_p
    kernel.VirtualProtect.argtypes = [
        C.c_void_p,
        C.c_size_t,
        C.c_uint32,
        C.POINTER(C.c_uint32),
    ]
    kernel.VirtualProtect.restype = C.c_int
    kernel.VirtualFree.argtypes = [C.c_void_p, C.c_size_t, C.c_uint32]
    kernel.VirtualFree.restype = C.c_int
    kernel.GetCurrentProcess.restype = C.c_void_p
    kernel.FlushInstructionCache.argtypes = [C.c_void_p, C.c_void_p, C.c_size_t]
    return kernel


class SnesCpuClockTrace:
    """Own a reversible hook in this process's pinned interpreter instance.

    The displaced ADD/MOV update the emulated PC; the original indirect call
    remains in place. The recorder saves native RFLAGS, RAX, R10 and R11,
    reads emulated state into a separate host buffer, restores those registers,
    replays the displaced instructions, then returns to that original call.
    """

    def __init__(self, oracle, *, sheet_work=False):
        self.kernel = windows_api()
        if hashlib.sha256(oracle.core_path.read_bytes()).hexdigest() != TESTED_CORE_SHA256:
            raise ValueError("Clock trace requires the pinned SNES9x core")
        self.oracle = oracle
        self.hook = oracle.lib._handle + DISPATCH_RVA
        if C.string_at(self.hook, 7) != DISPATCH_INSTRUCTIONS:
            raise ValueError("Unexpected opcode-dispatch instructions")
        self.filter = C.create_string_buffer(1 << 24)
        for pc in TRACE_POINTS:
            self.filter[pc] = b"\x01"
        self.sheet_work = sheet_work
        self.stride = 1024 if sheet_work else 64
        self.limit = 65536 if sheet_work else 262144
        self.log = C.create_string_buffer(16 + self.limit * self.stride)
        if sheet_work:
            for pc in range(0xCD1368, 0xCD15D5):
                self.filter[pc] = b"\x01"
        self.last = 0
        self.code = None
        for delta in range(0x1000000, 0x70000000, 0x1000000):
            self.code = self.kernel.VirtualAlloc(
                C.c_void_p((oracle.lib._handle + delta) & ~0xFFFF), 4096, 0x3000, 0x40
            )
            if self.code:
                break
        if not self.code:
            raise OSError(C.get_last_error(), "No nearby trace page")
        code = bytearray.fromhex("9c50415241530fb64512c1e0106689d049ba") + struct.pack(
            "<Q", C.addressof(self.filter)
        )
        code += bytes.fromhex("41803c02000f84")
        skip = len(code)
        code += bytes(4)
        code += (
            bytes.fromhex("49bb")
            + struct.pack("<Q", C.addressof(self.log))
            + bytes.fromhex("458b134181fa")
            + struct.pack("<I", self.limit)
        )
        code += bytes.fromhex("0f83")
        full = len(code)
        code += bytes(4)
        code += bytes.fromhex(
            "41ff0349c1e2064f8d5c13104189130fb64512418843028b4304418943048b430c418943088b034189430c49ba"
        ) + struct.pack("<Q", oracle.lib.retro_get_memory_data(2))
        code += bytes.fromhex(
            "418b427c41894310418b425041894314418b425441894318418b829c0000004189431c"
        )
        # Copy emulated registers and the selected animation configuration.
        # These host instructions do not charge the emulated CPU clock.
        code += bytes.fromhex("488b450049894320488b450849894328")
        code += bytes.fromhex("498b827798000049894330498b827f98000049894338")
        if sheet_work:
            # Pinned SDMA[8] layout: 22 native bytes per channel. The source
            # changes channel 7 between HDMA and queued VRAM uploads, so an
            # end-of-refresh snapshot cannot describe a running sheet build.
            code += bytes.fromhex("49ba") + struct.pack("<Q", oracle.lib._handle + 0x516BC0)
            for offset in range(0, 176, 8):
                code += bytes.fromhex("498b82") + struct.pack("<I", offset)
                code += bytes.fromhex("498983") + struct.pack("<I", 64 + offset)
            code += bytes.fromhex("49ba") + struct.pack(
                "<Q", oracle.lib.retro_get_memory_data(2) + 0xC800
            )
            for offset in range(0, 768, 8):
                code += bytes.fromhex("498b82") + struct.pack("<I", offset)
                code += bytes.fromhex("498983") + struct.pack("<I", 240 + offset)
            # Record addressing uses a power-of-two stride.
            marker = bytes.fromhex("49c1e206")
            address = code.index(marker)
            code[address + 3] = 10
        end = len(code)
        struct.pack_into("<i", code, skip, end - skip - 4)
        struct.pack_into("<i", code, full, end - full - 4)
        code += bytes.fromhex("415b415a589d") + DISPATCH_INSTRUCTIONS + b"\xe9"
        code += struct.pack("<i", self.hook + 7 - (self.code + len(code) + 4))
        C.memmove(self.code, bytes(code), len(code))
        self.kernel.FlushInstructionCache(self.kernel.GetCurrentProcess(), self.code, len(code))
        self.stub_sha256 = hashlib.sha256(code).hexdigest()
        self.write(b"\xe9" + struct.pack("<i", self.code - self.hook - 5) + b"\x90\x90")

    def write(self, raw):
        old = C.c_uint32()
        if not self.kernel.VirtualProtect(self.hook, 7, 0x40, C.byref(old)):
            raise C.WinError(C.get_last_error())
        C.memmove(self.hook, raw, 7)
        if not self.kernel.VirtualProtect(self.hook, 7, old.value, C.byref(old)):
            raise C.WinError(C.get_last_error())
        self.kernel.FlushInstructionCache(self.kernel.GetCurrentProcess(), self.hook, 7)

    def read(self, frame):
        count = C.c_uint32.from_buffer(self.log).value
        if count >= self.limit:
            raise OverflowError("SnesCpuClockTrace buffer full")
        result = []
        for index in range(self.last, count):
            offset = 16 + index * self.stride
            pc, cycles, scanline, flags, clock, packet_low, packet_high, wait = struct.unpack_from(
                "<8I", self.log, offset
            )
            registers = bytes(self.log[offset + 32 : offset + 48])
            config = bytes(self.log[offset + 48 : offset + 64])
            result.append(
                dict(
                    frame=frame,
                    pc=pc,
                    cycles=cycles,
                    scanline=scanline,
                    cpu_flags=flags,
                    nmi_clock=clock & 0xFFFF,
                    wait_latch=(wait >> 16) & 255,
                    processor_flags=int.from_bytes(registers[2:4], "little"),
                    direct_page=int.from_bytes(registers[6:8], "little"),
                    accumulator=int.from_bytes(registers[4:6], "little"),
                    x=int.from_bytes(registers[10:12], "little"),
                    y=int.from_bytes(registers[12:14], "little"),
                    transfer_bytes=(packet_low >> 24) | ((packet_high & 255) << 8),
                    sheets=[config[3], config[4]],
                    effect=config[5],
                )
            )
            if self.sheet_work and pc == 0xCD1368:
                result[-1]["sheet_hardware"] = dict(
                    dma=bytes(self.log[offset + 64 : offset + 240]).hex(),
                    descriptors=bytes(self.log[offset + 240 : offset + 1008]).hex(),
                )
        self.last = count
        if self.sheet_work:
            C.c_uint32.from_buffer(self.log).value = 0
            self.last = 0
        return result

    def close(self):
        if self.code is not None:
            self.write(DISPATCH_INSTRUCTIONS)
            if not self.kernel.VirtualFree(self.code, 0, 0x8000):
                raise C.WinError(C.get_last_error())
            self.code = None


def digest(data):
    return hashlib.sha256(data).hexdigest()


def capture(reference, frames, instrument, *, start=0, sheet_work=False):
    oracle = SnesOracle(snes_rom())
    trace = None
    rows = []
    events = []
    try:
        oracle.load(reference)
        oracle.run(start)
        if instrument:
            trace = SnesCpuClockTrace(oracle, sheet_work=sheet_work)
        for frame in range(start, start + frames):
            oracle.run(1)
            rows.append(
                dict(
                    wram=digest(oracle.wram()),
                    picture=digest(oracle.video[3]),
                    cpu=C.string_at(
                        C.c_uint64.from_address(oracle.lib._handle + 0x36A280).value, 16
                    ).hex(),
                    registers=C.string_at(
                        C.c_uint64.from_address(oracle.lib._handle + 0x36A4D0).value, 20
                    ).hex(),
                )
            )
            if trace is not None:
                events.extend(trace.read(frame))
        machine = C.create_string_buffer(oracle.lib.retro_serialize_size())
        if not oracle.lib.retro_serialize(machine, len(machine)):
            raise RuntimeError("Could not serialize the final source machine")
        return dict(
            rows=rows,
            events=events,
            machine_sha256=digest(machine.raw),
            system=oracle.system,
            stub_sha256=trace.stub_sha256 if trace else None,
        )
    finally:
        try:
            if trace is not None:
                trace.close()
        finally:
            oracle.close()


def compare(reference, frames, *, start=0, sheet_work=False):
    control = capture(reference, frames, False, start=start)
    traced = capture(reference, frames, True, start=start, sheet_work=sheet_work)
    differences = [
        frame
        for frame, (left, right) in enumerate(zip(control["rows"], traced["rows"]))
        if left != right
    ]
    machine_matches = control["machine_sha256"] == traced["machine_sha256"]
    return dict(
        reference=str(reference.resolve()),
        source_state_sha256=digest(reference.read_bytes()),
        frames=frames,
        start=start,
        sheet_work=sheet_work,
        core_sha256=TESTED_CORE_SHA256,
        system=traced["system"],
        source_rom_patched=False,
        source_core_file_patched=False,
        process_local_dispatch_hook=True,
        stub_sha256=traced["stub_sha256"],
        differing_frames=differences,
        final_machine_state_identical=machine_matches,
        passed=not differences and machine_matches,
        control_recording_sha256=digest(json.dumps(control["rows"], sort_keys=True).encode()),
        traced_recording_sha256=digest(json.dumps(traced["rows"], sort_keys=True).encode()),
        control_machine_sha256=control["machine_sha256"],
        traced_machine_sha256=traced["machine_sha256"],
        events=traced["events"],
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference", required=True, type=Path)
    parser.add_argument("--frames", type=int, default=1000)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--start", type=int, default=0)
    parser.add_argument("--sheet-work", action="store_true")
    args = parser.parse_args()
    if args.frames < 1:
        parser.error("--frames must be positive")
    if args.start < 0:
        parser.error("--start must be nonnegative")
    report = compare(args.reference, args.frames, start=args.start, sheet_work=args.sheet_work)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(
            dict(
                passed=report["passed"],
                frames=args.frames,
                events=len(report["events"]),
                differences=report["differing_frames"][:10],
                final_machine_state_identical=report["final_machine_state_identical"],
            )
        )
    )
    return int(not report["passed"])


if __name__ == "__main__":
    raise SystemExit(main())
