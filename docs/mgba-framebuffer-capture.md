# Actual mGBA framebuffer capture

Source audit on2026-10-21, pinned to upstream mGBA0.10.5. These findings are
capability checks, not evidence that a new capture runner has been executed.

The stock GDB stub cannot export its host framebuffer. Its q-packet dispatcher
has no Rcmd/monitor arm, and unknown queries return an empty response. Bus-memory
reads cannot access the renderer's host buffer. See
[gdb-stub.c](https://github.com/mgba-emu/mgba/blob/0.10.5/src/debugger/gdb-stub.c#L489).

Qt supports F12 screenshots, and Lua supports `emu:screenshot(path)`, backed by
the core's `getPixels` result. However, Qt0.10.5 creates its scripting controller
only from the Tools menu action. Neither its common nor frontend command-line
parser loads scripts; the saved recent-script list is an MRU menu. Without native
UI access, the existing hidden Qt/GDB session has no supported screenshot command.
See [Window.cpp](https://github.com/mgba-emu/mgba/blob/0.10.5/src/platform/qt/Window.cpp#L623),
[ConfigController.cpp](https://github.com/mgba-emu/mgba/blob/0.10.5/src/platform/qt/ConfigController.cpp#L17),
[scripting API](https://mgba.io/docs/scripting.html), and
[core screenshot implementation](https://github.com/mgba-emu/mgba/blob/0.10.5/src/core/core.c#L351).

An mGBA libretro DLL provides a practical headless alternative. `retro_run`
executes a core frame and supplies its real output buffer to the registered
video callback. Copy pixels before that callback returns, honor its byte pitch
and negotiated pixel format, and encode the240x160 GBA image. This exercises
mGBA's renderer, independently of the project's Python VRAM compositor.

The0.10.5 `retro_get_memory_data` function does not expose system RAM. Instead,
retain the memory descriptors delivered through `SET_MEMORY_MAPS`, copying their
structures during the callback. They expose IWRAM, EWRAM, VRAM, palette, OAM and
I/O for state assertions and debug-mailbox reads. Controller input remains normal
libretro input. A runner should record the DLL's hash/version and the ROM's
launch hash. A current buildbot DLL may differ from the audited0.10.5 release.
See [libretro integration](https://github.com/mgba-emu/mgba/blob/0.10.5/src/platform/libretro/libretro.c#L574).

No executables or DLLs were downloaded, built or launched for this audit, and no
ROM or runtime code was changed.
