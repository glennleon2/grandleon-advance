# R-Series encounter evidence

The `boss-r-series` checkpoint enters the powered Factory lab and follows its
ordinary shutters, stairs and Robo scene. The original scene removes Robo
before combat; all six enemy seats contain enemy F8. This extends the runtime
catalog to 41 non-Magus checkpoints. It does not certify complete phase parity.

## Original entry

Scene 235 object 10 function 1 sets global `$1ED = 1` and story `$3F`.
Its elevator object 9 sets `$58` bit 4 and returns to scene 230 at `(424,960)`.
The checkpoint supplies those persistent conditions, party Crono/Lucca/Robo,
then drives the original field events with controller input. Walking is split
into eight-frame pieces with neutral frames to retain follower history.
There are 214 recipe steps; no battle HP, AI, actor positions or event cursors
are written during the approach or fight.

The existing `battle-r-series.ctm` ends in scene 229 at story `$3C` without
reaching this encounter. Its filename is not evidence of a source victory.
`tools/checks/r_series_source_reference.py` instead creates an explicitly prepared
original SRAM fixture before boot. It preserves original character resources,
inventory and other save files, updates only the entry/party conditions and
original checksum, then uses ordinary input through the unmodified USA ROM.
The ROM save-record table at FF:FA7B identifies the packed offsets. Capture
records retain the seed, battery, movie, ROM and core hashes, with no post-boot
memory writes or ROM patches.

The prepared opening comparison seeds the native system bytes once from the
earlier three-person field state. Repeatedly importing the later two-person
battle state would bypass the Robo event's party transition. This optional
entry seed is validated against the source ROM/core and recorded WRAM hash;
existing comparison fixtures keep their previous behavior.

## Observed behavior and limits

`build/boss-roster-expansion/reference/prepared-reference.json` records the
six original robots. The 1,900-frame native comparison matches their formation,
collision grid, turn order, first movement at frame 68 and first six
actor/command/tech identities. Its diagnostic report retains 444 frames with
feet differences over one pixel after frame 341, and an aggregate timing delta
of 122 across action edges, with a maximum edge delta of 12 frames. These
numbers are not a claim of exact timing parity. Incidental CPU scheduling
differences follow DIV-008; movement programs and scripted waits remain intact.

The native victory replay uses attacks and eight Potions. It observes robot
counts `6,5,4,3,2,1,0`, victory, then story `$42` and free field control in
scene 498. It does not establish the later Robo repair or End of Time route.
On the integrated cartridge, peak measured work plus IRQ cost is 250,244
cycles, below the 280,896-cycle display budget, with a maximum display commit
gap of one. The separate 3,600-frame runtime sample reports no script faults,
late commits, budget overruns or avoidable clipping.

Run `python tools/checks/r_series_route_test.py` against the built cartridge to repeat
the controller-only victory and post-battle checks. `--rom` selects another
cartridge with matching ELF/symbol files; `--out` retains its identity, robot
counts, healing inputs, cost maxima and final field picture.

The same-source control has 106 checkpoint pictures. Of these, 104 are
pixel-identical; two differ only in the menu count's six-by-eight pixel cell
because the catalog grew from 102 to 103. One new R-Series picture is added.
The recipe adds 1,696 cartridge bytes and no RAM allocation. Both builds
include the same movie, menu and renderer sources.

Matched complete original combat, victory choreography and condition/reaction
coverage remain open. The native victory and prepared opening must not be
promoted to full phase-by-phase SNES certification.
