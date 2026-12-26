"""Compare native Epoch task updates with every original SNES frame."""

import gzip
import struct
import argparse
import json
import toolpath  # noqa: F401
from arm_program import build_program
from cartridge import tool
from roms import snes_rom
from extract_assets import ROOT, read_rom
from lz import lz_decompress
from epoch_entropy import recover
from gba_oracle import GbaOracle
from gfx import decode_tiles
from gba_video import pack4

SPANS = (
    (0, 0x1F),
    (0x44, 0x10),
    (0x386, 2),
    (0x38C, 4),
    (0x520, 0x90),
    (0x700, 544),
    (0x920, 0x40),
    (0xA00, 0x40),
    (0xB00, 0x40),
    (0x1E00, 4),
    (0x2200, 512),
    (0x7B9C, 0xD7),
    (0x80E1, 0x41),
    (0xE060, 512),
    (0xF100, 0x708),
)


def run(continuous=False, ship_pixels=False, timing=False):
    spans = SPANS
    source = ROOT / "build/re/native-epoch-source"
    out = ROOT / "build/epoch-logic-test"
    out.mkdir(exist_ok=True)
    raw = gzip.decompress((source / "wram.bin.gz").read_bytes())
    frames = [raw[i : i + 131072] for i in range(0, len(raw), 131072)]
    first, last = 31, 1743
    inputs = bytearray()
    expected = bytearray()
    previous = frames[first][:65536]
    ports = bytearray()
    marker = 3
    tiles = bytearray()
    (out / "initial.bin").write_bytes(previous)
    for i in range(first, last):
        old, new = frames[i : i + 2]
        runs = []
        at = 0
        ip = int.from_bytes(old[0xB20:0xB22], "little")
        if old[ip] == 0xF5 and old[0xB20:0xB22] != new[0xB20:0xB22]:
            marker = old[ip + 1]
        ports.append(marker)
        while at < 65536:
            if old[at] == previous[at]:
                at += 1
                continue
            start = at
            at += 1
            while at < 65536 and old[at] != previous[at] and at - start < 65535:
                at += 1
            runs.append((start, old[start:at]))
        inputs.extend(struct.pack("<H", len(runs)))
        for at, data in runs:
            inputs.extend(struct.pack("<HH", at, len(data)))
            inputs.extend(data)
        previous = old[:65536]
        expected.extend(b"".join(new[a : a + n] for a, n in spans))
        tiles.extend(b"".join(pack4(tile) for tile in decode_tiles(new[0xC00:0x1000], 4)))
    (out / "inputs.bin").write_bytes(inputs)
    (out / "expected.bin").write_bytes(expected)
    (out / "ports.bin").write_bytes(ports)
    (out / "tiles.bin").write_bytes(tiles)
    entropy, report = recover(source)
    (out / "entropy.bin").write_bytes(entropy)
    from profile_epoch_nmi import original_audio_events

    audio_events, audio_count = original_audio_events(frames, first, last, entropy, ports)
    (out / "audio_events.bin").write_bytes(audio_events)
    rom = read_rom()

    def packet(slot):
        at = int.from_bytes(rom[0x3E0000 + slot : 0x3E0003 + slot], "little") & 0x3FFFFF
        return bytes(lz_decompress(rom, at))

    high = bytearray(65536)
    for slot in (0x66, 0x69, 0x72, 0x7B, 0x75):
        data = packet(slot)
        high[0x200 : 0x200 + len(data)] = data
    high[0x200:0xA00] = bytes(0x800)
    high[0xA00:0xE00] = packet(0x78)
    assert high[0xA00:0x1A00] == frames[31][0x10A00:0x11A00]
    (out / "ship.bin").write_bytes(high[0xA00:0x1A00])
    names = {
        "initial": out / "initial.bin",
        "inputs": out / "inputs.bin",
        "expected": out / "expected.bin",
        "audio_events": out / "audio_events.bin",
        "tiles": out / "tiles.bin",
        "ports": out / "ports.bin",
        "entropy": out / "entropy.bin",
        "rom": snes_rom(),
        "ct_epoch_ship_pixels": out / "ship.bin",
    }
    (out / "assets.s").write_text(
        '.section .rodata,"a",%progbits\n'
        + "".join(
            f'.balign 4\n.global {name}\n{name}:\n.incbin "{path.as_posix()}"\n'
            for name, path in names.items()
        )
    )
    p = out / "test.c"
    p.write_text(
        """#include <stdint.h>
#include "epoch_crash.h"
#include "epoch_crash_samples.h"
#define TIMING """
        + str(int(timing))
        + """
extern const uint8_t initial[],inputs[],expected[],entropy[],rom[],ports[];
extern const uint8_t audio_events[];
extern const uint32_t tiles[];
static uint8_t song_port;
static uint8_t original[65536],w[65536];static uint32_t rows[512];static unsigned seed_at;
static const uint8_t *audio_at;static unsigned posts_left;
static CtEpochScalePass pass;static unsigned update;static CtSeqFaultState pass_fault;
void *memset(void*p,int v,unsigned n){uint8_t*q=p;while(n--)*q++=v;return p;}
void *memcpy(void*p,const void*s,unsigned n){uint8_t*q=p;const uint8_t*r=s;while(n--)*q++=*r++;return p;}
void *memmove(void*p,const void*s,unsigned n){uint8_t*q=p;const uint8_t*r=s;if(q<r)while(n--)*q++=*r++;else while(n){--n;q[n]=r[n];}return p;}
static unsigned rd(const uint8_t*p){return p[0]|(unsigned)p[1]<<8;}
static uint16_t seed(void*ctx,uint8_t*w,unsigned a,int*c,unsigned x){(void)ctx;(void)w;(void)a;(void)x;uint16_t v=rd(entropy+seed_at);*c=entropy[seed_at+2];seed_at+=3;return v;}
static uint8_t port(void*ctx,int n){(void)ctx;(void)n;return song_port;}
static void post(void*ctx){uint8_t*w=ctx;volatile uint32_t*m=(void*)0x02000000;
 if(!posts_left){m[0]=0xdead0005;for(;;);}
 for(unsigned i=0;i<4;i++)if(w[0x1e00+i]!=audio_at[i]){m[2]=i;m[3]=w[0x1e00+i];m[4]=audio_at[i];m[0]=0xdead0005;for(;;);}
 audio_at+=4;posts_left--;w[0x1e00]=0;
}
static int visual(void*ctx,uint8_t*w,unsigned kind,unsigned a,unsigned slot){
 (void)ctx;(void)slot;
 if(kind==CT_EPOCH_THREAD){CtRaceIo io={0};io.fault=&pass_fault;
  if(!TIMING)epoch_crash_thread(w,&io,rows);
  else if(epoch_crash_scale_pass(&pass,w,&io,ct_epoch_scale_progress[update+1])<0){
   volatile uint32_t*m=(void*)0x02000000;m[1]=update+32;m[2]=pass_fault.address;m[3]=w[0x25];m[4]=ct_epoch_scale_progress[update+1];m[0]=0xdead0006;for(;;);}}
 if(kind==CT_EPOCH_HOOK&&a==0x824A&&w[0x21])w[0x21]=0;
 return 1;
}
static const unsigned spans[][2]={"""
        + ",".join("{%d,%d}" % v for v in spans)
        + """};
void test(void){volatile uint32_t*m=(void*)0x02000000;m[0]=0xdead0001;seed_at=0;
 memcpy(original,initial,65536);memset(rows,0,sizeof(rows));
 memcpy(w,initial,65536);
 const uint8_t*p=inputs,*e=expected;CtSeqFaultState fault={0};CtRaceIo io={0};
 io.ctx=w;io.rom=rom;io.romLen=0x400000;io.seed16=seed;io.port=port;io.post=post;io.visual=visual;io.fault=&fault;
 audio_at=audio_events;
 for(unsigned f=0;f<"""
        + str(last - first)
        + """;f++){
  unsigned count=rd(p);p+=2;
  while(count--){unsigned at=rd(p),n=rd(p+2);p+=4;memcpy(original+at,p,n);p+=n;}
  """
        + ("" if continuous else "memcpy(w,original,65536);")
        + """update=f;song_port=ports[f];posts_left=*audio_at++;m[1]=f+32;int state=epoch_crash_frame(w,0,&io);
  if(posts_left){m[2]=posts_left;m[0]=0xdead0005;for(;;);}
  for(unsigned k=0;k<sizeof(spans)/sizeof(spans[0]);k++)for(unsigned j=0;j<spans[k][1];j++){
   unsigned at=spans[k][0]+j;uint8_t v=*e++;
   /* The source has returned to C0 and cleared its audio mailbox on END.
      That caller cleanup belongs to host integration, outside this leaf.
      Commands posted on the END update are still checked above. */
   if(state>0&&at>=0x1e00&&at<0x1e04)continue;
   if(w[at]!=v){m[1]=f+32;m[2]=at;m[3]=w[at];m[4]=v;m[5]=fault.kind;m[6]=fault.address;m[7]=seed_at;m[0]=0xdead0002;for(;;);}
  }
  """
        + (
            """static const unsigned offsets[4]={0,128,64,192};
  if(TIMING&&(ct_epoch_scale_progress[f+1]&0x80)){static uint16_t line[CT_EPOCH_SCALE_ROWS];for(unsigned r=0;r<CT_EPOCH_SCALE_ROWS;r++)line[r]=(uint16_t)(r*8);epoch_crash_scale_image(&pass.recipe,rows,line,1,CT_EPOCH_SCALE_ROWS);}
  if(!TIMING||(ct_epoch_scale_progress[f+1]&0x80))for(unsigned n=0;n<32;n++)for(unsigned y=0;y<8;y++){
   unsigned at=offsets[n>>3]+y*8+(n&7),v=tiles[f*256+n*8+y];
   if(rows[at]!=v){m[1]=f+32;m[2]=0x10000+at;m[3]=rows[at];m[4]=v;m[0]=0xdead0003;for(;;);}
  }
  """
            if ship_pixels
            else ""
        )
        + """
  m[1]=f;
 }
 m[0]=0x600d600d;for(;;);
}
"""
    )
    rom = build_program(
        out,
        [
            p,
            out / "assets.s",
            "src/sequence/epoch_crash.c",
            "src/sequence/epoch_crash_picture.c",
            "src/sequence/epoch_crash_scale.c",
            "src/sequence/sequence_core.c",
            "src/sequence/ending_sequence.c",
            "src/sequence/race_projection.c",
            *(["build/generated/epoch_crash_samples.c"] if timing else []),
        ],
    )
    with GbaOracle(rom, directory=out / "oracle") as o:
        for _ in range(600):
            o.run(60)
            result = struct.unpack("<8I", o.read(0x02000000, 32))
            if result[0] != 0xDEAD0001:
                break
        if result[0] != 0x600D600D:
            symbols = tool("nm", "-n", str(rom.with_suffix(".elf")))
            for name, length in (("w", 65536), ("rows", 2048)):
                address = next(
                    int(line.split()[0], 16)
                    for line in symbols.splitlines()
                    if line.split()[-1:] == [name]
                )
                (out / f"native-{name}.bin").write_bytes(o.read(address, length))
    summary = dict(
        result=list(result),
        updates=last - first,
        continuous=continuous,
        timing=timing,
        ship_pixels=ship_pixels,
        audio_events=audio_count,
        entropy=report,
    )
    (out / "result.json").write_text(json.dumps(summary, indent=2) + "\n")
    print("Epoch native logic result", summary, flush=True)
    assert result[0] == 0x600D600D, result


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("--continuous", action="store_true")
    p.add_argument(
        "--ship-pixels",
        action="store_true",
        help="Also check ship tiles; requires the deferred upload backend",
    )
    p.add_argument(
        "--timing",
        action="store_true",
        help="Run the ship scaler on the recovered progress samples and check its WRAM",
    )
    args = p.parse_args()
    run(args.continuous, args.ship_pixels, args.timing)
