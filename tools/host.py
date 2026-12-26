"""What differs between Windows, Linux and macOS for the build and its checks."""

from __future__ import annotations

import os
import platform
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WINDOWS = os.name == "nt"
MACOS = sys.platform == "darwin"
SYSTEM = "windows" if WINDOWS else "macos" if MACOS else "linux"
MACHINE = "arm64" if platform.machine().lower() in ("arm64", "aarch64") else "x86_64"
SETUP = "Run python tools/setup_toolchain.py first."
CSC = Path("C:/Windows/Microsoft.NET/Framework64/v4.0.30319/csc.exe")

if WINDOWS:
    import msvcrt
else:
    import fcntl


def arm_tool(name: str) -> Path:
    """One program of the Arm GNU Toolchain."""
    return ROOT / f"tools/bin/arm-none-eabi-{name}{'.exe' if WINDOWS else ''}"


def emulator_core(name: str) -> Path:
    """A libretro core, `mgba` or `snes9x`."""
    suffix = ".dll" if WINDOWS else ".dylib" if MACOS else ".so"
    return ROOT / f"tools/oracle/{name}_libretro{suffix}"


def emulator() -> Path:
    """The mGBA program: the one setup unpacks on Windows, elsewhere the installed one."""
    if WINDOWS:
        return ROOT / "tools/mGBA-0.10.5-win64/mGBA.exe"
    installed = shutil.which("mgba-qt") or shutil.which("mGBA")
    return Path(installed or "/Applications/mGBA.app/Contents/MacOS/mGBA")


def lock(handle) -> None:
    """Take the lock of an open file, or raise OSError when another process holds it."""
    if WINDOWS:
        handle.seek(0)
        msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
    else:
        fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)


def unlock(handle) -> None:
    if WINDOWS:
        handle.seek(0)
        msvcrt.locking(handle.fileno(), msvcrt.LK_UNLCK, 1)
    else:
        fcntl.flock(handle, fcntl.LOCK_UN)


def compile_csharp(program: Path, *arguments) -> None:
    """Build a C# program with .NET Framework's compiler on Windows and Mono's elsewhere."""
    compiler = str(CSC) if WINDOWS else shutil.which("mcs")
    if not compiler or not Path(compiler).exists():
        raise SystemExit(f"No C# compiler: install {'.NET Framework 4.8' if WINDOWS else 'Mono'}.")
    program.parent.mkdir(parents=True, exist_ok=True)
    # Mono's compiler reads options with a dash everywhere; both accept them.
    options = ["-nologo", "-optimize+", "-target:exe", f"-out:{program}"]
    subprocess.run([compiler, *options, *map(str, arguments)], check=True)


def csharp_command(program: Path) -> list[str]:
    """The start of a command line that runs a program built by compile_csharp."""
    return [str(program)] if WINDOWS else ["mono", str(program)]
