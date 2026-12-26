"""Read-only original candy path from the retained genuine SNES checkpoint."""

from __future__ import annotations
import json
import hashlib
import toolpath  # noqa: F401
from roms import snes_rom
from snes_oracle import ROOT, SnesOracle


def word(r, at):
    return int.from_bytes(r[at : at + 2], "little")


def run():
    checkpoint = ROOT / "build/oracle/route-show-ready.state"
    oracle = SnesOracle(snes_rom())
    samples, captures = [], []

    def tick(keys=()):
        oracle.run(1, keys)
        r = oracle.wram()
        if word(r, 0x100) == 439:
            actors = []
            for index in (1, 3, 9, 31):
                off = index * 2
                actors.append(
                    dict(
                        actor=index,
                        fixed=[word(r, 0x1800 + off), word(r, 0x1880 + off)],
                        foot=[word(r, 0x1800 + off) >> 4, (word(r, 0x1880 + off) + 1) >> 4],
                        pc=word(r, 0x1180 + off),
                        action=r[0x1680 + off],
                        mode=r[0x1780 + off],
                        assembly=r[0x1301 + off],
                        facing=r[0x1600 + off],
                        velocity=[r[0x1900 + off], r[0x1980 + off]],
                        priority=list(r[0xC00 + off : 0xC02 + off]),
                        collision=list(r[0x1C80 + off : 0x1C82 + off]),
                    )
                )
            samples.append(
                dict(
                    frame=oracle.frame,
                    control=r[0x11F],
                    flags=r[0x10055],
                    actors=actors,
                    keys=list(keys),
                )
            )
        return r

    try:
        oracle.load(checkpoint)
        for keys, frames in ((("UP", "B"), 32), (("LEFT", "B"), 16), (("UP", "B"), 300)):
            for _ in range(frames):
                r = tick(keys)
                if word(r, 0x100) == 439 and not r[0x11F]:
                    break
            if word(r, 0x100) == 439 and not r[0x11F]:
                break
        else:
            raise AssertionError("Original route did not trigger the candy stop")
        for frame in range(3500):
            r = tick(("A",) if frame % 32 == 0 else ())
            marle = samples[-1]["actors"][1]
            if 400 <= marle["foot"][0] <= 445 and 105 <= marle["foot"][1] <= 128 and frame % 8 == 0:
                path = ROOT / "build/previews" / f"snes-candy-path-{frame}.png"
                oracle.screenshot(path)
                captures.append(str(path))
            if not r[0x10055] & 8 and r[0x11F] and not r[0x129]:
                break
        else:
            raise AssertionError("Original candy event did not release control")
        result = dict(
            source_rom_sha256=oracle.system["rom_sha256"],
            checkpoint_sha256=hashlib.sha256(checkpoint.read_bytes()).hexdigest(),
            samples=samples,
            captures=captures,
            scope="Original SNES controller-only approach and candy event; no live memory or ROM writes",
        )
        path = ROOT / "build/re/snes-candy-path.json"
        path.write_text(json.dumps(result, indent=2) + "\n")
        print(json.dumps(dict(samples=len(samples), captures=len(captures), report=str(path))))
        return result
    finally:
        oracle.close()


if __name__ == "__main__":
    run()
