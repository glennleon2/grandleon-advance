"""Build small freestanding ARM programs that check one routine of the game.

A program defines `void test(void)`, which starts in Thumb state with the stack
at the top of IWRAM and never returns. It reports through the words at
0x02000000, below its own variables. Variables start undefined.
"""

from __future__ import annotations

import re
import tempfile
from pathlib import Path

import toolpath  # noqa: F401
import fix_header
from cartridge import BUILD, MACHINE_FLAGS, include_flags, tool

EWRAM_END = 0x02040000
STARTUP = """.syntax unified
.cpu arm7tdmi
.arm
.section .gba_header,"ax",%progbits
.global _start
_start: b boot
.space 188,0
boot: ldr sp,=0x03007e00
ldr r0,=test+1
bx r0
"""
LINK = """MEMORY {{
    ROM (rx) : ORIGIN = 0x08000000, LENGTH = 32M
    RAM (rw) : ORIGIN = {ram:#x}, LENGTH = {size:#x}
}}
SECTIONS {{
    .text : {{
        KEEP(*(.gba_header)) *(.text*) *(.rodata*) *(.iwram*) *(.fast_*)
    }} > ROM
    .bss (NOLOAD) : {{ *(.bss*) *(COMMON) *(.data*) }} > RAM
    /DISCARD/ : {{ *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) }}
}}
"""


def build_program(folder, sources, *, ram=0x02000100, optimize="-Os", warnings=()):
    """Link the sources to folder/test.gba, with test.elf beside it."""
    folder = Path(folder)
    startup, link = folder / "start.s", folder / "link.ld"
    startup.write_text(STARTUP)
    link.write_text(LINK.format(ram=ram, size=EWRAM_END - ram))
    elf, rom = folder / "test.elf", folder / "test.gba"
    tool(
        "gcc",
        "-std=c99",
        *MACHINE_FLAGS,
        optimize,
        *warnings,
        "-ffreestanding",
        "-fno-builtin",
        "-ffunction-sections",
        "-fdata-sections",
        "-nostdlib",
        *include_flags(),
        str(startup),
        *map(str, sources),
        "-T",
        str(link),
        "-Wl,--gc-sections",
        "-lgcc",
        "-o",
        str(elf),
    )
    tool("objcopy", "-O", "binary", str(elf), str(rom))
    fix_header.fix(rom)
    return rom


def constants(*expressions):
    """The compiler's values of constant expressions over the game's types."""
    folder = BUILD / "tests"
    folder.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=folder) as directory:
        source = Path(directory) / "constants.c"
        source.write_text(
            '#include <stddef.h>\n#include "world.h"\n#include "mode_workspace.h"\n'
            f"const unsigned values[] = {{{', '.join(expressions)}, 1}};\n"
        )
        listing = tool(
            "gcc", "-std=c99", *MACHINE_FLAGS, *include_flags(), "-S", str(source), "-o", "-"
        )
    # The trailing 1 keeps an array of zeros from becoming a size without values.
    return [int(value) for value in re.findall(r"\.word\s+(\d+)", listing)][:-1]
