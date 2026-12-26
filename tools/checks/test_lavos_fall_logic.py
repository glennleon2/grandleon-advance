"""Execute native FF24 on ARM and compare each update with the original ROM."""

import gzip
import struct
import toolpath  # noqa: F401
import host
from arm_program import build_program
from roms import snes_rom
from extract_assets import ROOT
from gba_oracle import GbaOracle
from lavos_entropy import recover

SPANS = (
    (8, 2),
    (0x386, 1),
    (0x38D, 3),
    (0x700, 544),
    (0x920, 32),
    (0xA00, 64),
    (0xB00, 64),
    *((0xC00 + y, 2) for y in range(0, 512, 4)),
    *((0xE00 + y, 1) for y in range(0, 512, 4)),
)


def run():
    src = ROOT / "build/re/native-lavos-source"
    out = ROOT / "build/lavos-logic-test"
    out.mkdir(exist_ok=True)
    data = gzip.decompress((src / "low-trace.bin.gz").read_bytes())
    frames = [data[i * 0x3000 : (i + 1) * 0x3000] for i in range(len(data) // 0x3000)]
    # Frame22 is the completed setup. Frame23 is the first live source NMI.
    frames = frames[22:1734]
    expected = b"".join(w[a : a + n] for w in frames for a, n in SPANS)
    (out / "expected.bin").write_bytes(expected)
    (out / "initial.bin").write_bytes((src / "entry.wram").read_bytes()[:65536])
    entropy, _ = recover(src)
    (out / "entropy.bin").write_bytes(entropy)
    names = {
        "expected": out / "expected.bin",
        "initial": out / "initial.bin",
        "overlay": ROOT / "build/generated/sequence_overlay.bin",
        "rom": snes_rom(),
        "entropy": out / "entropy.bin",
    }
    (out / "assets.s").write_text(
        '.section .rodata,"a",%progbits\n'
        + "".join(
            f'.balign 4\n.global {name}\n{name}:\n.incbin "{path.as_posix()}"\n'
            for name, path in names.items()
        )
    )
    source = out / "test.c"
    source.write_text(
        """#include <stdint.h>
#include "lavos_fall.h"
extern const uint8_t expected[],initial[],overlay[],rom[],entropy[];
static uint8_t w[65536];
static unsigned cursor_seed;
static uint8_t seed(void *ctx,uint8_t *w,unsigned a,int *carry,unsigned x){(void)ctx;(void)a;(void)x;uint8_t v=entropy[cursor_seed++];*carry=entropy[cursor_seed++];w[0x386]=v;return v;}
void *memset(void *p,int v,unsigned n){uint8_t *q=p;while(n--)*q++=v;return p;}
void *memcpy(void *p,const void *s,unsigned n){uint8_t *q=p;const uint8_t *r=s;while(n--)*q++=*r++;return p;}
void *memmove(void *p,const void *s,unsigned n){uint8_t *q=p;const uint8_t *r=s;if(q<r)while(n--)*q++=*r++;else while(n){--n;q[n]=r[n];}return p;}
static const unsigned spans[][2]={"""
        + ",".join("{%d,%d}" % s for s in SPANS)
        + """};
void test(void){volatile uint32_t *m=(void *)0x02000000;CtSeqFaultState fault={0};
 CtRaceIo io={0};io.rom=rom;io.romLen=0x400000;io.overlay=overlay;io.overlay_size=34175;io.logic_only=1;io.fault=&fault;io.seed=seed;
 memcpy(w,initial,65536);m[0]=0xdead0001;lavos_fall_open(w,&io);unsigned cursor=0;
 for(unsigned f=0;f<"""
        + str(len(frames))
        + """;f++){
  if(f)lavos_fall_frame(w,0,&io);
  for(unsigned k=0;k<sizeof(spans)/sizeof(spans[0]);k++)for(unsigned i=0;i<spans[k][1];i++){
   unsigned a=spans[k][0]+i;uint8_t value=expected[cursor++];
   if(w[a]!=value){m[1]=f;m[2]=a;m[3]=w[a];m[4]=value;m[5]=fault.kind;m[6]=fault.address;m[0]=0xdead0002;for(;;);}
  }
 }
 m[0]=0x600d600d;for(;;);
}
"""
    )
    compiler = host.arm_tool("gcc")
    rom = build_program(
        out,
        [
            source,
            out / "assets.s",
            "src/sequence/lavos_fall.c",
            "src/sequence/sequence_core.c",
            "src/sequence/ending_sequence.c",
            "src/sequence/race_projection.c",
        ],
    )
    # This isolated cartridge has its own immutable inputs and output path;
    # it does not read or replace the playable build protected by that lock.
    with GbaOracle(rom, directory=out / "oracle") as o:
        for _ in range(120):
            o.run(30)
            result = struct.unpack("<7I", o.read(0x02000000, 28))
            if result[0] != 0xDEAD0001:
                break
    print("native logic result", [hex(x) for x in result], flush=True)
    assert result[0] == 0x600D600D, result


if __name__ == "__main__":
    run()
