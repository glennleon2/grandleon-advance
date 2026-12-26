# Original Telepod baseline and window effect

`data/telepod-oracle-route.json` is an ordinary SNES controller replay from
`build/oracle/route-telepod-show.state`. It uses the verified USA ROM and the
project's pinned SNES9x libretro core through `tools/snes_oracle.py`. The replay
was run independently from that state, passed every expected checkpoint, and
reached scene113 at frame30114. No ROM patches, WRAM writes, position writes,
story-flag writes, or direct event activation were used.

```powershell
python tools/snes_oracle.py --load build/oracle/route-telepod-show.state --route data/telepod-oracle-route.json --capture build/oracle/telepod-route-final
```

The starting state is frame14965, scene8, story8, Crono at(136,155.9375),
party[0,1,128], gold400. The route deliberately retains the verified input
timing. Native GBA navigation tests should approach the same places through
controller input, allowing for movement and text-reflow timing differences.

| Checkpoint | Original fixed X,Y | Story | Control | Flags54/55/56 |
| --- | --- | --- | --- | --- |
| Lucca's first line | 1024,1871 | 10 | Locked | 08/B2/00 |
| Lucca finished; demo ready | 759,2054 | 10 | Free | 08/B2/01 |
| Crono on first pad | 1159,1531 | 10 | Locked | 08/B2/01 |
| Crono's demo finished | 2944,1535 | 10 | Free | 08/B2/03 |
| Marle's speech | 1785,2547 | 10 | Locked | 08/B2/03 |
| Marle disappeared | 1785,2547 | 12 | Free | 08/B2/02 |
| Pendant follow-through | 1162,1530 | 12 | Locked | 08/B2/02 |

Coordinates above are original12.4 words. Lucca13 is at(72,95.9375), but talking
from(64,116.9375), facing up, works; standing at x72 misses the original talk
area. The demo is a walk onto sprite-less trigger12 at(72,79.9375). Marle14 is
at(120,191.9375); approaching(120,176.9375), facing down, and pressing A starts
her event. This was isolated without A: walking there alone stays free at
story10. The later pendant11 is a touch trigger: walking up onto the pad after
story12 starts the follow-through without pressing A.

Scene113 is the original time-passage destination requested by the Telepod
script. Its story byte transiently reads64 while its effect initializes,
then restores12. The original game's following destination and scene113's
own runtime are beyond the current opening tests; merely reporting the
pending113 transition does not implement those sequences.

## Original gate iris

The reviewed MIT source is BelthasarProject commit
`9dcdf6261fa1b85ad282bfa82222350008633032`, local reference `build/reference/ct_vm.c`
(`ctIrisCircle`, `ctIrisBuild`, `ctIrisStep`) and `build/reference/move.c`
(`FF` subcommands). The source was checked against the supplied ROM instructions
at C0/4036, C0/4055, C0/220E..22D7 and C3/0077..01E3. Attribution and the MIT
license are retained in `third_party/belthasar/`.

`FF 90 87 37 20` opens a circular SNES window centered at screen(135,55),
target radius32. It writes139=1,13A=135,13B=55,13C=0,13D=32. `FF 91` writes
139=2 and closes the window from its current radius. Both opcodes yield to the
field loop; neither waits for the complete animation. Existing script waits
control the surrounding story.

The main loop builds the circle then increments13C while opening. At the
terminal step it decrements before building and increments afterward. Thus an
opening state with13C=32 displays a table built with radius31. The state becomes
idle while the open window remains enabled. Closing decrements before building;
after reaching zero, the next field step removes the window.

The source sets W12SEL($0BD9)=$22, W34SEL/WOBJSEL($0BDA/$0BDB)=0,
TMW/TSW($7F1522/$7F1523)=$17, and enables HDMA channel5 through128 bit$20.
BG1 and BG2 are masked **inside** the circle. The field remains visible outside;
the two vortex OBJ halves behind the field become visible inside. Actor27's
sprite94 is the upper half, actor28's sprite95 assembly1 the lower half; both
are already extracted at their original positions. They share the palette
modified by actor27's88 commands. BG3 itself is the brown cloud layer.

Actual original replay observations, before any native implementation:

| Original frame | 139 | 13C | Observation |
| --- | --- | --- | --- |
| 22642 | 1 | 0 | FF90 arms opening |
| 22643 | 1 | 1 | Empty radius0 table just built |
| 22674 | 1 | 32 | Radius31 table built |
| 22675 | 0 | 32 | Open window persists |
| 23595 | 2 | 32 | FF91 arms closing |
| 23596 | 2 | 31 | Radius31 table built |
| 23629 | 0 | 0 | Window enable and shadows cleared |

The original circle destination is the word at0356, bank0358. Read that
destination when capturing fixtures: the HDMA double-buffer selector0153 has
already flipped later in the same frame. Captures are
`build/oracle/iris-1-32.png` and `build/oracle/iris-2-16.png`; their paired WRAM
files preserve the complete original tables and effect registers.

`src/field/field_iris.c` adapts C3/0077 directly, preserving its16bit carry flow and
strict top/bottom fill tests. It uses224 output words plus512bytes of scratch
for negative rows. Each output word is left|(right<<8), both edges inclusive;
empty is0001. Generate the original224line window before cropping for240x160.
After subtracting the camera's X, GBA WIN0's right edge needs+1 because it is
exclusive. Offscreen rows/intervals must become empty rather than wrap.

`tests/test_iris.c` checks eight full448byte hashes from ordinary original SNES
captures and eleven further hashes from an independent bounded executor of
the original C3/00AC..01BC instructions, including its MVN fills. The executor
matches all eight live hashes before producing the32pixel/offscreen fixtures.
The reproducible standalone checker is `tools/checks/test_iris_rom.py` (three
unittests, nineteen table fixtures). It reads the verified original ROM and
never opens or writes a live emulator. These are original-instruction fixtures,
rather than values generated by the C implementation under test.

Other visual script effects in scene8 are E6 and88; there are no29/2A/2B/2C,
2E/2F/32, F1, F8/F9/FA, or E7 instructions. Palette rotation20 goes left and30
goes right across an inclusive span, changing both7E:2000 and7E:2200. FD/E39D
increments its byte timer before comparing with the interval, so interval4
first rotates on update4; interval0 waits for byte wrap,256updates.

## E6 drift baseline

Before advancing the first Telepod introduction dialogue, the original map
contributes BG3 base speeds1D39/1D3A=$08/$04. Its E6 speeds1D28/1D29 are
$08/$0A. Both are signed4.4 values added before extracting whole pixels; the
combined speeds are therefore1px/frame X and14/16px/frame Y. Omitting the map
base speeds gives the wrong cloud drift.

| Frames after14965 | E6 X,Y | Remainders1D3F/40 | BG3 counters1D8F/91 |
| --- | --- | --- | --- |
| 0 | 08,0A | 08,0C | 002C,0033 |
| 1 | 08,0A | 08,0A | 002D,0034 |
| 16 | 08,0A | 08,0C | 003C,0041 |
| 32 | 08,0A | 08,0C | 004C,004F |
| 64 | 08,0A | 08,0C | 006C,006B |
| 128 | F0,F8 | F8,F4 | 00A7,00A0 |
| 256 | 20,F0 | 08,F4 | 0072,007E |

The original object2 loops E6(FD,02,04,00), wait$20;
E6(08,0A,04,00), wait$20; E6(F0,F8,04,00), wait$20;
E6(20,F0,04,00), wait$20. The map base speeds stayed08/04 throughout the
measurements above. These readings are directly from the unmodified original
emulator; the timed route and captured states reproduce them.
