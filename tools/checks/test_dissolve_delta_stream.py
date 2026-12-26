"""Execute the sparse C dissolve decoder on emulated ARM for all 32 steps.

This creates a tiny isolated cartridge under build/dissolve-stream-test and
compares its packed OBJ words against an independent Python replay of the
SNES-derived changes, including the 110-tile enemy 403 pose.
"""

import struct
import toolpath  # noqa: F401
from arm_program import build_program
from extract_dissolve_deltas import (
    ROOT,
    read_rom,
    sprites,
    sprite_data,
    pack_sprite,
    dissolve_tables,
    compress,
)
from dissolve_priority import (
    priority_layers,
    priority_frame_changes,
    priority_frame_events,
    split_phase_tiles,
    encode_groups,
)
from gba_oracle import GbaOracle

TOOL = ROOT / "tools/bin"


def fnv(words):
    v = 2166136261
    for word in words:
        for n in range(4):
            v = ((v ^ ((word >> (8 * n)) & 255)) * 16777619) & 0xFFFFFFFF
    return v


def test_one(sid, assembly):
    rom = read_rom()
    sp = sprite_data(rom, sid)
    obj = pack_sprite(sp)
    dense = sp["assembly_frames"][assembly]
    ts = obj["tile_start"]
    start, end = ts[dense], ts[dense + 1]
    layers = priority_layers(
        rom, sid, assembly, dissolve_tables(rom)["order"], sprites.parse_tables(rom)
    )
    raw, counts, pieces, total = priority_frame_changes(layers, sp, obj, dense)
    initial_bytes = obj["tiles"][start * 32 : end * 32] + bytes((total - (end - start)) * 32)
    words = list(struct.unpack("<%dI" % (total * 8), initial_bytes))
    expected = []
    at = 0
    for count in counts:
        pos = 0
        for _ in range(count):
            v = shift = 0
            while True:
                b = raw[at]
                at += 1
                v |= (b & 127) << shift
                shift += 7
                if b < 128:
                    break
            pos += v >> 1
            color = raw[at] if v & 1 else 0
            at += bool(v & 1)
            i = pos // 8
            sh = (pos % 8) * 4
            words[i] = (words[i] & ~(15 << sh)) | (color << sh)
        expected.append(fnv(words))
    assert at == len(raw)
    # The cartridge gets phase tiles plus the events left for the others;
    # the hashes above come from every event, applied independently.
    order = dissolve_tables(rom)["order"]
    groups, _, _ = priority_frame_events(layers, sp, obj, dense)
    phases, rest = split_phase_tiles(groups, total, order)
    raw, counts = encode_groups(rest)
    positions = [[q for q in range(64) if order[q] == level] for level in range(32)]
    initial = struct.unpack("<%dI" % (total * 8), initial_bytes)
    packed = compress(raw)
    folder = ROOT / "build/dissolve-stream-test"
    folder.mkdir(exist_ok=True)
    source = folder / "test.c"
    source.write_text(
        """#include <stdint.h>\n#include <stddef.h>\n#include "battle_dissolve_delta_stream.h"\nvoid *memset(void *p,int v,unsigned n){unsigned char *q=p;while(n--)*q++=v;return p;}\n"""
        + "static const uint32_t initial[]={"
        + ",".join(map(str, initial))
        + "};\n"
        + "static const uint32_t expected[]={"
        + ",".join(map(str, expected))
        + "};\n"
        + "static const uint8_t phases[]={"
        + ",".join(map(str, phases))
        + "};\n"
        + "const uint8_t ct_dissolve_level_positions[32][2]={"
        + ",".join("{%d,%d}" % tuple(q) for q in positions)
        + "};\n"
        + "static const uint8_t bytes[]={"
        + ",".join(map(str, packed or [0]))
        + "};\n"
        + "static const CtDissolveDeltaFrame frame={"
        + str(len(packed))
        + ","
        + str(len(raw))
        + ",{"
        + ",".join(map(str, counts))
        + "},bytes,0,"
        + str(total)
        + ",0,phases};\n"
        + "static uint32_t tiles["
        + str(len(initial))
        + "];static CtDissolveDeltaStream stream;\n"
        + """void test(void){volatile uint32_t *mail=(void *)0x02000000;unsigned i,j,k;mail[0]=0xdead0001;for(i=0;i<sizeof(initial)/4;i++)tiles[i]=initial[i];ct_dissolve_delta_begin(&stream,&frame);for(i=1;i<=32;i++){uint32_t h=2166136261u;if(ct_dissolve_delta_advance(&stream,tiles,sizeof(tiles)/32,i)){mail[1]=i;mail[0]=0xdead0002;for(;;);}for(j=0;j<sizeof(tiles)/4;j++)for(k=0;k<4;k++)h=(h^((tiles[j]>>(8*k))&255))*16777619u;if(h!=expected[i-1]){mail[1]=i;mail[2]=h;mail[3]=expected[i-1];mail[0]=0xdead0003;for(;;);}}mail[0]=0x600d600d;for(;;);}\n"""
    )
    rom = build_program(folder, [source, "src/battle/battle_dissolve_delta_stream.c"])
    with GbaOracle(rom) as o:
        o.run(240)
        result = struct.unpack("<4I", o.read(0x02000000, 16))
    print(
        "sprite",
        sid,
        "assembly",
        assembly,
        "tiles",
        total,
        "phase tiles",
        sum(v != 255 for v in phases),
        "result",
        *[hex(v) for v in result],
    )
    assert result[0] == 0x600D600D, result


if __name__ == "__main__":
    for item in [(256, 12), (268, 3), (350, 0), (403, 0), (456, 5)]:
        test_one(*item)
