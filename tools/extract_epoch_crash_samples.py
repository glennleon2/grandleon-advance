"""Recover the two Epoch crash (FF26) inputs that depend on SNES timing.

Both come from the oracle's per-update WRAM of the original sequence
(build/re/native-epoch-source, frames 31-1743), not from the recording:

* ct_epoch_scale_progress: per main-thread pass, how far C3/0307 (the ship
  scaler) had come when the next NMI arrived. Bits 0-6 count the calls of
  the current image whose ADC $27 had run (0x7F: no image begun since the
  last upload) and bit 7 is $21, the completed-image flag. The scaler runs in
  whatever CPU time the NMI leaves, and each row reads the live $27, so this
  decides the image. Entry 0 is the pass in the setup, entry n the pass after
  update n.
* ct_epoch_beam_draws: the lightning's draws through C3/02DD that read the
  PPU beam position, recovered by tools/epoch_entropy.py. Each is a 16-bit
  value and its carry, three bytes, in draw order.

src/sequence/epoch_crash_scale.c (epoch_crash_scale_pass) and the sequence host
consume them. Writes build/generated/epoch_crash_samples.c and .h.
"""

from __future__ import annotations

import argparse
import gzip
import hashlib
import json
from pathlib import Path

from extract_assets import ROOT, c_array
from epoch_entropy import recover

SOURCE = ROOT / "build/re/native-epoch-source"
FIRST_FRAME, LAST_FRAME = 31, 1743
SNAPSHOT_BYTES = 131072
SCALER_ROWS = 0x21  # C3/0307 sets $25 to 33 calls per image
READY = 0x80
IDLE = 0x7F  # no job begun since the last upload


def word(w, address):
    return w[address] | w[address + 1] << 8


class Scaler:
    """The control arithmetic of C3/0307 (src/sequence/epoch_crash_scale.c), without
    pixels: enough to tell which rows read $27 before an NMI."""

    def __init__(self, w):
        self.calls, self.active, self.finished, self.carry = 0, False, False, 0
        self.rows, self.acc, self.dst, self.end = (
            word(w, 0x25),
            word(w, 0x33),
            word(w, 0x2D),
            word(w, 0x37),
        )

    def begin(self, step):
        self.calls, self.active, self.finished = 0, True, False
        self.rows, self.acc, self.dst, self.carry = SCALER_ROWS, 0, 0x200, step >> 15

    def call(self, step, limit=0x400):
        """One C3/0309 call: DEC $25, ADC $27, then a row or the tail."""
        self.calls += 1
        self.rows = (self.rows - 1) & 0xFFFF
        if self.rows:
            self.acc = (self.acc + step + self.carry) & 0xFFFF
            offset = (self.acc >> 1) & 0xFFC0
            self.carry = int(offset >= limit)
            if (offset - limit) & 0x8000:
                self.dst += 32
                self.carry = 0
                return
        borrow = 1 - self.carry
        self.carry = int(self.end >= self.dst + borrow)
        self.end = self.dst
        self.finished = True

    def state(self):
        return self.rows, self.acc, self.dst


def advance_to(scaler, target, step, index):
    """Run calls until the scaler stands where the snapshot does: exactly, after
    a DEC $25 whose ADC $27 is still to come, or after an ADC $27 whose row is
    still to be written."""
    for _ in range(SCALER_ROWS + 1):
        rows, acc, dst = scaler.state()
        if target == (rows, acc, dst) or target == ((rows - 1) & 0xFFFF, acc, dst):
            return
        if scaler.finished:
            raise ValueError(f"Scaler finished before the state at frame {index}")
        scaler.call(step)
        rows, acc, dst = scaler.state()
        if target == (rows, acc, dst - 32):
            return
    raise ValueError(f"No scaler progress reaches frame {index}")


def progress(frames):
    """Rows whose ADC $27 ran before each NMI, and the completed-image flag.

    A snapshot can fall inside a row: after its DEC $25 but before ADC $27
    (the row reads the next update's $27), or after ADC $27 but before the
    row is written (the row already has its value). Both are resolved here.
    """
    scaler = Scaler(frames[FIRST_FRAME])
    samples = [READY if word(frames[FIRST_FRAME], 0x21) else 0]
    for index in range(FIRST_FRAME + 1, LAST_FRAME + 1):
        w = frames[index]
        step, ready = word(w, 0x27), word(w, 0x21)
        target = word(w, 0x25), word(w, 0x33), word(w, 0x2D)
        if ready not in (0, 1) or target[0] > SCALER_ROWS:
            raise ValueError(f"Unexpected scaler state at frame {index}")
        waiting = not scaler.active and scaler.state() == target
        if not waiting:
            if not scaler.active:
                scaler.begin(step)
            # A completed image has run its tail call; the matching below would
            # otherwise read the tail's DEC as a call still pending.
            while ready and not scaler.finished and scaler.calls <= SCALER_ROWS:
                scaler.call(step)
            if ready:
                if scaler.state() != target:
                    raise ValueError(f"Completed image does not match frame {index}")
            else:
                advance_to(scaler, target, step, index)
        if ready and scaler.active:
            if not scaler.finished:
                raise ValueError(f"Image ready before its rows at frame {index}")
            scaler.active = False
        if waiting and not ready:
            samples.append(IDLE)  # uploaded, next job not yet begun
        else:
            samples.append(scaler.calls | (READY if ready else 0))
    return samples


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def extract(out, source=SOURCE):
    out.mkdir(parents=True, exist_ok=True)
    inputs = {name: digest(source / name) for name in ("wram.bin.gz",)}
    inputs["tool"] = digest(__file__)
    inputs["entropy_tool"] = digest(Path(__file__).with_name("epoch_entropy.py"))
    manifest_path = out / "epoch-crash-samples-manifest.json"
    path = out / "epoch_crash_samples.c"
    header = out / "epoch_crash_samples.h"
    if manifest_path.exists() and path.exists() and header.exists():
        previous = json.loads(manifest_path.read_text())
        if previous.get("inputs") == inputs and previous.get("output_sha256") == digest(path):
            return previous
    raw = gzip.decompress((source / "wram.bin.gz").read_bytes())
    frames = [raw[at : at + SNAPSHOT_BYTES] for at in range(0, len(raw), SNAPSHOT_BYTES)]
    scale = progress(frames)
    draws, report = recover(source)
    header.write_text(
        "/* Generated by tools/extract_epoch_crash_samples.py. */\n"
        "#ifndef CTA_EPOCH_CRASH_SAMPLES_H\n#define CTA_EPOCH_CRASH_SAMPLES_H\n#include <stdint.h>\n"
        f"enum {{ CT_EPOCH_SCALE_PASSES = {len(scale)}, CT_EPOCH_BEAM_DRAW_BYTES = {len(draws)} }};\n"
        "/* Bits 0-6: calls of the image whose ADC $27 ran before the next NMI\n"
        "   (0x7F: none begun); bit 7: $21, the completed image. */\n"
        "extern const uint8_t ct_epoch_scale_progress[CT_EPOCH_SCALE_PASSES];\n"
        "/* Beam-dependent C3/02DD draws: 16-bit value, then carry. */\n"
        "extern const uint8_t ct_epoch_beam_draws[CT_EPOCH_BEAM_DRAW_BYTES];\n#endif\n"
    )
    text = [
        "/* Generated by tools/extract_epoch_crash_samples.py from the original\n"
        '   sequence\'s per-update WRAM. Local use only. */\n#include "epoch_crash_samples.h"\n',
        c_array("ct_epoch_scale_progress", "uint8_t", "[CT_EPOCH_SCALE_PASSES]", scale),
        c_array("ct_epoch_beam_draws", "uint8_t", "[CT_EPOCH_BEAM_DRAW_BYTES]", draws),
    ]
    path.write_text("".join(text))
    manifest = dict(
        inputs=inputs,
        scale_passes=len(scale),
        beam_draws=len(draws) // 3,
        beam_draw_bytes=len(draws),
        recovery=report,
        output_sha256=digest(path),
    )
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n")
    return manifest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated")
    print(json.dumps({k: v for k, v in extract(parser.parse_args().out).items() if k != "inputs"}))
