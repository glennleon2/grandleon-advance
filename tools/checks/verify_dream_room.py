"""Compare actual GBA PPU output to the DS room's independently decoded pixels."""

import hashlib
import json
from PIL import Image
import toolpath  # noqa: F401
from dream_room import extract
from extract_nds_assets import ROOT
from gba_oracle import GbaOracle


def run():
    rom = ROOT / "build/tests/dream-room-proof.gba"
    identity = hashlib.sha256(rom.read_bytes()).hexdigest()
    source = extract()["pixels"]
    captures = []
    with GbaOracle(rom=rom, directory=ROOT / "build/oracle/dream-room-proof") as gba:
        for y, keys in [(0, 0), (96, 0x80)]:
            gba.keys = keys
            for _ in range(60):
                gba._run_one()
            path = ROOT / f"build/previews/dream-room-gba-y{y}.png"
            gba.screenshot(path)
            image = Image.open(path).convert("RGB")
            if image.size != (240, 160):
                raise AssertionError("Incorrect GBA viewport")
            for sy in range(160):
                for sx in range(240):
                    word = source[(sy + y) * 256 + sx + 8]
                    expected = (word & 31, word >> 5 & 31, word >> 10 & 31)
                    actual = tuple(c >> 3 for c in image.getpixel((sx, sy)))
                    if actual != expected:
                        raise AssertionError(
                            f"GBA room pixel differs at camera{y}, {sx},{sy}: {actual}!={expected}"
                        )
            captures.append(dict(camera_y=y, path=str(path), verified_pixels=240 * 160))
    if hashlib.sha256(rom.read_bytes()).hexdigest() != identity:
        raise AssertionError("Cartridge changed during replay")
    result = dict(
        rom_sha256=identity,
        verified_pixels=76800,
        captures=captures,
        emulator="mGBA libretro",
        scope="Static source room only; no playable encounter or route claim",
    )
    (ROOT / "build/dream-room-gba-verification.json").write_text(
        json.dumps(result, indent=2) + "\n"
    )
    print(json.dumps(result, indent=2))
    return result


if __name__ == "__main__":
    run()
