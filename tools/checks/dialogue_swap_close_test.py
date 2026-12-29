"""Closing message windows retain their L/R-selected edge through the final frame."""

import argparse
import json
from pathlib import Path

import toolpath  # noqa: F401
import battle_field_regression as field
from cartridge import GAME, ROOT
from early_scene_test import make_real_seed
from emulator_test import symbol
from gba_oracle import GbaOracle
from leene_route_test import A, L, R, CASES, FairProbe, fixture_save


def run(rom, out):
    out.mkdir(parents=True, exist_ok=True)
    symbols = rom.with_suffix(".sym")
    boot = symbol(symbols, "g_boot_debug")
    band = symbol(symbols, "dialogue_band")
    closing = symbol(symbols, "dialogue_closing")
    field.LAYOUT["side_swap"] = "(unsigned)&((WorldState*)0)->dialogue_side_swap"
    side = symbol(symbols, "g_world") + field.layout(rom)["side_swap"]
    seed, _ = make_real_seed(boot)
    case = next(case for case in CASES if case.name == "lunch")
    save, _ = fixture_save(seed, case)
    report = []
    for key in (L, R):
        samples, failures = [], []
        with GbaOracle(rom) as oracle:
            oracle.load_battery_save(save)
            probe = FairProbe(oracle, boot, case)
            probe.start_menu()
            probe.pulse(A)
            probe.until(lambda: probe.clean()[25] == case.scene)
            probe.step(0, 24)
            probe.pulse(A)
            probe.say_until("Yum!")
            for page in range(8):
                probe.ready_page()
                if not oracle.read(side, 1)[0]:
                    probe.pulse(key)
                oracle.screenshot(out / f"{key}-{page}-open.png")
                probe.step(A)
                for frame in range(30):
                    row = dict(
                        page=page,
                        frame=frame,
                        band=oracle.read(band, 1)[0],
                        closing=oracle.read(closing, 1)[0],
                        side=oracle.read(side, 1)[0],
                    )
                    if row["closing"] and row["band"]:
                        samples.append(row)
                        if row["side"] != 1:
                            failures.append(row)
                            oracle.screenshot(out / f"{key}-{page}-{frame}-wrong-edge.png")
                    probe.step()
                if not probe.dialogue():
                    break
            assert samples, "No closing window frames were observed"
            report.append(dict(key=key, closing_frames=len(samples), failures=failures))
    (out / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report))
    assert all(not row["failures"] for row in report), "Closing window changed edge"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--out", type=Path, default=ROOT / "build/dialogue-swap-close")
    args = parser.parse_args()
    run(args.rom, args.out)
