"""Bind read-only GDB/DWARF layout to the actual ARM cartridge and symbols.

Only the matching local ELF is opened. No debugger target is connected, started
or written. Native load bytes and important symbol addresses are checked before
using its structure offsets to inspect mGBA read-only memory mappings.
"""

from __future__ import annotations

import hashlib
import re
import subprocess
from pathlib import Path
import struct
import toolpath  # noqa: F401
import host


def digest(data):
    return hashlib.sha256(data).hexdigest()


class ElfLayout:
    def __init__(self, path):
        self.path = Path(path)
        self.data = self.path.read_bytes()
        if len(self.data) < 52:
            raise ValueError("Truncated native ELF")
        self.header = struct.unpack_from("<16sHHIIIIIHHHHHH", self.data)
        h = self.header
        if h[0][:7] != b"\x7fELF\x01\x01\x01" or h[1:4] != (2, 40, 1):
            raise ValueError("Expected little-endian32-bit ARM executable ELF")
        if h[11] != 40 or not h[12] or h[6] + h[12] * 40 > len(self.data):
            raise ValueError("Invalid native ELF section headers")
        self.rows = [struct.unpack_from("<10I", self.data, h[6] + i * 40) for i in range(h[12])]
        if h[13] >= len(self.rows):
            raise ValueError("Invalid native ELF name table")
        names = self.payload(self.rows[h[13]])
        self.sections = {
            self.string(names, row[0]): self.payload(row) for row in self.rows if row[1] != 8
        }

    @staticmethod
    def string(data, at):
        if not 0 <= at < len(data):
            raise ValueError("Native ELF string offset out of bounds")
        end = data.find(b"\0", at)
        if end < 0:
            raise ValueError("Unterminated native ELF string")
        return data[at:end].decode("utf-8")

    def payload(self, row):
        at, size = row[4:6]
        if at + size > len(self.data):
            raise ValueError("Native ELF section overruns file")
        return self.data[at : at + size]

    def symbols(self):
        result = {}
        for row in self.rows:
            if row[1] != 2:
                continue
            if row[9] != 16 or row[6] >= len(self.rows):
                raise ValueError("Invalid native ELF symbol table")
            names = self.payload(self.rows[row[6]])
            raw = self.payload(row)
            for at in range(0, len(raw), 16):
                name, value, size, info, other, section = struct.unpack_from("<IIIBBH", raw, at)
                if name and section:
                    result[self.string(names, name)] = value
        return result

    def verify_cartridge(self, rom):
        h = self.header
        if h[9] != 32 or not h[10] or h[5] + h[10] * 32 > len(self.data):
            raise ValueError("Invalid native ELF program headers")
        checked = 0
        for i in range(h[10]):
            kind, offset, virtual, physical, size, memory, flags, align = struct.unpack_from(
                "<8I", self.data, h[5] + i * 32
            )
            if kind != 1 or not size:
                continue
            if not 0x08000000 <= physical < 0x0A000000:
                raise ValueError("ELF load segment has no cartridge address")
            at = physical - 0x08000000
            if offset + size > len(self.data) or at + size > len(rom):
                raise ValueError("ELF load segment overruns cartridge")
            # fix_header.py owns the standard logo/title/header range.
            # Every instruction/data byte outside it must match this ELF.
            for lo, hi in ((at, min(at + size, 4)), (max(at, 0xC0), at + size)):
                if lo >= hi:
                    continue
                start = offset + lo - at
                if self.data[start : start + hi - lo] != rom[lo:hi]:
                    raise ValueError(f"Native ELF/cartridge mismatch at segment0x{physical:08x}")
                checked += hi - lo
        if not checked:
            raise ValueError("No native ELF load bytes verified")
        return checked


def field_layout(elf_path, symbol_path, rom_path):
    image = ElfLayout(elf_path)
    rom = Path(rom_path).read_bytes()
    checked = image.verify_cartridge(rom)
    symbols = image.symbols()
    supplied = {
        parts[2]: int(parts[0], 16)
        for line in Path(symbol_path).read_text().splitlines()
        if len(parts := line.split()) == 3
    }
    for name in ("g_world", "g_boot_debug", "ct_opening_scenes"):
        if name not in symbols or supplied.get(name) != symbols[name]:
            raise ValueError(f"Native ELF/symbol mismatch for{name}")
    debugger = host.arm_tool("gdb")
    expression = (
        'printf "CTA_LAYOUT %u %u %u %u %u %u %u %u\\n", '
        "sizeof(WorldState), (unsigned)&((WorldState*)0)->scene, "
        "(unsigned)&((WorldState*)0)->properties, (unsigned)&((WorldState*)0)->collision_tiles, "
        "sizeof(CtOpeningScene), (unsigned)&((CtOpeningScene*)0)->properties, "
        "sizeof(EventActor), (unsigned)&((EventVm*)0)->actors"
    )
    try:
        result = subprocess.run(
            [str(debugger), "-nx", "-batch", "-q", str(image.path), "-ex", expression],
            capture_output=True,
            text=True,
            timeout=30,
            check=True,
        )
    except OSError as error:
        raise RuntimeError(
            "Bundled32-bit GDB cannot launch in this restricted shell; run the route from normal PowerShell or an approved unrestricted command"
        ) from error
    match = re.search(r"^CTA_LAYOUT ((?:[0-9]+\s+){7}[0-9]+)$", result.stdout, re.MULTILINE)
    if not match:
        raise ValueError("Missing native GDB/DWARF layout: " + result.stdout + result.stderr)
    size, scene, properties, collision, scene_size, scene_properties, actor_size, vm_actors = map(
        int, match[1].split()
    )
    if not 0 < scene < properties < collision < size < 0x40000 or collision + 4 != size:
        raise ValueError("Invalid native WorldState DWARF layout")
    if not 0 < scene_properties < scene_size < 1024 or not 0 < actor_size < 1024:
        raise ValueError("Invalid native scene/actor DWARF layout")
    return dict(
        world=dict(
            size=size, fields=dict(scene=scene, properties=properties, collision_tiles=collision)
        ),
        scene=dict(size=scene_size, fields=dict(properties=scene_properties)),
        actors=dict(size=actor_size, vm_offset=vm_actors),
        elf_sha256=digest(image.data),
        rom_sha256=digest(rom),
        symbols_sha256=digest(Path(symbol_path).read_bytes()),
        verified_load_bytes=checked,
    )
