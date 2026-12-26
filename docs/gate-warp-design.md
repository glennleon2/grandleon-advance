# Native original gate warp on GBA

The initial Telepod branch stages scene113 (`0071`, Truce Canyon), then calls
`FF80`. The tunnel is its own display machine; scene113 is the destination
field. `src/field/gate_warp.c` implements the original native arithmetic and timing,
without a SNES CPU, PPU or 128 KiB WRAM image. Integration belongs to the world,
renderer and platform paths; this note describes the isolated core and assets.

Primary reviewed reference is BelthasarProject commit
`9dcdf6261fa1b85ad282bfa82222350008633032`:

- [Native seq_gwarp.c](https://github.com/TemplarServant/BelthasarProject/blob/9dcdf6261fa1b85ad282bfa82222350008633032/src/seq_gwarp.c)
- [Warp dossier, especially section11](https://github.com/TemplarServant/BelthasarProject/blob/9dcdf6261fa1b85ad282bfa82222350008633032/disasm/notes/gate_warp_fd_family.md)
- [Native picture compositor](https://github.com/TemplarServant/BelthasarProject/blob/9dcdf6261fa1b85ad282bfa82222350008633032/src/seq_pic.c)

The adaptation derives from that project's MIT implementation; its notice is
preserved in [third_party/belthasar/LICENSE](../third_party/belthasar/LICENSE).
Only the reviewed arithmetic is adapted. Asset bytes are generated from the
user's verified local USA ROM into ignored build outputs.

## State and original timing

`CtGateWarp` uses approximately1KiB for the source working and displayed CGRAM
words plus counters. Opening the machine accepts `FF80` through `FF83`; their
original frame totals are880,368,272,880. Frames1..112 represent the original
NMI-off setup; frame113 is its black poll/first wait. Later frames increment
the original counter before changing the affine centre and window selector.
The terminal counter767/255/159 blanks the picture before returning done.

The original NMI uploads the preceding iteration's palette and selects its
window before the main loop computes the next ones. The core therefore keeps
`working_palette`, `shown_palette`, `next_radius`, and `shown_radius`
separate. This avoids a one-frame advance in the blue ring, wave colors or
iris. The window selector and affine centres use the current counter.

`FF83` now preserves its source brightness pulse and the unusual first lookup.
FD:DB1D uses the same bands and duration as80. Each visible iteration adds
`0098` to a5.8 phase and indexes the32-byte table at FD:DDF5. The final setup
multiply at FD:EF23 leaves accumulator `3F00`: quotient273, scaled product043F,
then XBA and an eight-bit zero load. The first pulse iteration therefore uses
index3F00, reading byte17 from FE:1CF5 (brightness7). FD:F123 clears the high
byte on later iterations. The extractor retains that extra byte separately
from the32 normal pulse bytes; it does not replace the first lookup with0F.

`tools/checks/test_gate83_rom.py` executes the original EF23 leaf and all767 original
pulse iterations in isolated scratch memory. Native tests check the fourth
entry's complete880-frame lifetime and pulse state. The native renderer scales
the uploaded palette for this pulse while retaining GBA alpha blending; this
does not claim pixel equivalence for post-color-math brightness rounding.

The source saves story flags because it overwrites7F0000 with its map. The GBA
core uses its own small state and ROM map, so the world can leave all persistent
flags untouched while field scripts are frozen. The warp itself makes no SPC
requests; existing music continues until the destination requests otherwise.

## Graphics and hardware representation

`tools/extract_warp_assets.py` computes the source's static procedural data once:

| Data | Source | GBA storage |
| --- | --- | --- |
|128×128 Mode7 map | FD/F1ED, C0/F800 sine |16KiB ROM, then BG VRAM8000 |
| Flat-color tiles0..127 | Original tile n contains color n |8KiB BG VRAM0000 |
| Transparent-hole mask | Derived from source color0 transparency |8KiB BG VRAM4000; only tile0 is nonempty |
|65ray128×128 picture | FD/DC1E-DCA0 and ECD5 |8KiB ROM, repacked for native1D OBJ tiles |
|16 large sprites | FD/DDB5 placement/flip records | Native OAM,64×64, priority2 |
|256 perspective scales | FD/ED89's integer divider/multiplier |512B ROM |
| Palettes, sine, radii, amplitudes | FD/F001,F081,F101,F181; DD96; C0/F800 | Approximately1KiB ROM |

Source palette generation preserves byte wrapping, integer division, original
sign-magnitude sine bytes and five-bit channel packing. No host sine function,
resampling or invented texture replaces the original procedural graphics.

BG2 is the source color map at priority0. BG3 shares that map and affine
transforms at priority1, but only source tile0 is opaque black (GBA palette
index129); all other mask tiles are transparent. Original blue OBJ rays sit at
priority2. This mask is necessary: on SNES, OBJ is a sub-screen texture and is
visible only through BG1's color math. Without the mask, GBA OBJ would leak
through transparent source map pixels. BG2 uses alpha8/8 over OBJ when one is
present; otherwise it retains the full source BG color, matching the source's
conditional half-add rule. BG3's black pixels do not participate in color math.

Both affine backgrounds wrap their1024×1024 texture coordinates. One DMA0
HBlank transfer writes nine words from BG2PA through WIN1H: BG2 matrix/reference,
BG3 matrix/reference, then the window bounds. A161row stream is5796B; a pair
uses11592B EWRAM. No new IWRAM code or framebuffer is required. Audio retains
DMA1/2, and VBlank copies can use DMA3 as before.

The visible source picture is cropped at(8,32), keeping240×160 pixels at1:1.
The source tunnel's visible centre is(128,112): its HDMA tables start16entries
into256line buffers, while centre and scroll differ by112. The crop therefore
places it about(120,80). `CT_GATE_CROP_X/Y` make this choice explicit.

## Original comparisons

Two existing snapshots captured through ordinary SNES controller play provide
independent checks. The extractor first verifies each complete WRAM SHA256,
then compares its16KiB map,8KiB planar ray image, and all256 perspective scales
byte for byte. No emulator is launched by this extraction or validation.

| Original snapshot | Counter | Current radius | Working CGRAM FNV1a | GBA crop raster FNV1a |
| --- | --- | --- | --- | --- |
| canyon-entry-30242 |24 |59 |20F276DD |30BCED78 |
| canyon-entry-30626 |408 |0 |13E0D171 |C88E8E59 |

Raster expectations are independently converted from each snapshot's source
scale matrices, centre/scroll words and the window actually selected by its
preceding NMI. The native tests exclude the161st safe HBlank sentinel from
those source hashes. Additional tests cover buffer canaries, timing for all
three supported entries and lossless native OBJ tile repacking.

Useful source WRAM locations during a tunnel:

-051Bword: counter;0523: next radius;0524: window-buffer build parity.
-2000..21FF: working CGRAM;128..255words are OBJ colors.
-7F0000..3FFF: static map;7F4000..5FFF: planar ray picture.
-7F601C:256 A/B pairs;7F681C:256 C/D pairs.
-7F701C/7020: the two X/Y centre pairs;7024/7028: corresponding H/V scroll.
-7F70AC and72AC:255 left/right window pairs. The visible HDMA begins32bytes
  into the chosen table. After the main loop increments0524, the table selected
  for the current picture is the opposite parity from the newly built one.

The integrated controller replay now captures actual mGBA video. Both source
counter 24 and 408 compare exactly: zero mismatched RGB5 pixels in each 240x160
crop at(8,32). This checks the displayed window edges, palette phases, source
transparency and conditional half-addition, in addition to arithmetic fixtures.
The measured tunnel update/render cost is approximately 43k-62k cycles with
music enabled. Reproduce with `tools/checks/gba_route_test.py`; core identities and launch-ROM hash are recorded
in the generated reports. No physical hardware test has been performed.
