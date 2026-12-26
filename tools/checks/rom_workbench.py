"""Source-addressed ROM extraction and saved REA evidence lookup.

The USA image is verified by the existing strict loader. Every extraction has
source addresses, pointer bytes, ROM/decoded hashes and its codec recorded.
No target execution, ROM patching, network request or emulator is involved.
Run --help; generated files are restricted to ignored build/.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re

import toolpath  # noqa: F401
from roms import snes_rom
from extract_assets import ROOT, ROM_SHA256, read_rom
from lz import lz_decompress

REGISTRY = ROOT / "data/rom-tables.json"


def source_offset(address):
    """Require explicit C0..FF HiROM, or a deliberate file: offset selector."""
    value = str(address).strip()
    if value.lower().startswith("file:"):
        offset = int(value[5:], 0)
        if not 0 <= offset < 0x400000:
            raise ValueError("File offset must be inside the 4 MiB source ROM")
        return offset
    value = value.removeprefix("0x").removeprefix("0X").replace(":", "")
    if not re.fullmatch(r"[0-9a-fA-F]{6}", value):
        raise ValueError("Use an explicit HiROM address such as C6:FFE0 or file:0x6FFE0")
    numeric = int(value, 16)
    if not 0xC00000 <= numeric <= 0xFFFFFF:
        raise ValueError(
            "Only the source C0..FF HiROM mapping is accepted; mirrors and RAM are ambiguous"
        )
    return numeric - 0xC00000


def source_address(offset):
    if not 0 <= offset < 0x400000:
        raise ValueError("Offset outside source HiROM")
    return f"{0xC0 + (offset >> 16):02X}:{offset & 65535:04X}"


class RomWorkbench:
    def __init__(self, rom, tables=None):
        self.rom = rom
        self.digest = hashlib.sha256(rom).hexdigest()
        self.tables = tables if tables is not None else json.loads(REGISTRY.read_text())["tables"]
        self._packets = {}

    def span(self, offset, length):
        if (
            type(offset) is not int
            or type(length) is not int
            or length < 0
            or not 0 <= offset <= len(self.rom) - length
        ):
            raise ValueError("Requested source span leaves ROM")
        return bytes(self.rom[offset : offset + length])

    def raw(self, address, length):
        offset = source_offset(address)
        payload = self.span(offset, length)
        return payload, dict(
            rom_sha256=self.digest,
            source_address=source_address(offset),
            file_offset=offset,
            length=len(payload),
            sha256=hashlib.sha256(payload).hexdigest(),
            interpretation="Static ROM bytes; no runtime behavior inferred",
        )

    def entry(self, table, index):
        if table not in self.tables:
            raise ValueError(f"Unknown named table {table!r}; use tables to list the registry")
        spec = self.tables[table]
        if type(index) is not int or index < 0 or index >= spec.get("count", 65536):
            raise ValueError("Table index outside its declared bound")
        width = {"pointer16": 2, "pointer24": 3}.get(spec["kind"], spec.get("stride", 0))
        if not width:
            raise ValueError("Table needs a known entry width")
        offset = source_offset(spec["address"]) + width * index
        raw = self.span(offset, width)
        meta = dict(
            rom_sha256=self.digest,
            table=table,
            index=index,
            kind=spec["kind"],
            entry_address=source_address(offset),
            entry_file_offset=offset,
            entry_hex=raw.hex(),
            source_reference=spec["source"],
            index_bound=spec.get("count"),
            interpretation="Static table entry; no runtime behavior inferred",
        )
        if spec["kind"] == "record":
            return raw, meta
        target = int.from_bytes(raw, "little")
        if spec["kind"] == "pointer16":
            target |= spec["bank"] << 16
        if target in (0, 0xFFFFFF):
            raise ValueError("Null or absent-packet sentinel; no payload extracted")
        destination = source_offset(f"{target:06X}")
        meta.update(target_address=source_address(destination), target_file_offset=destination)
        return destination, meta

    def packet(self, table, index):
        destination, meta = self.entry(table, index)
        spec = self.tables[table]
        if spec.get("codec") != "ct-lz" or not isinstance(destination, int):
            raise ValueError("Named table is not a known CT LZ packet table")
        if destination not in self._packets:
            self._packets[destination] = lz_decompress(self.rom, destination, max_output=262144)
        payload = self._packets[destination]
        meta.update(
            codec="ct-lz",
            decoded_length=len(payload),
            decoded_sha256=hashlib.sha256(payload).hexdigest(),
            interpretation="Decoded original data; decompression does not establish execution or reachability",
        )
        return payload, meta


def evidence_index(directory, query=""):
    """Compact index only: never replay findings or execute target text."""
    matches = []
    for path in sorted(Path(directory).glob("rea*.json")):
        try:
            document = json.loads(path.read_text(encoding="utf-8-sig"))
        except (OSError, ValueError):
            continue
        pending, seen = [document], set()
        while pending:
            value = pending.pop()
            if isinstance(value, dict):
                ident = value.get("id", value.get("evidence_id", ""))
                if isinstance(ident, str) and ident.startswith("ev_") and ident not in seen:
                    seen.add(ident)
                    subject = value.get("subject") or {}
                    item = dict(
                        path=str(path.resolve()),
                        evidence_id=ident,
                        operation=value.get("operation", value.get("kind")),
                        subject=subject.get("local_path", subject.get("name")),
                        subject_sha256=(subject.get("digest") or {}).get("sha256"),
                    )
                    # Search original record text, but return only its identity.
                    if not query or query.lower() in json.dumps(value).lower():
                        matches.append(item)
                pending.extend(value.values())
            elif isinstance(value, list):
                pending.extend(value)
            elif isinstance(value, str) and value.lstrip().startswith("{"):
                try:
                    pending.append(json.loads(value))
                except ValueError:
                    pass
    return matches


def write_extraction(path, payload, metadata):
    path = Path(path).resolve()
    if not path.is_relative_to((ROOT / "build").resolve()):
        raise ValueError("ROM-derived output must stay inside the ignored build/ directory")
    sidecar = path.with_name(path.name + ".json")
    if path.exists() or sidecar.exists():
        raise ValueError(
            "Output exists; choose a new output path to preserve prior extraction evidence"
        )
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("xb") as stream:
        stream.write(payload)
    with sidecar.open("x", encoding="utf-8") as stream:
        json.dump(metadata, stream, indent=2)
        stream.write("\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=snes_rom())
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("tables", help="List named source tables and their documented provenance")
    raw = commands.add_parser("read", help="Read a bounded source-addressed byte span")
    raw.add_argument("address")
    raw.add_argument("length", type=lambda n: int(n, 0))
    raw.add_argument("--out", type=Path)
    for name in ("entry", "packet"):
        command = commands.add_parser(name)
        command.add_argument("table")
        command.add_argument("index", type=lambda n: int(n, 0))
        if name == "packet":
            command.add_argument("--out", type=Path)
    evidence = commands.add_parser(
        "evidence", help="Find saved REA records by source address, term or evidence ID"
    )
    evidence.add_argument("query", nargs="?", default="")
    args = parser.parse_args()
    if args.command == "tables":
        print(REGISTRY.read_text())
        return
    if args.command == "evidence":
        print(json.dumps(evidence_index(ROOT / "build/re", args.query), indent=2))
        return
    workbench = RomWorkbench(read_rom(args.rom))
    if workbench.digest != ROM_SHA256:
        raise ValueError("The workbench only accepts the verified source revision")
    if args.command == "entry":
        _, metadata = workbench.entry(args.table, args.index)
        print(json.dumps(metadata, indent=2))
        return
    payload, metadata = (
        workbench.raw(args.address, args.length)
        if args.command == "read"
        else workbench.packet(args.table, args.index)
    )
    if args.out:
        write_extraction(args.out, payload, metadata)
        metadata["output"] = str(args.out.resolve())
    else:
        metadata["preview_hex"] = payload[:64].hex(" ")
        metadata["preview_truncated"] = len(payload) > 64
    print(json.dumps(metadata, indent=2))


if __name__ == "__main__":
    main()
