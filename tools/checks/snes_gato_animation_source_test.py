"""Read the original song's OAM/palette/mover state from a genuine battle.

This is supplementary validation of direct ROM extraction. It uses only
neutral ordinary controller input and read-only state inspection. Neither
original game memory nor the source ROM is modified.
"""

from __future__ import annotations

import ctypes as C
import hashlib
import json

import toolpath  # noqa: F401
from roms import snes_rom
from extract_assets import ROOT, read_rom
from extract_battle_animation_assets import gato_song_effect
from snes_oracle import SnesOracle
from snes_state import SnesState
import sprites


def ppu(core: SnesOracle) -> SnesState:
    buffer = C.create_string_buffer(core.lib.retro_serialize_size())
    if not core.lib.retro_serialize(buffer, len(buffer)):
        raise AssertionError("Original PPU serialization failed")
    return SnesState(buffer.raw)


def main() -> None:
    seed = ROOT / "build/oracle/gato-song-source-birth.state"
    core = SnesOracle(snes_rom())
    rows = []
    sample = None
    try:
        core.load(seed)
        birth = core.frame
        for _ in range(320):
            ram = core.wram()
            state = ppu(core)
            row = dict(
                relative=core.frame - birth,
                action=ram[0xA013],
                pose=list(ram[0x9907:0x9912]),
                facing=list(ram[0x96DB:0x96E6]),
                frame=list(ram[0xA2C0:0xA2C8]),
                dwell=list(ram[0xA1B0:0xA1B8]),
                draw=list(ram[0xA1D8:0xA1E0]),
                move=list(ram[0xA342:0xA34A]),
                phase=list(ram[0xA31C:0xA324]),
                left=list(ram[0xA644:0xA64C]),
                divider=list(ram[0xA2F6:0xA2FE]),
                done=list(ram[0xA1E0:0xA1E8]),
                x=list(ram[0xA240:0xA250:2]),
                y=list(ram[0xA250:0xA260:2]),
                oam=[
                    dict(
                        index=i,
                        **{
                            k: state.ppu[f"OBJ{i}.{k}"]
                            for k in (
                                "HPos",
                                "VPos",
                                "Name",
                                "Palette",
                                "Priority",
                                "Size",
                                "HFlip",
                                "VFlip",
                            )
                        },
                    )
                    for i in range(128)
                    if 0xC0 <= state.ppu[f"OBJ{i}.Name"] < 0x180 and state.ppu[f"OBJ{i}.VPos"] < 224
                ],
            )
            rows.append(row)
            if sample is None and ram[0xA1D8] and row["oam"]:
                sample = dict(
                    relative=row["relative"],
                    palette=state.cgram[128:144],
                    cells={
                        str(tile): bytes(
                            state.vram[tile * 32 : (tile + 2) * 32]
                            + state.vram[(tile + 16) * 32 : (tile + 18) * 32]
                        ).hex()
                        for tile in (0xE6, 0xE8, 0xEA)
                    },
                )
            if core.frame > birth and not ram[0xA013]:
                break
            core.run(1)
        else:
            raise AssertionError("Original song did not finish")
        assert sample, "No original musical note OAM observed"
        assert rows[-1]["relative"] in range(308, 313), "Unexpected original action span"
        assert rows[-1]["draw"][:5] == [0] * 5, "Original note draw flags survive cleanup"
        atlas = gato_song_effect(read_rom())
        for index, tile in enumerate(atlas["tile_codes"]):
            packed = bytearray()
            for raster in sprites.decode_tiles(bytes.fromhex(sample["cells"][str(tile)]), 4):
                packed.extend(raster[x] | raster[x + 1] << 4 for x in range(0, 64, 2))
            assert bytes(packed) == atlas["tiles"][index], (
                f"Original note cell {tile:X} differs from direct ROM extraction"
            )
        for index in (9, 11, 12):
            assert sample["palette"][index] == atlas["palette"][index], (
                f"Original note colour{index} differs"
            )
        report = dict(
            source=core.system,
            seed=str(seed),
            seed_sha256=hashlib.sha256(seed.read_bytes()).hexdigest(),
            memory_writes=False,
            controller="Neutral only",
            sample=sample,
            rows=rows,
            checks=[
                "Original action completes",
                "Five note flags clear",
                "All three original 16x16 VRAM note cells match direct ROM extraction",
                "All used palette colours 9/11/12 match original CGRAM",
            ],
        )
        output = ROOT / "build/re/gato-song-source-detail.json"
        output.write_text(json.dumps(report, indent=2) + "\n")
        print(
            json.dumps(
                dict(
                    report=str(output),
                    span=rows[-1]["relative"],
                    palette=sample["palette"],
                    sample=sample["relative"],
                )
            )
        )
    finally:
        core.close()


if __name__ == "__main__":
    main()
