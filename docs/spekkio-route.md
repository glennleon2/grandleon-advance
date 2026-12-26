# End of Time and Spekkio controller verification

`tools/checks/spekkio_route_test.py` runs the original Spekkio instructions, three
clockwise laps, magic unlock, optional-practice refusal and control return in
actual mGBA. Its prepared entry is serialized FRAM mounted before boot; live
game state and video are read-only. Every later mutation comes from ordinary
controller input and the original event program.

The route now approaches the left wall trigger at `(30,196)`, inside the source
touch box around its original `(24,208)` foot. That foot lies inside a diagonal
wall and is not itself a legal navigation goal. The lower return also follows
walkable floor rather than targeting the diagonal wall at `(112,256)`.
Settling requires both the first observation and a neutral interval to retain
field control, since interaction setup and its first lock/text visit can
straddle prepared video frames.

The five source trigger counters progress through `[2,1,1,1,1]`,
`[3,2,2,2,2]` and `[0,3,3,3,3]` after the three laps. The sixth local is a
script progress discriminator, not an independent lap counter: intermediate
passes can retain `4`. The final event must set the original magic bits,
teach Crono/Marle/Lucca their first three abilities, advance story `4C` to `4D`,
and return field control. The report retains these observations, dialogue,
navigation and the exact cartridge/emulator identities.
The optional practice prompts98/9A use original C4 operand`0B`: their cursor
lines are absolute source lines2=Yes and3=No. The harness selects3 explicitly
and records each observed selection, including a cursor already moved by the
door approach. Treating No as zero-based index1 could wrap3 back to Yes.

`tools/checks/session_story_route_test.py` extends that fixture from the named End of
Time checkpoint, through arrival, the Old Man, the source doorway, Spekkio's
ritual and return to the End of Time. Source gate scene227 sets global `5B`
bit0 at body offset1364 before the `DD464`/`FF82` handoff to tile `(13,10)`.
The named arrival preset enters at that tile, `(216,175)`, with that flag set,
and executes the original arrival to `(216,191)`. The source camera is seeded
from the entry tile (C0:7506), so an entry at scene227's other exit, the
`E0464` staging tile `(39,39)` = `(632,639)`, left `$1D0A` 280px from the
party; the activation window (C0:A947) then never armed the bridge trigger.

The continuous route also exercises source object24's contact function at
`(408,272)`, which copies the final bridge entrance through original `E5`.
Its short held-Right approach lets the native contact/event update the terrain;
the path planner cannot assume an event's future map edit. Source contact uses
the player's directional feeler for sprite-less active triggers as well as
people. A player-center-only trigger test stops at `(392,263)` and cannot
activate that bridge.

The host now arms positioned visible coordinate objects in its activation
window and includes them in the same original contact scan as loaded people.
It retains the descending object order, party exclusions, removed-object gate
and fixed-point carry. The separate center-radius fallback has been removed.
REA static evidence `ev_fe5b8874a9f9bb062f5b17197f695203b075f5442c23ebb21ce3356c872bed68`
is retained in `build/re/rea-trigger-contact-20261027.json`; the bounded scan
and activation disassembly are static observations, not executed gameplay.
Some linear 16-bit branch decoding remains imperfect in the scan listing.
`tools/checks/test_trigger_contact_rom.py` independently executes the original65816
instructions and passes two suites covering kinds3–7, the center/probe
difference, activation/removal and party gates. Four native world regressions
exercise an undefined trigger beyond a blocked tile and its hidden, dead and
offcamera exclusions. Final cartridge execution belongs to the reports below.

Run after building the current cartridge:

```powershell
python tools/checks/spekkio_route_test.py
python tools/checks/session_story_route_test.py
```

Reports are `build/spekkio-route-test-report.json` and
`build/end-time-story-route-report.json`; both retain failed attempts as well
as successes. Captures are under `build/previews/`. Their `passed` values and
cartridge hashes determine the scope of any claimed result. These are prepared
checkpoint routes, not proof of earned New Game-to-End of Time travel or
physical hardware compatibility.

Both routes pass on the final cartridge
`5a2793b0305f0bf8749d0f04ede54fcb9b34e89a2f623158413d5c823db60286`.
The continuous End of Time route records13 milestones through game frame11304,
with3405 navigation updates. It returns to source scene464 at`(504,271)`,
story`4D`, magic flag`47`, learned counts`[3,3,3]` and ordinary field control,
with its prepared battery image unchanged. Its choice log retains8 observed No
line3 selections across the prompt pages and exit approach; the frequency and
timing of those prompts have not been compared against original SNES execution.
The independent Spekkio fixture reaches the same unlock at frame6142.
`build/previews/end-time-earned-magic.png` shows the returned native party at
the original doorway and was visually inspected.

The shared `FieldNavigator` now obtains `WorldState`, scene and actor offsets
from the exact matching ELF's DWARF through bundled GDB in batch mode. It opens
only that saved ELF and never connects to or executes a debugger target.
`tools/checks/native_layout.py` verifies all native ELF load bytes against the current
cartridge outside the generated GBA header, checks the shared symbol addresses
and binds the resulting offsets to the running cartridge SHA256. The final
`collision_tiles` member uses its actual offset, rather than inferring it from
the next BSS symbol and any linker padding. Both route reports retain ELF,
cartridge and symbol hashes, verified byte count and the complete used layout.
`tools/checks/test_native_layout.py` also requires a one-byte native code mismatch to
refuse the layout. On this host the bundled32-bit GDB needs normal PowerShell
or the same approved unrestricted execution used for the ARM compiler.
