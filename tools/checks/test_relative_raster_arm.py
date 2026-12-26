"""Relative rasters expand exactly as their op 4 originals, on the cartridge's decoder.

For each display stream that stores op 6 rasters, src/sequence/attract.c's decoders run
on emulated ARM over every raster in order twice: once over the op 4 stream
the packer started from (`*.absolute.bin` beside the build), once over the
stored stream. After each raster the register row and every line the raster
writes, span results included, are hashed; both chains must agree everywhere.
"""

from __future__ import annotations

import json
import struct

import toolpath  # noqa: F401
from arm_program import build_program
from emulator_test import ROOT
from gba_oracle import GbaOracle
from stream_storage import stream_frames
from sequence_storage import unpack
import stream_relative_raster as rr
from stream_raster_patch import OP_RASTER_PATCH, apply_patch, command_end

G = ROOT / "build/generated"
OUT = ROOT / "build/relative-raster-test"
MAIL = 0x02000000
HASHES = 0x02010000
LIMIT = 16384


def rasters(stream):
    """(op, aligned block, lines written) for every raster, in stream order."""
    found = []
    kept = []
    for start, end in stream_frames(stream):
        at = start
        while at < end:
            op = stream[at]
            if op in (rr.OP_RASTER, rr.OP_RASTER_RELATIVE):
                raster = rr.parse(stream, at)
                count = rr.MAX_RUN if op == rr.OP_RASTER_RELATIVE else 255
                lines = (
                    rr.LINES
                    if raster["header"] & rr.PERSPECTIVE
                    else sum(head & count for head, _ in raster["runs"])
                )
                found.append((op, stream[(at + 4) & ~3 : raster["end"]], lines))
                at = raster["end"]
            elif op == OP_RASTER_PATCH:
                # Give the patched record back as the op 4 raster it stands for.
                apply_patch(stream, at, kept)
                record = struct.pack(f"<{len(kept)}I", *kept)
                raster = rr.parse(bytes((rr.OP_RASTER, 0, 0, 0)) + record, 0)
                lines = (
                    rr.LINES
                    if raster["header"] & rr.PERSPECTIVE
                    else sum(head & 255 for head, _ in raster["runs"])
                )
                found.append((rr.OP_RASTER, record, lines))
                at = command_end(stream, at)
            elif op == rr.OP_END:
                break
            else:
                at = rr._skip(stream, at)
    return found


def pairs():
    playback = G / "playback"
    manifest = json.loads((playback / "sequence-streams-manifest.json").read_text())
    specs = {
        s["selector"]: s
        for s in json.loads((ROOT / "data/sequence-streams.json").read_text())["streams"]
    }
    files = {
        r["selector"]: (playback / f"seq_stream_{r['selector'].lower()}.bin").read_bytes()
        for r in manifest["streams"]
    }
    for row in manifest["streams"]:
        selector = row["selector"]
        prefix = row.get("shared_prefix_bytes", 0)
        stored = (files[specs[selector]["share_prefix"]][:prefix] if prefix else b"") + files[
            selector
        ]
        yield (
            f"FF{selector}",
            (G / f"seq_stream_{selector.lower()}.absolute.bin").read_bytes(),
            unpack(stored),
        )


def run_chains(name, absolute, stored):
    a, b = rasters(absolute), rasters(stored)
    if len(a) != len(b) or len(a) > LIMIT:
        raise AssertionError(f"{name}: {len(a)} and {len(b)} rasters")
    if a == b:
        return dict(stream=name, rasters=len(a), relative=0)
    blob, offsets, flags, lines = bytearray(), [], [], []
    for chain in (a, b):
        for op, block, count in chain:
            offsets.append(len(blob))
            flags.append(int(op == rr.OP_RASTER_RELATIVE))
            lines.append(count)
            blob += block
    n = len(a)
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "blob.bin").write_bytes(bytes(blob))
    table = (
        struct.pack("<%dI" % len(offsets), *offsets)
        + struct.pack("<%dH" % len(lines), *lines)
        + bytes(flags)
    )
    (OUT / "table.bin").write_bytes(table)
    (OUT / "assets.s").write_text(
        '.section .rodata,"a",%progbits\n'
        f'.balign 4\n.global blob\nblob:\n.incbin "{(OUT / "blob.bin").as_posix()}"\n'
        f'.balign 4\n.global table\ntable:\n.incbin "{(OUT / "table.bin").as_posix()}"\n'
    )
    (OUT / "test.c").write_text(
        '''#include <stdint.h>
#include "platform.h"
#include "'''
        + (ROOT / "src/sequence/attract.c").as_posix()
        + """"
VideoState g_video;
extern const uint8_t blob[],table[];
void *memcpy(void *d,const void *s,unsigned n){uint8_t *p=d;const uint8_t *q=s;while(n--)*p++=*q++;return d;}
void platform_queue_copy(const void *s,volatile void *d,unsigned n){(void)s;(void)d;(void)n;for(;;);}
void platform_copy32(const void *s,volatile void *d,unsigned n){(void)s;(void)d;(void)n;for(;;);}
void platform_fill32(uint32_t v,volatile void *d,unsigned n){(void)v;(void)d;(void)n;for(;;);}
void audio_command(uint8_t a,uint8_t b,uint8_t c,uint8_t d){(void)a;(void)b;(void)c;(void)d;for(;;);}
void test(void){
 volatile uint32_t *m=(void *)"""
        + hex(MAIL)
        + """,*h=(void *)"""
        + hex(HASHES)
        + """;
 const uint32_t *offsets=(const uint32_t *)table;
 const uint16_t *counts=(const uint16_t *)(table+"""
        + str(8 * n)
        + """);
 const uint8_t *relative=table+"""
        + str(12 * n)
        + """;
 m[0]=0xdead0001;
 for(unsigned k=0;k<"""
        + str(2 * n)
        + """;k++){
  if(k%"""
        + str(n)
        + """==0)page=0;
  m[1]=k;
  pending_raster=(const uint32_t *)((uintptr_t)(blob+offsets[k])|relative[k]);
  decode_pending();
  uint32_t v=2166136261u;
  for(unsigned i=0;i<22;i++)v=(v^g_video.raster[i])*16777619u;
  for(unsigned y=0;y<160;y++){
   for(unsigned c=0;c<22;c++){
    unsigned relative_col=c-g_video.raster_first;
    uint32_t word=y<counts[k]&&relative_col<g_video.raster_width?
                  g_video.raster_lines[y*g_video.raster_width+relative_col]:g_video.raster[c];
    v=(v^word)*16777619u;
   }
  }
  h[k]=v;
 }
 m[0]=0x600d600d;for(;;);
}
"""
    )
    rom = build_program(
        OUT,
        [
            OUT / "test.c",
            OUT / "assets.s",
            "src/sequence/race_projection.c",
            "src/sequence/attract_relative.c",
            "src/sequence/attract_raster_patch.c",
            "src/sequence/attract_oam.c",
        ],
        optimize="-O2",
    )
    with GbaOracle(rom, directory=OUT / "oracle") as o:
        for _ in range(4000):
            o.run(60)
            if struct.unpack("<I", o.read(MAIL, 4))[0] != 0xDEAD0001:
                break
        mail = struct.unpack("<2I", o.read(MAIL, 8))
        hashes = struct.unpack("<%dI" % (2 * n), o.read(HASHES, 8 * n))
    if mail[0] != 0x600D600D:
        raise AssertionError(f"{name}: decoder stopped at raster {mail[1]}")
    bad = [k for k in range(n) if hashes[k] != hashes[n + k]]
    if bad:
        raise AssertionError(f"{name}: {len(bad)} rasters expand differently, first {bad[:5]}")
    return dict(stream=name, rasters=n, relative=sum(flags[n:]))


def main():
    results = [run_chains(*pair) for pair in pairs()]
    for result in results:
        print(json.dumps(result))
    print("passed")


if __name__ == "__main__":
    main()
