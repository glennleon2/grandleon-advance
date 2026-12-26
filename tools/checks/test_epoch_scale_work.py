"""Check native deferred scaler work against interrupted original instructions.

Only the test supplies clock budgets and changing vertical requests. The game
still needs its native NMI/HDMA budget model before this can replace FF26.
"""

import gzip
import json
import struct
import toolpath  # noqa: F401
from arm_program import build_program
from epoch_scale_oracle import EpochScaleLeaf
from epoch_work_cycles import cost
from extract_assets import ROOT
from gba_oracle import GbaOracle
from test_epoch_scale_rows import packed_rows
from snes_leaf import put


def fixtures():
    raw = gzip.decompress((ROOT / "build/re/native-epoch-source/wram.bin.gz").read_bytes())
    source = raw[31 * 131072 : 32 * 131072]
    body = bytearray()
    total = 0
    widths = (0, 1, 2, 63, 64, 65, 81, 96, 97, 98, 127, 128, 129, 145, 255, 256, 257, 511)
    cases = [(width, False) for width in widths] + [(width, True) for width in widths]
    for case, (width, wide) in enumerate(cases):
        c = EpochScaleLeaf(source[:65536])
        c.bank7f[:] = source[65536:]
        c.bank7f[0x1E0:0xA02] = bytes(0x822)
        c.bank = 0x7E
        c.pc = 0x8278
        c.db = 0
        c.dp = 0
        c.p = 0
        for address, value in (
            (0x21, 0),
            (0x27, width),
            (0x31, 0xA00 if case % 2 else 0xFFFF),
            (0x37, 0xA00),
        ):
            put(c.mem, address, value)
        initial = bytes(c.mem[0x1F:0x44])
        stages = []
        steps = c.steps()
        next(steps)
        for stage in range(512):
            vertical = (
                width
                if stage == 0 or case < 3
                else max(1, min(511, width + ((stage * 17 + case * 7) % 49) - 24))
            )
            put(c.mem, 0x27, vertical)
            limit = (
                100003 + ((stage * 7919 + case * 13007) % 200000)
                if wide
                else 701 + ((stage * 7919 + case * 13007) % 39000)
            )
            spent = 0
            while spent < limit and c.pc != 0x82AF:
                spent += cost(c)
                next(steps)
            ready = c.pc == 0x82AF
            stages.append(struct.pack("<IHBB", spent, vertical, ready, 0))
            total += 1
            if ready:
                break
        else:
            raise AssertionError("Original work did not complete", case)
        body.extend(initial)
        body.extend(struct.pack("<H", len(stages)))
        body.extend(b"".join(stages))
        body.extend(packed_rows(c.bank7f))
    return source[0x10A00:0x11A00], body, len(cases), total


def run():
    out = ROOT / "build/epoch-work-test"
    out.mkdir(exist_ok=True)
    pixels, body, cases, stages = fixtures()
    (out / "pixels.bin").write_bytes(pixels)
    (out / "fixtures.bin").write_bytes(body)
    (out / "assets.s").write_text(
        '.section .rodata,"a",%progbits\n'
        + "".join(
            f'.balign 4\n.global {name}\n{name}:\n.incbin "{(out / file).as_posix()}"\n'
            for name, file in (("ct_epoch_ship_pixels", "pixels.bin"), ("fixtures", "fixtures.bin"))
        )
    )
    (out / "test.c").write_text(
        """#include <stdint.h>
#include "epoch_crash.h"
extern const uint8_t fixtures[];
static uint8_t w[65536];static uint32_t rows[512];
void *memset(void*p,int v,unsigned n){uint8_t*q=p;while(n--)*q++=v;return p;}
void *memcpy(void*p,const void*s,unsigned n){uint8_t*q=p;const uint8_t*r=s;while(n--)*q++=*r++;return p;}
void CtSeqFault(const CtRaceIo*io,unsigned address,unsigned kind){(void)io;volatile uint32_t*m=(void*)0x02000000;m[2]=address;m[3]=kind;m[0]=0xdead0004;for(;;);}
static unsigned rd(const uint8_t*p){return p[0]|(unsigned)p[1]<<8;}
static unsigned ticks(void){volatile uint16_t*lo=(void*)0x04000100,*hi=(void*)0x04000104;unsigned a,b;do{a=*hi;b=*lo;}while(a!=*hi);return (a<<16)|b;}
void test(void){volatile uint32_t*m=(void*)0x02000000;m[0]=0xdead0001;
 *(volatile uint16_t*)0x04000204=0x4317;
 *(volatile uint32_t*)0x04000104=0x00840000;*(volatile uint32_t*)0x04000100=0x00800000;
 const uint8_t*p=fixtures;unsigned total=0,peak=0,elapsed=0,largest=0;
 for(unsigned c=0;c<CASES;c++){
  memset(w,0,sizeof(w));memset(rows,0,sizeof(rows));memcpy(w+0x1f,p,37);p+=37;
  CtEpochScaleJob job={0};unsigned count=rd(p);p+=2;
  for(unsigned stage=0;stage<count;stage++){
   unsigned clocks=rd(p)|(rd(p+2)<<16),vertical=rd(p+4),ready=p[6];p+=8;
   w[0x27]=vertical;w[0x28]=vertical>>8;
   unsigned before=ticks();int result=epoch_crash_scale_advance(&job,w,0,rows,clocks);unsigned duration=ticks()-before;
   elapsed+=duration;if(duration>peak)peak=duration;if(clocks>largest)largest=clocks;
   if(result!=(int)ready||w[0x21]!=ready){m[1]=c;m[2]=stage;m[3]=result;m[4]=ready;m[5]=job.phase;m[6]=job.wait;m[7]=clocks;m[0]=0xdead0002;for(;;);}
   total++;
  }
  for(unsigned a=0;a<2048;a++)if(((uint8_t*)rows)[a]!=p[a]){m[1]=c;m[3]=a;m[4]=((uint8_t*)rows)[a];m[5]=p[a];m[0]=0xdead0003;for(;;);}
  p+=2048;
 }
 m[1]=total;m[2]=peak;m[3]=elapsed;m[4]=largest;m[0]=0x600d600d;for(;;);
}
""".replace("CASES", str(cases))
    )
    rom = build_program(out, [out / "test.c", out / "assets.s", "src/sequence/epoch_crash_scale.c"])
    with GbaOracle(rom, directory=out / "oracle") as oracle:
        for _ in range(120):
            oracle.run(60)
            result = struct.unpack("<8I", oracle.read(0x02000000, 32))
            if result[0] != 0xDEAD0001:
                break
    report = dict(
        cases=cases,
        interruptions=stages,
        result=list(result),
        peak_advance_gba_cycles=result[2],
        total_advance_gba_cycles=result[3],
        largest_source_clock_budget=result[4],
        waitcnt="0x4317 (production)",
        limitation="Scaler kernel only; excludes controller, rendering, audio and hardware uploads.",
    )
    (out / "result.json").write_text(json.dumps(report, indent=2) + "\n")
    print(report, flush=True)
    assert result[0] == 0x600D600D and result[1] == stages, result


if __name__ == "__main__":
    run()
