# Portable build and debugger tools

`python tools/setup_toolchain.py` fetches the tools for the system it runs on.
Setup installs nothing globally and does not change `PATH`, the registry or
system settings. Archives are kept in `tools/downloads/` and unpacked into
`tools/`, after their SHA-256 is checked. `--verify` downloads nothing and only
reports what is missing.

| Package | Systems | SHA-256 of the archive |
| --- | --- | --- |
| Arm GNU Toolchain 14.2.Rel1 | Windows, i686 build | `6facb152ce431ba9a4517e939ea46f057380f8f1e56b62e8712b3f3b87d994e1` |
| | Linux x86-64 | `62a63b981fe391a9cbad7ef51b17e49aeaa3e7b0d029b36ca1e9c3b2a9b78823` |
| | Linux Arm64 | `87330bab085dd8749d4ed0ad633674b9dc48b237b61069e3b481abd364d0a684` |
| | macOS Intel | `2d9e717dd4f7751d18936ae1365d25916534105ebcb7583039eff1092b824505` |
| | macOS Apple silicon | `c7c78ffab9bebfce91d99d3c24da6bf4b81c01e16cf551eb2ff9f25b9e0a3818` |
| mGBA 0.10.5 | Windows x64 | `b497a57c7d9093834dadc64f33a90f7c411439c21fdb8a0143255a45ea37563a` |

The compiler hashes are the ones Arm publishes beside its archives. The emulator
hash was recorded from the
[official release](https://github.com/mgba-emu/mgba/releases/tag/0.10.5), which
publishes none. On Linux and macOS, mGBA is installed from the system's own
packages; only playing the cartridge and the checks that use its debugger need it.

Setup also fetches the Snes9x and mGBA libretro cores used by the extraction and
the tests, and the source of MobiclipDecoder, which decodes the DS movies. The
cores are published only as the newest build, so a build other than the tested
one is accepted with a note.

`tools/host.py` holds everything that differs between systems: program and core
file names, file locks, and the C# compiler and runtime.

GCC 14 retains the ARM7TDMI target needed by the GBA. Build flags select `-mcpu=arm7tdmi`, and the project supplies startup code, a linker map, and cartridge header handling. No SNES or GBA BIOS download is needed; mGBA supplies its built-in BIOS replacement.

## Play and debug

The launcher script and the hidden-window startup below are for Windows.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/run-emulator.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/run-emulator.ps1 -Debug
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/run-emulator.ps1 -Rom build/tests/core-tests.gba -Gdb -Headless
```

`-Gdb` and `-Debug` are aliases. They launch the Qt frontend with software rendering, paused at boot, listening for GDB on `127.0.0.1:2345`. `-Headless` uses Windows hidden-window startup; it requires `-Gdb`. Keep one debugger instance open at a time. Stop the process when finished to release port 2345.

The official Windows SDL executable advertises `-g` but did not open a debugger listener in the local tests. Its `-d` command-line debugger option is not compiled into this release. The Qt executable successfully answered the GDB remote protocol, read CPU registers, and read external RAM using hidden-window startup. Qt's `offscreen` platform and SDL dummy video did not provide a working debugger here, so the launcher uses the standard Qt Windows platform.

The portable directory contains `portable.ini`, and the launcher sets that directory as the working directory to keep emulator configuration local. The default keyboard mapping is: A = X, B = Z, L = A, R = S, Start = Enter, Select = Backspace, and the arrow keys move.

Use the included GDB for interactive source-level debugging:

```powershell
& tools/bin/arm-none-eabi-gdb.exe "build/Grandleon Advance (USA).elf"
```

Then enter:

```text
target remote 127.0.0.1:2345
break debug_frame
continue
info registers
x/32wx 0x02000000
x/8hx 0x04000000
disassemble /r debug_frame
```

The ELF supplies symbols and source locations. Debugger memory reads and writes operate on emulated GBA memory. Breakpoints, CPU stepping, watchpoints, and disassembly allow investigating state changes instead of inferring them from the display alone. To inspect without a GDB client, use the Qt frontend's memory and register viewers.

| GBA region | Address | Capacity |
| --- | --- | --- |
| External work RAM | `0x02000000` | 256 KiB |
| Internal work RAM | `0x03000000` | 32 KiB |
| I/O registers | `0x04000000` | 1 KiB |
| Palette RAM | `0x05000000` | 1 KiB |
| Video RAM | `0x06000000` | 96 KiB |
| Object attributes | `0x07000000` | 1 KiB |
| Cartridge ROM | `0x08000000` | up to 32 MiB in this address window |

The project reserves the first 128 bytes of external RAM for the `g_debug` mailbox. The generated ELF and debugger harness define its exact fields. The single playable output is `build/Grandleon Advance (USA).gba`. Hardware self-tests live separately at `build/tests/core-tests.gba`, without requiring game assets. Symbols and reports remain in `build/`. Close the playable ROM in an emulator before rebuilding it; builds do not create alternate playable copies when an output is locked.
