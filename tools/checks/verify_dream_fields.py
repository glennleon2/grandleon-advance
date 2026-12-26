"""Replay every converted DS static field on the actual emulated GBA PPU.

This admits packing, native lookup, priority, scrolling and blend registers.
The reference is the source-bound converter, not an independent DS emulator;
it does not establish field animation or playable quest completion.
"""

import hashlib
import json
import toolpath  # noqa: F401
from dream_field_assets import Sources
from extract_nds_assets import ROOT
from gba_oracle import GbaOracle
from gba_video import compose_preview


def run():
    rom = ROOT / "build/tests/dream-fields-proof.gba"
    identity = hashlib.sha256(rom.read_bytes()).hexdigest()
    ids = sorted(
        r["scene"]
        for r in json.loads((ROOT / "build/generated/nds/dream-routes.json").read_text())["scenes"]
    )
    sources = Sources()
    results = []
    with GbaOracle(rom=rom, directory=ROOT / "build/oracle/dream-fields-proof") as gba:

        def advance(keys, frames=12):
            gba.keys = keys
            for _ in range(frames):
                gba._run_one()

        advance(0, 60)
        for index, sid in enumerate(ids):
            if index:
                advance(0x100)
                advance(0)
            scene = sources.scene(sid)
            x, y, w, h = scene["camera"]
            for far in (0, 1):
                if far:
                    advance(0x80)
                    advance(0)
                state = gba.state()
                if state[20:23] != (sid, far, 0x4649454C):
                    raise AssertionError(f"Scene handshake failed: {sid}/{far}, {state[20:23]}")
                cx = x + (max(0, w - 240) if far else 0)
                cy = y + (max(0, h - 160) if far else 0)
                expected = compose_preview(
                    scene["video"], scene["layers"], scene["sizes"], cx, cy, 240, 160
                )
                width, height, pitch, raw = gba.video
                if (width, height) != (240, 160) or gba.pixel_format not in (0, 1, 2):
                    raise AssertionError("Unexpected video format")
                for py in range(160):
                    for px in range(240):
                        if gba.pixel_format == 1:
                            at = py * pitch + px * 4
                            b, g, r = raw[at : at + 3]
                        else:
                            at = py * pitch + px * 2
                            value = int.from_bytes(raw[at : at + 2], "little")
                            if gba.pixel_format == 2:
                                r, g, b = (
                                    (value >> 11) * 255 // 31,
                                    ((value >> 5) & 63) * 255 // 63,
                                    (value & 31) * 255 // 31,
                                )
                            else:
                                r, g, b = (
                                    ((value >> 10) & 31) * 255 // 31,
                                    ((value >> 5) & 31) * 255 // 31,
                                    (value & 31) * 255 // 31,
                                )
                        actual = (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10)
                        want = expected[py * 240 + px]
                        if actual != want:
                            gba.screenshot(ROOT / f"build/previews/dream-field-{sid}-failure.png")
                            raise AssertionError(
                                f"Scene {sid}, camera {cx},{cy}, pixel {px},{py}: {actual:04X}!={want:04X}"
                            )
                if not far and sid in (591, 592, 594, 595, 645, 646, 647, 661, 662):
                    gba.screenshot(ROOT / f"build/previews/dream-field-{sid}.png")
                results.append(dict(scene=sid, camera=[cx, cy], verified_pixels=38400))
            print(f"Verified DS field {sid}", flush=True)
    if hashlib.sha256(rom.read_bytes()).hexdigest() != identity:
        raise AssertionError("Cartridge changed during replay")
    report = dict(
        rom_sha256=identity,
        scene_count=len(ids),
        verified_pixels=len(results) * 38400,
        captures=results,
        emulator="mGBA libretro",
        scope="Static converted fields on native GBA PPU; no animation, actors or quest traversal claim",
    )
    (ROOT / "build/dream-fields-gba-verification.json").write_text(
        json.dumps(report, indent=2) + "\n"
    )
    print(json.dumps({k: v for k, v in report.items() if k != "captures"}))
    return report


if __name__ == "__main__":
    run()
