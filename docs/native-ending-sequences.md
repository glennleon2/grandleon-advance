# Native C3 ending logic

`ending_sequence.c` adapts the pinned BelthasarProject ending and Day of Lavos
state machines to the shared native C3 interpreter. It borrows one64KiB source
arena and a caller-owned6-byte stage record. It compiles as Thumb code in ROM;
the focused object has no data/BSS allocation. No original CPU or PPU emulator
is part of the cartridge runtime.

The module recognizes source entry7 (`FF07`) and10/11/14/15
(`FF2A/2B/2E/2F`). This is logic coverage, not general ending playability.
The native host admits only entries with concrete GBA display consumers.
Every missing call, task, hook, resource or display consumer records a fault;
`logic_only` is an explicit option for bounded tests.

Entry7 retains the original palette records, the per-component6439 fade,
24 sparkle records and their source RNG, original64CA text/OAM composition,
sound request3A, the wait for a button,81:40 fade request and128-frame reset
counter. It resets; it does not record game completion or unlock New Game+.
The native display uses the original planet, fonts, sparkles and palettes on
GBA background/OBJ layers. Source BG1/OBJ color addition needs its own native
presentation comparison; an ordinary foreground OBJ overlay is not claimed
pixel-equivalent to that color math.

The other ending logic retains page registers, original script and song-marker
waits, staff-credit paging, the rolling final text, palette services, star and
orbit arithmetic, task/hook replacement, source END and reset behavior. Their
world/planet pictures still need concrete GBA consumers before the host can
admit those stages. In particular, the music markers must come from the native
sequencer; a test-supplied marker is not a playback result.

The playable cartridge also carries source-oracle display streams for FF2A,
FF2B, FF2D, FF2E and FF2F. These use the stream player described in
[Event service registry](event-services.md). The native ending state machine
above still lacks the full display callbacks for those selectors.

The original overlay table was read from FE:0003's decompressed program:
entry3/4/6 use671F/53BB/78DD and are separate families; entries12/13 use8E95/8EA8
and are also outside this ending dispatcher. Sharing an overlay does not make
those entries implemented.

## Verification

`tools/checks/test_ending_sequence_rom.py` executes original instructions in isolated
scratch RAM. It checks6439's color steps and frame mask,25 signed33D6 products,
the original loss/button/fade/reset boundary and exact128 decrements, and real
0DBC/64CA OAM positions. Audio uploads are explicit mailbox boundaries in that
leaf harness; no live game or save is patched.

`tests/test_ending_sequence.c` exercises corresponding native arithmetic,
original07 scripts through the button/reset handoff, explicit missing-display
failure, and2B END versus2E/2F reset behavior. Its later-ending scenarios use
synthetic song markers and explicitly exclude presentation. It reuses the
completed world fixture rather than allocating a second64KiB buffer.

Source C3:08FD commits HDMA/brightness after hooks and before INC08/tasks;
C3:0927 applies paused half-brightness after the current pad edge. The native
core exposes both commit points to keep palette and brightness consumers from
reading the next frame's task results. Original instructions and bytes are
retained in `build/re/rea-c3-nmi-commit-20261029.json`, Evidence
`ev_6a116f68105ee1ec0d4ff9249ecc07819f5b7c99782816be0b25d9a54171fef2`.
This instruction evidence is separate from final-cartridge video/performance
verification.
