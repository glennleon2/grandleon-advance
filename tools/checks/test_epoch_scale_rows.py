"""Run production ARM scaler rows against original C3/0307 instructions.

The ROM executes in an isolated test-only leaf. Vertical requests change at row
boundaries to cover NMI interruptions; the source pixels are extracted once.
This verifies arithmetic and resumability, not the game's frame work budget.
"""

import gzip
import json
import struct

import toolpath  # noqa: F401
from arm_program import build_program
from epoch_scale_oracle import EpochScaleLeaf
from extract_assets import ROOT
from gba_oracle import GbaOracle
from snes_leaf import put


def packed_rows(high):
    result = bytearray()
    for row in range(64):
        for group in range(8):
            planes = high[0x200 + row * 32 + group * 4 : 0x204 + row * 32 + group * 4]
            word = 0
            for pixel in range(8):
                index = sum(((v >> (7 - pixel)) & 1) << p for p, v in enumerate(planes))
                word |= index << (pixel * 4)
            result.extend(struct.pack("<I", word))
    return result


def fixtures():
    raw = gzip.decompress((ROOT / "build/re/native-epoch-source/wram.bin.gz").read_bytes())
    source = raw[31 * 131072 : 32 * 131072]
    pixels = source[0x10A00:0x11A00]
    body = bytearray()
    count = 0
    # Actual Epoch range plus fixed boundaries and deterministic interruptions.
    cases = [
        (v, 0) for v in (0, 1, 2, 63, 64, 65, 96, 97, 98, 127, 128, 129, 145, 255, 256, 257, 511)
    ]
    cases += [(97 + k % 49, k + 1) for k in range(32)]
    for case, (width, variation) in enumerate(cases):
        c = EpochScaleLeaf(source[:65536])
        c.bank7f[:] = source[65536:]
        c.bank7f[0x1E0:0xA02] = bytes(0x822)
        c.bank = 0xC3
        c.db = 0x7F
        c.pc = 0x307
        c.p = 0
        for a, v in (
            (0x1F, 4),
            (0x23, 0xA00),
            (0x25, 33),
            (0x27, width),
            (0x29, width * 2),
            (0x2B, 0x400),
            (0x2D, 0x200),
            (0x2F, 0x200),
            (0x31, 0xA00 if case % 2 else 0xFFFF),
            (0x37, 0xA00),
        ):
            put(c.mem, a, v)
        # Retain all scratch bytes, including the untouched high neighbour $43.
        body.extend(c.mem[0x1F:0x44])
        steps = c.steps()
        next(steps)  # STZ $33
        next(steps)  # first DEC $25 checkpoint
        for row in range(33):
            vertical = (
                width if not variation else max(1, min(511, width + ((row * variation) % 41) - 20))
            )
            put(c.mem, 0x27, vertical)
            for instruction in range(10000):
                next(steps)
                if c.pc == 0x309 or c.pc == 0x331:
                    break
            else:
                raise AssertionError("Original row did not terminate")
            more = int(c.pc == 0x309)
            body.extend(struct.pack("<HBB", vertical, more, c.p & 1))
            body.extend(c.mem[0x1F:0x44])
            body.extend(packed_rows(c.bank7f))
            count += 1
            if not more:
                break
        else:
            raise AssertionError("Original scaler did not terminate")
    return pixels, body, len(cases), count


def run():
    out = ROOT / "build/epoch-scale-test"
    out.mkdir(exist_ok=True)
    pixels, body, cases, rows = fixtures()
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
void test(void){volatile uint32_t*m=(void*)0x02000000;m[0]=0xdead0001;
 const uint8_t*p=fixtures;unsigned total=0;
 for(unsigned c=0;c<CASES;c++){
  memset(w,0,sizeof(w));memset(rows,0,sizeof(rows));memcpy(w+0x1f,p,37);p+=37;
  unsigned carry=epoch_crash_scale_begin(w);
  for(unsigned r=0;r<33;r++){
   unsigned vertical=p[0]|p[1]<<8,more=p[2],expected_carry=p[3];p+=4;
   w[0x27]=vertical;w[0x28]=vertical>>8;
   int result=epoch_crash_scale_row(w,0,rows,&carry);
   if(result!=(int)more||carry!=expected_carry){m[1]=c;m[2]=r;m[3]=result;m[4]=more;m[5]=carry;m[6]=expected_carry;m[0]=0xdead0002;for(;;);}
   for(unsigned a=0;a<37;a++)if(w[0x1f+a]!=p[a]){m[1]=c;m[2]=r;m[3]=0x1f+a;m[4]=w[0x1f+a];m[5]=p[a];m[0]=0xdead0003;for(;;);}
   p+=37;
   for(unsigned a=0;a<2048;a++)if(((uint8_t*)rows)[a]!=p[a]){m[1]=c;m[2]=r;m[3]=a;m[4]=((uint8_t*)rows)[a];m[5]=p[a];m[0]=0xdead0005;for(;;);}
   p+=2048;total++;if(!more)break;
  }
 }
 m[1]=total;m[0]=0x600d600d;for(;;);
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
    report = dict(cases=cases, rows=rows, result=list(result), fixture_bytes=len(body))
    (out / "result.json").write_text(json.dumps(report, indent=2) + "\n")
    print(report, flush=True)
    assert result[0] == 0x600D600D and result[1] == rows, result


if __name__ == "__main__":
    run()
