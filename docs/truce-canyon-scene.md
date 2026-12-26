# Truce Canyon: original scene113 evidence and native battle integration

Integration update, October 22, 2026: the native FF80 tunnel, upper-canyon
landing and ordinary movement to the first battle request are implemented and
replayed. The first Blue Imp fight now has native physical ATB combat with
Active/Wait, source AI/counters, restorative items, source stats/rewards/growth
and Cyclone radius targeting. It uses a compact 5x7 battle UI and returns via
the original D8 acknowledgment. Qt debugger and actual-video replays now win
the fight, verify6XP/3TP/36G and walk through the original exit into scene112.
The source investigation below predates
that integration; its original observations remain separate from GBA results.
See [opening coverage](opening-coverage.md) and [battle data](battle-data.md).

All scene IDs in this note are **decimal**, with hexadecimal alongside where
useful. Scene113 is `$0071`, the upper Truce Canyon clearing where Crono first
arrives in 600AD. It is a normal playable field with an encounter and an exit.
It is not a dedicated tunnel or temporary transition map. Belthasar source
comments often use bare hexadecimal scene numbers: a comment about `loc113`
can therefore mean `$0113`/decimal275, a different location.

The Telepod script stages `DD 71 02 08 07` before `FF 80`. Original C0/3B25
immediately writes the staged scene to0100, so the SNES debug location already
reads113 while the special time-travel effect is still running. `FF80` takes
the stack-reset/time-warp route into FD/DA00 and eventually reboots the field
into that destination. The tunnel is a separate display machine, not scene113's
event script. During it, story/global bytes are temporary workspace and must
not be treated as live story progression.

The earlier wording in `telepod-route-notes.md` calling113 the time-passage
destination should be read as the requested field destination after that
effect. The first meaningful scene113 gameplay is the canyon landing below.

## Unmodified original replay

Continued `build/oracle/telepod-route-final.state` using only normal controller
input and waits in `tools/snes_oracle.py`. No ROM patches, WRAM writes, direct
event calls, or position/flag edits were used. The source ROM/core identities
are the same as `telepod-route-notes.md`.

| Original frame | Observation |
| --- | --- |
| 30114 | Scene register already113; time tunnel begins; story64 is temporary |
| 30242 | A small blue spiral is visible on black |
| 30626 | Full-screen blue radial tunnel |
| 30985 | Saved story12, Mother1, Fair flagsB2 restored; field loading |
| 31002 | Crono object2/lead index4 initialized at original fixed(2176,2047), or(136,127.9375) |
| 31022 | Landing/gate cutscene locks controls |
| 31310 | Cutscene finishes; stable free Crono at fixed(2176,2817), or(136,176.0625) |

There are brief load-time control values of1 before the landing cutscene;
waiting for the first nonzero control byte alone is not a reliable completion
check. `build/oracle/canyon-timeline-31310.*` captures the stable completion.
The ordinary no-input continuation then stays free until the player moves.

First exit route, independently played:

1. From the stable landing, walk left toward the west exit. At player tileX<=2,
   the original script locks controls and moves Crono and three Blue Imps into
   battle positions. The initial story flag is clear; this fight precedes the
   only exit.
2. Original opcode `D8 88 10` starts the encounter. Both operands are battle
   flags, not an encounter ID. I used normal A pulses to choose default attacks
   and targets: `(A for2frames, no input30frames)*80` from the captured fight
   was enough to defeat the three enemies and dismiss rewards.
3. In this run, gold increased400→436, experience0→6, HP70→62, level stayed1.
   The script sets global146 bit0, yielding byte01. These are observations from
   this input/RNG state, not substituted fixed rewards or damage rules.
4. After battle, Crono stood at fixed(2048,2288), or(128,143). Holding left128
   frames then waiting150 reached scene112 at fixed(7808,3455), or
   (488,215.9375), facing left.

Retained checkpoints include `canyon-entry-31394.*`,
`canyon-battle-32184.*`, `canyon-combat-34744.*` and `canyon-west-exit.*` under
ignored `build/oracle/`. Scene112 is the larger lower canyon. Its bridge leads
to another encounter with two Blue Imps; this was also played normally, ending
with460G and10 total experience in this run. A complete route through112 to
the world map has not been verified in this investigation.

## Scene and asset records

| Field | Original record |
| --- | --- |
| Scene header address | `360000 + 113*14` |
| Header bytes | `FF 14 0E 1B 64 00 00 00 4E 01 00 00 0F 0D` |
| Script index |334 (`014E`),1926byte body,17 objects |
| Map index |100 (`0064`),16x16 metatiles |
| Camera bounds |(0,0),256x224 pixels |
| BG1/BG2 tileset |20 (`14`) |
| BG3 tileset |14 (`0E`) |
| Palette |27 (`1B`) |
| Header music |FF, preserve current song |
| Only exit |Rectangle(0,112),16x64 → scene112 at(488,215), facing left |

Scene112 uses map99, the same BG1/BG2 tileset20 and palette27, no BG3 tileset,
script333, and a512x512 camera mask. Its parsed exits are:

- East: rectangle(496,176),16x64 →113 at(56,143), facing right.
- South: rectangle(304,496),48x16 → world index1/scene497, at(440,216), facing down.

The south exit establishes the 600AD world-map boundary in source data. It
would require the original600AD world map, terrain properties, entrances,
region music and miniature character graphics in addition to both canyon
fields. That final exit has not been controller-replayed here.

Scene113's actors, in original object order:

| Object | Sprite ID | Role/first-entry requirement |
| --- | --- | --- |
| 0 | None | Main scene program, landing and encounter control |
| 1 |104 | Script/helper actor at(8,16); retain original function dispatch |
| 2..8 |0..6 | Party slots; initial arrival controls object2/Crono |
| 9 |95 | Lower gate half; reused opening asset |
| 10 |94 | Upper gate half; reused opening asset |
| 11 |158 | Small gate interaction graphic; reused opening asset |
| 12..14 |268 | Three Blue Imps, enemy graphics index12 plus256; mandatory new first-entry actor asset |
| 15 |17 | Removed by the initial story branch; needed by other scene branches |
| 16 |422 | Removed by the initial story branch; needed by other scene branches |

For a complete scene, retain all objects and their conditionals. For first
arrival, the required new content is chiefly the canyon maps/tileset/palette
and Blue Imp sprite, stats, battle animation, AI and reward records. Existing
opening0/94/95/158 graphics can be reused. Party3..6 and sprites17/104/422 are
additional extraction requirements for the entire scene's later branches.

The scene selects original text table `$F70000` (file`370000`). Its18 referenced
records areA4..B5, primarily the later Marle/Lucca return and Gate Key
explanation. The initial landing and first battle do not require inventing new
dialogue. Dictionary expansion, character-name substitution, and page controls
should continue using the existing original-text pipeline.

## Runtime requirements

There were no opcode IDs in script334 absent from the opening extraction
manifest when this scene was investigated. At that time `D8` lacked a native
runtime consumer, so adding the map alone stopped at the first mandatory
fight. That consumer is now implemented. Source behavior at C0/3A83, also
described in the reviewed
`build/reference/move.c` and `ct_vm.c`, is a request/acknowledgment protocol:

- If0117 bit0 is set, keep the script parked on D8.
- If0118 bit0 is set, clear the acknowledgment and advance by3bytes.
- Otherwise write operand1 to2989, operand2 to2A1F, set0117 bits0 and5,
  clear player control011F, and park on D8.

The field's battle service owns transitions, player/enemy formation, ATB,
commands and targeting, attack/defense/damage, AI, defeat/victory, rewards,
party HP/MP persistence, cleanup, and the acknowledgment. Hardcoding success
or marking an encounter complete would not reproduce this scene.

The existing iris/palette machinery applies to the canyon gate too:
`FF 90 87 67 20` opens at(135,103), target32, followed by `FF91` close. Objects9
and10 are the original gate halves at(136,96), behind the field. Palette blobs
match the Telepod gate; rotation uses `88 20 1E 06`, interval6. Scripted Crono
floating/falling poses and movement run through his original action/frame
data and per-function priorities. Camera framing must keep the gate and
landing visible within the160pixel display.

The standalone `FF80` tunnel required its original graphics, palette/raster
animation, progression, music timing, saved global state and field reentry.
Those are now implemented; separate actual-video comparisons match the two
checked original tunnel stages. The original effect is visibly a growing blue spiral and
full-screen radial tunnel, not just a fade. The base `FF80..83` family lives
at FD/DA00, DA5F, DABE and DB1D. Pinned primary references are
[the gate-warp dossier](https://github.com/TemplarServant/BelthasarProject/blob/9dcdf6261fa1b85ad282bfa82222350008633032/disasm/notes/gate_warp_fd_family.md)
and [native seq_gwarp.c](https://github.com/TemplarServant/BelthasarProject/blob/9dcdf6261fa1b85ad282bfa82222350008633032/src/seq_gwarp.c).
The reviewed repository now has a native C implementation and `seq_pic.c`
compositor; its earlier translated-program implementation is historical.
Its correctness claims should still be checked against the local SNES baseline
before adapting it to the GBA's memory budget and display hardware.

The source effect's graphics are mostly procedural, rather than a new set of
compressed art assets:

- Mode7 character n is an8x8 tile filled with color n. Its128x128 map is built
  from the original F800 sign-magnitude sine table and column offsets.
- A65ray pattern is generated into8KiB of4bpp OBJ graphics. The original
  placement table FD:DDB5 arranges16 large64x64 sprites around the screen.
- Setup reads the small ROM tables FD:DD96, DDF5, DDB5, ED79, ED81, F001, F081,
  F101, F181 and C0:F800. F181 is32words/64bytes, not32bytes.
- Per-scanline affine state and windows come from original multiply/divide
  calculations. The OBJ blue palette ring rotates by two words per frame;
  BG red/green components use the sine and amplitude tables.
- Original story flags are saved before the effect uses7F0000 as scratch, then
  restored before the field reboots into the staged destination.

The native reference preserves112 setup frames before its poll frame and the
original NMI loop: FF80/83 end at counter02FF (767), FF81 at00FF (255), and FF82
at009F (159). Full stage durations are880/368/272/880 frames respectively,
plus the event opcode's fade and destination load. The initial Telepod branch
usesFF80. These source timings informed the native affine-BG/OBJ renderer;
its profiling and source-pixel comparisons are recorded separately in the
coverage and gate-warp design documents.

The initial Telepod branch is exactly `DD 71 02 08 07 / FF80`; there is noEA37
between those operations. The warp itself does not access the SPC sound ports,
so the current music continues through it. Relevant scene113 audio requests
include `E870` around gate opening/closing, `E8FF` on initialization,
`EB08FF` preceding D8, and `EA21` after the initial battle. Later scene branches
also requestEA1B and other SFX. The current music extraction already includes
all83 original sequences and512 scene-song records. The native host selects
battle song45 unless the encounter keeps field music; the original post-D8
EA21 executes after victory. Sound effects remain pending.

The investigation's original milestone was the tunnel and canyon landing,
then a real Blue Imp battle, then both canyon maps and the 600 A.D. world.
The tunnel, native first encounter and physical transition into the lower
canyon now pass both mGBA controller replays. Full lower-canyon traversal and
its later encounters remain a separate acceptance gate.
The 600 A.D. overworld still needs its own assets and travel coverage.

Full combat remains incomplete: elemental/resistance handling, status timers
and extra effects, additional AI instructions, double/triple-tech execution,
weapon overlays and source-exact attack animations remain. Gato's AI is parsed,
but no complete Gato fight is claimed verified. The original research run in
this note changed no runtime files or ROMs; the integration update describes
later work rather than extending that historical claim.
