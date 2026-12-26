"""Observe Gato's original song without changing ROM, WRAM or battle state."""

from __future__ import annotations
import json
import toolpath  # noqa: F401
from roms import snes_rom
from snes_oracle import ROOT, SnesOracle


def main():
    state = ROOT / "build/oracle/crossbow-gato-approach.state"
    core = SnesOracle(snes_rom())
    samples = []
    observed = False
    try:
        core.load(state)
        last_hp = None
        for _ in range(6000):
            core.run(1)
            ram = core.wram()
            hp = [
                int.from_bytes(ram[0x5E30 + i * 128 : 0x5E32 + i * 128], "little") for i in range(3)
            ]
            header = bytes(ram[0xAEE6:0xAEF2])
            if header == bytes.fromhex("030120393900003000000080"):
                observed = True
            if hp != last_hp:
                samples.append(
                    dict(
                        frame=core.frame,
                        hp=hp,
                        header=header.hex(),
                        rng=ram[0x26],
                        active_effect=ram[0xAE4D],
                        enemy_power=[ram[0x5E63 + i * 128] for i in range(3, 11)],
                        status=[ram[0x5E4A + i * 128 : 0x5E4D + i * 128].hex() for i in range(3)],
                    )
                )
                if (
                    observed
                    and last_hp is not None
                    and any(a - b == 1 for a, b in zip(last_hp, hp))
                ):
                    break
                last_hp = hp
        assert observed, "No original Gato song header observed"
        assert last_hp is not None and any(a - b == 1 for a, b in zip(last_hp, hp)), (
            "No one-HP song hit"
        )
        report = dict(
            **core.system,
            fixture=str(state),
            input="Neutral only",
            memory_writes=False,
            song_header="030120393900003000000080",
            samples=samples,
            checks=[
                "Original song header",
                "Song deals one HP",
                "No injected inputs or state changes",
            ],
        )
        out = ROOT / "build/re/snes-gato-song-report.json"
        out.write_text(json.dumps(report, indent=2) + "\n")
        print(json.dumps(dict(passed=True, samples=len(samples), report=str(out))))
    finally:
        core.close()


if __name__ == "__main__":
    main()
