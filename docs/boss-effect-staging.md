# Arena display masks and effect staging

The location loader's missing-BG3 branch was absent from `display_seeds` in
`tools/extract_events.py`. C0:6DCF tests location-header byte 2 at F6:0002;
FF sets $01BB. C0:A429 and C0:A44C then mask both screen enables with 13.
The extractor now applies that branch. It changes 146 location display rows;
the generated event data outside that table is identical.

C0:0691–069B saves the field screen masks at $2C66/$2C67 before battle reuses
the field RAM. CD:0F16 checks bit 2 of those saved masks. A graphics effect
waits an additional 15 frames at CD:0F23 only when the arena actually uses
BG3. The native field masks survive combat, so the existing `script_begin`
read of those masks follows the corrected data without a runtime code change.
Maps with BG3 graphics retain their existing masks. Scene 172's display row
is unchanged; no Magus mechanics or staging are modified.

## Original-ROM checks

The ROM-leaf tests execute the graphics-header branch for all 512 locations,
the display packing/masking branch for every screen byte with both values of
$01BB, and the effect wait gate for all 1,024 pairs of five-bit screen masks.
The executed wait operand is 15. These checks read the verified USA ROM;
no ROM patch or live combat-memory write supplies the expected branch.

`boss_opening_compare.py --script-trace` optionally retains track cursors and
the saved arena masks. It adds no work to the cartridge. Source cursor values
remain raw, including pointers the source leaves behind after a track ends;
they are diagnostic data, not an additional parity tolerance.

## Son of the Sun measurement

Times below are relative to each action's own opening. The source recording
is restored unmodified; the native fixture receives its persistent sheets,
settings and seed before battle. Both formations and collision grids match.

| Enemy tech | Event | SNES | Before | Corrected |
| --- | --- | ---: | ---: | ---: |
| A9 | First cursor advance | 38 | 52 | 37 |
| A9 | Damage display | 219 | 232 | 217 |
| A9 | Close | 301 | 313 | 298 |
| 83 | First cursor advance | 37 | 52 | 37 |
| 83 | Damage display | 233 | 248 | 233 |
| 83 | Close | 299 | 313 | 298 |

This removes a false staging wait. It does not clear the encounter timing
gate. The remaining scheduler errors were partly cancelled by that false
wait: the aggregate absolute action-marker difference over 1,900 frames
increases from 117 to 218 for Son of the Sun, 209 to 464 for Giga Gaia and
279 to 462 for Lavos Inner. Giga Gaia's differing-foot count changes from
169 to 230. These remain failing diagnostics. No per-boss delays, relaxed
tolerances or camera alignment changes compensate for them. Guardian,
Heckran, Rust Tyranno, Dragon Tank and Slash retain their previous opening
scores. All eight opening comparisons still fail strict parity.

The original Son of the Sun opening also exposes an earlier scheduling
obligation: after turn-order publication, its first two ATB decrements occur
at offsets 7 and 9 and its first action opens at offset 12. The native
fixture opens its action at offset 2, after only one decrement. An action's
staging duration and this earlier idle/turn scheduling must be diagnosed
separately before changing the shared scheduler.

## Slash route evidence

An isolated controller route starts at (136, 943), with A3=32, walks up 300
frames and talks to object 9. It enters the Lost Souls encounter (2E) at
frame 838, wins at 2,979 and enters unarmed Slash (9D) at 4,418. There are
no faults, late commits or over-budget frames; the peak is 234,609 cycles.
The original post-fight script executes DA. At Slash entry, the followers'
coordinate-centering flags are both zero, matching the source. Their field
positions are (110, 656) and (160, 657), within one pixel of source battle
feet (111, 192) and (160, 193) after subtracting arena Y=464.

This explains the larger follower offsets in the shortcut checkpoint without
changing movement rules or writing centering flags. The route is isolated:
the shared checkpoint still begins at Slash, and no complete matched victory
or timing claim follows from this prelude. Its private cartridge hash is
`c4171acbe63e85ecd880538a66d6aed914f01560c1abdc040286ebce63ac3125`.

## Cartridge and regression scope

The corrected cartridge is SHA-256
`eb300e8177fc7fa5c0f39e967b6270a152d9ec75e9bb545450c9def7bb7684e5`;
its same-source control is
`298c7159c55a8ab168c41c7cfbe38efeae6818362e7285c48afe7b947d150a87`.
Both are 17,446,408 bytes. There is no code growth, persistent RAM growth,
storage format change, additional decompression or scene-entry work.
The linked cartridge table matches all 512 extracted rows; every changed
cartridge byte lies inside that display-mask table (146 bytes).

The retained opening/tech control from the preceding camera correction is
`d4e4ecd66e6f46ed14a8f8dbaf458a713c6fcda969eb58a693b0ada640d4db59`.
The same-source byte control also includes the existing field-pad handling
change, isolating it from the display-data correction. That input change is
preserved and is not part of this correction.

All 40 non-Magus bounded checkpoint fights pass: 129,709 observed frames,
zero avoidable clipping, faults, missed commits or over-budget commits.
Peak cost is 270,982 cycles against the 280,896-cycle frame budget. The two
373-cast tech sweeps pass with zero missed or over-budget commits, peaking
at 267,857 cycles for native allocation and 274,409 under pressure. All 372
distinct traces are identical across allocation modes and against the
control in state, sound, tint, palettes, priorities, tiles and pixels.
The lab's separate sample arena is unaffected by the display-mask change;
the real Son of the Sun replay above measures the corrected wait.

The checkpoint replay passes 663 assertions. All 106 captured PNGs remain
byte-identical to the control. Reports, source disassembly and immutable
cartridges are retained under `build/boss-timing-next/`. Full phase parity
and the missing original encounter routes remain open as described in
[boss phase parity](boss-phase-parity.md).

The standard `python tools/build.py --tests` build passes. Its ARM
cartridge, SHA-256
`412fdd506c610603f871348357a0ffef8114ebea65c53bc6d403592c25128eaf`,
passes 1,245,101 assertions with zero failed suites. The 12 original-ROM
event tests, nine boss reference tests and repository Ruff also pass.
The standard playable `-ReuseAssets` build produces the exact corrected
cartridge hash above. EWRAM remains 259,820 bytes and IWRAM 30,656 bytes.
