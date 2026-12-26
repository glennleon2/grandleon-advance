"""Compare an original boss entry's idle opening with its native checkpoint.

The SNES entry is restored unmodified. Its persistent system bytes prepare the
native fixture before battle, including party sheets, settings and RNG seed.
Neither enemy HP nor combat cursors are written after battle starts. This
fixture covers the opening only; movie victories are separate source evidence.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import pickle

import toolpath  # noqa: F401
from cartridge import GAME
import battle_trace
from battle_field_regression import layout
from checkpoints import get_checkpoint
from emulator_test import emulator_lock, symbol
from native_layout import ElfLayout


def formation_difference(source, native):
    """Require identical enemy identities and seats before scoring behavior."""
    original = source.get("enemies")
    port = native.get("enemies")
    if original is None or port is None or len(original) != 8 or len(port) != 8:
        return "Missing eight-seat encounter identity"
    if original != port:
        return f"Encounter formation differs: SNES {original}, native {port}"
    return None


def entry_system_memory(reference, entry_state=None):
    """Keep party-changing entry scripts intact with a single earlier field seed."""
    if entry_state is None:
        return reference.with_suffix(".wram").read_bytes()
    metadata = json.loads(entry_state.with_suffix(".json").read_text())
    encounter = json.loads(reference.with_suffix(".json").read_text())
    memory = entry_state.with_suffix(".wram").read_bytes()
    if (
        len(memory) != 0x20000
        or memory[0x117] & 1
        or metadata["rom_patches"]
        or metadata["scene"] != encounter["scene"]
        or metadata["rom_sha256"] != encounter["rom_sha256"]
        or metadata["core_sha256"] != encounter["core_sha256"]
        or hashlib.sha256(memory).hexdigest() != metadata["wram_sha256"]
    ):
        raise ValueError(
            "Entry system seed must be an intact original field state in the encounter scene"
        )
    return memory


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--checkpoint", required=True)
    parser.add_argument("--reference", required=True, type=Path, help="SNES entry .state file")
    parser.add_argument("--frames", type=int, default=2000)
    parser.add_argument(
        "--entry-state",
        type=Path,
        help="Earlier original field .state for one-time seeding before party-changing staging",
    )
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument(
        "--script-trace",
        action="store_true",
        help="Retain track cursors and saved arena screen masks for staging diagnosis",
    )
    parser.add_argument(
        "--match-scheduler-phase",
        action="store_true",
        help="Prepare source $0027 before battle to match its prior encounter history",
    )
    args = parser.parse_args()
    checkpoint = get_checkpoint(args.checkpoint)
    if not args.checkpoint.startswith("boss-") or "magus" in args.checkpoint:
        parser.error("Select a non-Magus boss checkpoint")
    if args.frames < 100:
        parser.error("--frames must be at least 100")
    metadata = json.loads(args.reference.with_suffix(".json").read_text())
    if metadata["scene"] != checkpoint["scene"]:
        parser.error("Source entry and checkpoint must use the same encounter scene")
    args.out.mkdir(parents=True, exist_ok=True)
    cartridge = args.rom.read_bytes()
    image = ElfLayout(args.rom.with_suffix(".elf"))
    image.verify_cartridge(cartridge)
    symbols = image.symbols()
    for name in (
        "g_battle_trace",
        "g_battle_feet",
        "g_battle_view",
        "g_battle_grid",
        "g_battle_debug",
        "g_developer_debug",
        "g_battle_enemy_override",
        "g_world",
    ):
        if symbols.get(name) != symbol(args.rom.with_suffix(".sym"), name):
            raise ValueError(f"Native ELF/symbol mismatch for {name}")
    cartridge_hash = hashlib.sha256(cartridge).hexdigest()
    system = args.out.resolve() / "system.bin"
    entry_memory = entry_system_memory(args.reference, args.entry_state)
    system.write_bytes(entry_memory[0x2000:0x3000])
    scheduler_config = {"0x27": entry_memory[0x27]} if args.match_scheduler_phase else {}
    source, source_once = battle_trace.record_snes(
        {"state": str(args.reference.resolve().with_suffix("")), "script_trace": args.script_trace},
        args.frames,
    )
    offsets = layout(args.rom)
    with emulator_lock(wait_seconds=60):
        native, native_once = battle_trace.record_port(
            {
                "checkpoint": args.checkpoint,
                "system_state": str(system),
                "system_state_once": args.entry_state is not None,
                "formation_layout": offsets,
                "script_trace": args.script_trace,
                "config": scheduler_config,
            },
            args.frames,
            rom_path=args.rom,
        )
    if hashlib.sha256(args.rom.read_bytes()).hexdigest() != cartridge_hash:
        raise AssertionError("Cartridge changed during the matched replay")
    for name, data in (("snes", (source, source_once)), ("port", (native, native_once))):
        (args.out / (name + ".pkl")).write_bytes(pickle.dumps(data))
    mismatch = formation_difference(source_once, native_once)
    result = (
        dict(valid_setup=False, differences=[mismatch])
        if mismatch
        else battle_trace.compare(source, source_once, native, native_once, args.frames - 100)
    )
    result["formation"] = dict(snes=source_once.get("enemies"), native=native_once.get("enemies"))
    result["identity"] = dict(
        checkpoint=args.checkpoint,
        source_state_sha256=hashlib.sha256(args.reference.read_bytes()).hexdigest(),
        system_sha256=hashlib.sha256(system.read_bytes()).hexdigest(),
        cartridge_sha256=cartridge_hash,
    )
    result["identity"]["scheduler_phase"] = (
        entry_memory[0x27] if args.match_scheduler_phase else None
    )
    result["identity"]["entry_state_sha256"] = (
        hashlib.sha256(args.entry_state.read_bytes()).hexdigest() if args.entry_state else None
    )
    result["identity"]["system_seed_once"] = args.entry_state is not None
    if not mismatch:
        result["valid_setup"] = True
        result["differences"] = battle_trace.parity_differences(result)
    (args.out / "report.json").write_text(json.dumps(result, indent=2) + "\n")
    if mismatch:
        print(mismatch)
        return 2
    battle_trace.report(args.checkpoint, result)
    return int(bool(result["differences"]))


if __name__ == "__main__":
    raise SystemExit(main())
