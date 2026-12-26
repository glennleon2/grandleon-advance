"""Side-by-side sheets of tech captures from the SNES and the port.

tools/checks/snes_tech_lab.py --shots and tools/checks/tech_sweep_diff.py --shots save each
action's screen at the same frames after it opens (snes_tech_lab.CAPTURE_FRAMES)
as tNNN-FFFF.png. This writes one sheet per tech: a row per capture frame,
the SNES screen on the left and the port's on the right, both at their native
size, for reviewing colour, tinting, layering and sprite placement.

    python tools/checks/tech_visual_sheet.py build/re/tech-visual/snes build/re/tech-visual/port \
        --out build/re/tech-visual/sheets
"""

from __future__ import annotations

import argparse
import re
from pathlib import Path

from PIL import Image, ImageDraw
import toolpath  # noqa: F401

GAP = 4
LABEL = 12
BACKGROUND = (32, 32, 32)
TEXT = (230, 230, 230)
MISSING = (90, 0, 0)


def captures(folder: Path) -> dict[int, dict[int, Path]]:
    found: dict[int, dict[int, Path]] = {}
    for path in folder.glob("t*-*.png"):
        match = re.fullmatch(r"t(\d+)-(\d+)\.png", path.name)
        if match:
            found.setdefault(int(match[1]), {})[int(match[2])] = path
    return found


def sheet(tech: int, snes: dict[int, Path], port: dict[int, Path]) -> Image.Image:
    frames = sorted(set(snes) | set(port))
    left = [Image.open(snes[f]).convert("RGB") if f in snes else None for f in frames]
    right = [Image.open(port[f]).convert("RGB") if f in port else None for f in frames]
    left_width = max((i.width for i in left if i), default=256)
    right_width = max((i.width for i in right if i), default=240)
    row_height = max([i.height for i in left + right if i] or [224])
    width = left_width + right_width + GAP * 3
    out = Image.new("RGB", (width, LABEL + len(frames) * (row_height + LABEL + GAP)), BACKGROUND)
    draw = ImageDraw.Draw(out)
    draw.text((GAP, 0), f"tech {tech} (0x{tech:02X})   SNES | port", fill=TEXT)
    y = LABEL
    for frame, a, b in zip(frames, left, right):
        draw.text((GAP, y), f"+{frame} frames", fill=TEXT)
        y += LABEL
        for x, image, size in ((GAP, a, left_width), (GAP * 2 + left_width, b, right_width)):
            if image:
                out.paste(image, (x, y))
            else:
                draw.rectangle((x, y, x + size - 1, y + row_height - 1), fill=MISSING)
        y += row_height + GAP
    return out


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("snes", type=Path)
    parser.add_argument("port", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    snes, port = captures(args.snes), captures(args.port)
    args.out.mkdir(parents=True, exist_ok=True)
    for tech in sorted(set(snes) | set(port)):
        sheet(tech, snes.get(tech, {}), port.get(tech, {})).save(args.out / f"t{tech:03d}.png")
    print(f"{len(set(snes) | set(port))} sheets in {args.out}")


if __name__ == "__main__":
    main()
