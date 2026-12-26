"""Run the production ARM raster decoder against all candidate raster fixtures."""

import argparse
import json
import struct
from pathlib import Path
import toolpath  # noqa: F401
from arm_program import build_program
from extract_assets import ROOT
from sequence_raster import affine_rows
from sequence_storage import unpack
from stream_relative_raster import OP_RASTER
from test_relative_raster_arm import rasters
from gba_oracle import GbaOracle


def run(directory, selectors):
    out = ROOT / "build/perspective-arm-test"
    out.mkdir(exist_ok=True)
    blobs = bytearray()
    offsets = []
    expected = []
    seen = set()
    calls = 0
    manifest = json.loads((directory / "sequence-streams-manifest.json").read_text())
    specs = {
        s["selector"]: s
        for s in json.loads((ROOT / "data/sequence-streams.json").read_text())["streams"]
    }
    encoded = {}
    by = {r["selector"]: r for r in manifest["streams"]}

    def load(key):
        if key not in encoded:
            n = by[key].get("shared_prefix_bytes", 0)
            encoded[key] = (load(specs[key]["share_prefix"])[:n] if n else b"") + (
                directory / f"seq_stream_{key.lower()}.bin"
            ).read_bytes()
        return encoded[key]

    for key in selectors:
        data = unpack(load(key))
        for op, block, _ in rasters(data):
            # Relative rasters add to the previous lines; test_relative_raster_arm.py
            # checks those.
            if op != OP_RASTER:
                continue
            calls += 1
            if block in seen:
                continue
            seen.add(block)
            offsets.append(len(blobs))
            blobs.extend(block)
            assert len(blobs) % 4 == 0
            rows, _ = affine_rows(block, 0)
            for row in rows:
                h = 2166136261
                for value in row:
                    h = ((h ^ value) * 16777619) & 0xFFFFFFFF
                expected.append(h)
    for name, values in [("offsets", offsets), ("expected", expected)]:
        (out / f"{name}.bin").write_bytes(struct.pack("<" + "I" * len(values), *values))
    (out / "rasters.bin").write_bytes(blobs)
    (out / "assets.s").write_text(
        '.section .rodata,"a",%progbits\n'
        + "".join(
            f'.balign 4\n.global {name}\n{name}:\n.incbin "{(out / (name + ".bin")).as_posix()}"\n'
            for name in ("rasters", "offsets", "expected")
        )
    )
    source = out / "test.c"
    source.write_text(
        '''#include <stdint.h>
#include "platform.h"
#include "'''
        + (ROOT / "src/sequence/attract.c").as_posix()
        + """"
VideoState g_video;
extern const uint8_t rasters[];
extern const uint32_t offsets[],expected[];
void *memcpy(void *d,const void *s,unsigned n){uint8_t *p=d;const uint8_t *q=s;while(n--)*p++=*q++;return d;}
void platform_queue_copy(const void *s,volatile void *d,unsigned n){(void)s;(void)d;(void)n;*(volatile uint32_t *)0x02000000=0xdead0003;for(;;);}
void platform_copy32(const void *s,volatile void *d,unsigned n){(void)s;(void)d;(void)n;*(volatile uint32_t *)0x02000000=0xdead0005;for(;;);}
void platform_fill32(uint32_t v,volatile void *d,unsigned n){(void)v;(void)d;(void)n;*(volatile uint32_t *)0x02000000=0xdead0006;for(;;);}
void audio_command(uint8_t a,uint8_t b,uint8_t c,uint8_t d){(void)a;(void)b;(void)c;(void)d;*(volatile uint32_t *)0x02000000=0xdead0004;for(;;);}
void test(void){volatile uint32_t *m=(void *)0x02000000;m[0]=0xdead0001;page=0;
 for(unsigned f=0;f<"""
        + str(len(offsets))
        + """;f++){m[1]=f;
  pending_raster=(const uint32_t *)(rasters+offsets[f]);
  if(*pending_raster&0x8000)decode_perspective();else decode_raster();
  for(unsigned y=0;y<=160;y++){
   uint32_t h=2166136261;
   for(unsigned k=0;k<22;k++){
    uint32_t v=g_video.raster[k];
    if(y&&k>=g_video.raster_first&&k<g_video.raster_first+g_video.raster_width)
     v=g_video.raster_lines[(y-1)*g_video.raster_width+k-g_video.raster_first];
    h=(h^v)*16777619;
   }
   if(h!=expected[f*161+y]){m[1]=f;m[2]=y;m[3]=h;m[4]=expected[f*161+y];m[0]=0xdead0002;for(;;);}
  }
 }
 m[1]="""
        + str(len(offsets))
        + """;m[0]=0x600d600d;for(;;);
}
"""
    )
    rom = build_program(
        out,
        [
            source,
            out / "assets.s",
            "src/sequence/race_projection.c",
            "src/sequence/attract_relative.c",
            "src/sequence/attract_raster_patch.c",
            "src/sequence/attract_oam.c",
        ],
    )
    with GbaOracle(rom, directory=out / "oracle") as o:
        for _ in range(900):
            o.run(60)
            result = struct.unpack("<5I", o.read(0x02000000, 20))
            if result[0] != 0xDEAD0001:
                break
    report = dict(
        passed=result[0] == 0x600D600D,
        source_raster_calls=calls,
        unique_rasters=len(offsets),
        scanlines_checked=len(expected),
        mailbox=list(result),
    )
    (out / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(report, flush=True)
    assert report["passed"], report


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--directory", type=Path, default=ROOT / "build/generated/playback")
    p.add_argument("selectors", nargs="+")
    a = p.parse_args()
    run(a.directory, a.selectors)
