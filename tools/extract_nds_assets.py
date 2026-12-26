"""Read-only extraction of the supplied USA DS cartridge into ignored build data.

No external modules are required. File offsets, hashes, text pointer indices and
uninterpreted control bytes are retained so derived rows can be checked against
the cartridge. This is an extraction tool, not a DS runtime or GBA asset linker.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import struct
from roms import SHA256, nds_rom

ROOT = Path(__file__).resolve().parents[1]
ROM_SHA256 = SHA256[".nds"]


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def write_json(path: Path, value) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


class NdsRom:
    def __init__(self, path: Path, verify: bool = True):
        self.path = path.resolve()
        self.data = self.path.read_bytes()
        self.sha256 = sha256(self.data)
        if verify and self.sha256 != ROM_SHA256:
            raise ValueError(f"Unexpected USA DS ROM SHA256: {self.sha256}")
        if len(self.data) < 0x200:
            raise ValueError("Truncated DS header")
        self.files: list[dict] = []
        self._parse_filesystem()
        self.by_path = {row["path"]: row for row in self.files}

    def region(self, offset: int, size: int) -> bytes:
        if offset < 0 or size < 0 or offset + size > len(self.data):
            raise ValueError(f"Invalid ROM region {offset:#x}+{size:#x}")
        return self.data[offset : offset + size]

    def u32(self, offset: int) -> int:
        return struct.unpack("<I", self.region(offset, 4))[0]

    def _parse_filesystem(self) -> None:
        fnt = self.region(self.u32(0x40), self.u32(0x44))
        fat = self.region(self.u32(0x48), self.u32(0x4C))
        if len(fnt) < 8 or len(fat) % 8:
            raise ValueError("Invalid NitroFS tables")
        directory_count = struct.unpack_from("<H", fnt, 6)[0]
        seen_dirs: set[int] = set()
        seen_files: set[int] = set()

        def walk(directory_id: int, prefix: str) -> None:
            index = directory_id - 0xF000
            if not 0 <= index < directory_count or directory_id in seen_dirs:
                raise ValueError("Invalid or repeated NitroFS directory")
            seen_dirs.add(directory_id)
            offset, file_id, _ = struct.unpack_from("<IHH", fnt, index * 8)
            while True:
                if offset >= len(fnt):
                    raise ValueError("Truncated NitroFS directory")
                length = fnt[offset]
                offset += 1
                if not length:
                    break
                size = length & 127
                name_bytes = fnt[offset : offset + size]
                if not size or len(name_bytes) != size:
                    raise ValueError("Invalid NitroFS filename")
                name = name_bytes.decode("ascii")
                if name in (".", "..") or "/" in name or "\\" in name or ":" in name:
                    raise ValueError("Unsafe NitroFS filename")
                offset += size
                if length & 128:
                    child = struct.unpack_from("<H", fnt, offset)[0]
                    offset += 2
                    walk(child, prefix + name + "/")
                else:
                    if file_id in seen_files or file_id * 8 + 8 > len(fat):
                        raise ValueError("Invalid or repeated NitroFS file ID")
                    seen_files.add(file_id)
                    start, end = struct.unpack_from("<II", fat, file_id * 8)
                    payload = self.region(start, end - start)
                    self.files.append(
                        dict(
                            id=file_id,
                            path=prefix + name,
                            rom_offset=start,
                            size=len(payload),
                            sha256=sha256(payload),
                        )
                    )
                    file_id += 1

        walk(0xF000, "")
        if len(seen_dirs) != directory_count:
            raise ValueError("Unreachable NitroFS directories")
        self.fat = [struct.unpack_from("<II", fat, i) for i in range(0, len(fat), 8)]

    def read(self, path: str) -> bytes:
        row = self.by_path[path]
        return self.region(row["rom_offset"], row["size"])

    def provenance(self, path: str) -> dict:
        return dict(self.by_path[path])

    def programs(self) -> tuple[list[dict], dict[str, bytes]]:
        rows, payloads = [], {}
        for cpu, header in (("arm9", 0x20), ("arm7", 0x30)):
            offset, entry, load, size = struct.unpack_from("<4I", self.data, header)
            name = cpu + ".bin"
            data = self.region(offset, size)
            rows.append(
                dict(
                    path=name,
                    rom_offset=offset,
                    size=size,
                    load_address=load,
                    entry_point=entry,
                    sha256=sha256(data),
                    kind="main-program",
                )
            )
            payloads[name] = data
        offset, size = self.u32(0x50), self.u32(0x54)
        table = self.region(offset, size)
        if size % 32:
            raise ValueError("Invalid ARM9 overlay table")
        for pos in range(0, size, 32):
            oid, ram, size, bss, init_start, init_end, fid, flags = struct.unpack_from(
                "<8I", table, pos
            )
            start, end = self.fat[fid]
            data = self.region(start, end - start)
            name = f"overlay_{oid:02d}.bin"
            rows.append(
                dict(
                    path=name,
                    id=oid,
                    file_id=fid,
                    rom_offset=start,
                    size=len(data),
                    ram_size=size,
                    load_address=ram,
                    bss_size=bss,
                    initializer_range=[init_start, init_end],
                    flags=flags,
                    compressed=bool(flags & 0x01000000),
                    sha256=sha256(data),
                    kind="overlay",
                )
            )
            payloads[name] = data
        return rows, payloads


class MessageDecoder:
    def __init__(self, font: bytes):
        if font[4:8] != b"FONT" or len(font) < 0x10C:
            raise ValueError("Invalid font character map")
        self.characters = {}
        # Printable ASCII is a directly checkable part of the ROM's font map.
        # Other glyphs stay explicit; do not invent control-byte semantics.
        for code in range(32, 127):
            glyph = struct.unpack_from("<H", font, 12 + code * 2)[0]
            if glyph != 0xFFFF:
                self.characters[glyph] = chr(code)

    def decode(self, raw: bytes) -> str:
        text = []
        pos = 0
        while pos < len(raw):
            code = raw[pos]
            pos += 1
            if code == 2:
                if pos != len(raw):
                    raise ValueError("Embedded string terminator")
                break
            if code == 0x11:
                text.append("\n")
            elif code >= 0xC0:
                # Unknown controls have unknown operand lengths. Preserve each
                # byte independently rather than swallowing a following glyph.
                text.append(f"<BYTE_{code:02X}>")
            else:
                text.append(self.characters.get(code, f"<GLYPH_{code:02X}>"))
        return "".join(text)

    def parse(self, data: bytes, source: dict) -> dict:
        if len(data) < 16 or data[4:8] != b"TEXT":
            raise ValueError("Invalid TEXT message")
        packed, declared = struct.unpack_from("<II", data, 8)
        slots, count = packed & 0xFF, packed >> 8
        if slots != 4 or declared != len(data):
            raise ValueError("Unsupported TEXT layout or size mismatch")
        table_end = 16 + slots * count * 4
        if table_end > len(data):
            raise ValueError("Truncated message pointer table")
        pointers = list(struct.unpack_from(f"<{slots * count}I", data, 16))
        if not pointers or pointers[0] != table_end:
            raise ValueError("Unexpected message payload start")
        if any(p < table_end or p >= len(data) for p in pointers) or pointers != sorted(pointers):
            raise ValueError("Invalid message pointer")
        ends = pointers[1:] + [len(data)]
        rows = []
        for index in range(count):
            i = index * slots + 1  # Observed English slot; slot 3 contains French.
            start, end = pointers[i], ends[i]
            raw = data[start:end]
            if not raw or raw[-1] != 2:
                raise ValueError("Unterminated message")
            rows.append(
                dict(
                    index=index,
                    text=self.decode(raw),
                    raw_hex=raw.hex(),
                    file_offset=start,
                    byte_length=end - start,
                    rom_offset=source["rom_offset"] + start,
                )
            )
        return dict(source=source, slot=1, count=count, rows=rows)


def extract(rom_path: Path, out: Path, evidence_dir: Path) -> dict:
    rom = NdsRom(rom_path)
    out.mkdir(parents=True, exist_ok=True)
    evidence_dir.mkdir(parents=True, exist_ok=True)
    raw_dir = out / "nitrofs"
    for row in rom.files:
        target = raw_dir.joinpath(*PurePosixPath(row["path"]).parts)
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(rom.read(row["path"]))
    write_json(out / "filesystem.json", rom.files)
    programs, payloads = rom.programs()
    for name, payload in payloads.items():
        (evidence_dir / name).write_bytes(payload)
    write_json(evidence_dir / "programs.json", programs)
    decoder = MessageDecoder(rom.read("msg/big/msgcmn.fnt"))
    messages = {}
    for row in rom.files:
        if row["path"].startswith("msg/big/") and row["path"].endswith(".msg"):
            name = PurePosixPath(row["path"]).stem
            messages[name] = decoder.parse(rom.read(row["path"]), row)
            write_json(out / "messages" / (name + ".json"), messages[name])

    def rows(name):
        return messages[name]["rows"]

    from nds_program import decode_programs, combat_tables, bestiary_tables

    decoded = decode_programs(programs, payloads, evidence_dir)
    enemies = combat_tables(decoded["arm9.bin"], messages, out)
    bestiary_tables(decoded["overlay_18.bin"], messages, enemies, out)
    # Name/description/detail/subtitle rows share their 347-row source layout.
    # Encyclopedia labels are a separate ordering, and acquisition text has a
    # different tail: keep those catalogs separate rather than assuming a join.
    items = []
    for entry in rows("item"):
        i = entry["index"]
        record = dict(name_index=i, name=entry)
        for key, name in (
            ("description", "item_mes"),
            ("details", "item_mes2"),
            ("subtitle", "item_sub"),
        ):
            record[key] = rows(name)[i] if i < len(rows(name)) else None
        items.append(record)
    write_json(
        out / "items.json",
        dict(
            entries=items,
            limitation="Text IDs are not packed inventory IDs. Acquisition and guide labels remain in separate source tables.",
        ),
    )
    write_json(
        out / "item-guide.json",
        dict(
            encyclopedia_labels=messages["ex_item"],
            acquisition=messages["ex_itemget"],
            limitation="ex_item includes treasure/reward labels as well as item names; it is not the inventory ordering.",
        ),
    )
    write_json(
        out / "guide-ui.json",
        {name: messages[name] for name in ("zukan", "extra", "menu", "start", "system")},
    )
    from nds_dungeons import dungeon_assets

    dungeon_assets(rom, messages, out)
    manifest = dict(
        schema_version=1,
        source=dict(
            path=rom.path.name,
            sha256=rom.sha256,
            size=len(rom.data),
            title=rom.data[:12].rstrip(b"\0").decode("ascii"),
            game_code=rom.data[12:16].decode("ascii"),
        ),
        named_files=len(rom.files),
        fat_entries=len(rom.fat),
        message_tables={name: value["count"] for name, value in messages.items()},
        extraction="read-only source; complete named NitroFS payloads and ARM9 overlays",
        limits=[
            "Text observations alone do not prove unlock logic or runtime control flow.",
            "Unknown control/glyph codes are retained in text and raw_hex.",
            "Map, enemy, item, and bestiary IDs are separate domains.",
        ],
    )
    write_json(out / "manifest.json", manifest)
    from decode_nds_content import decode_content

    decode_content(out, evidence_dir, rom=rom, decoded=decoded)
    return manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=nds_rom())
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated/nds")
    parser.add_argument("--evidence-dir", type=Path, default=ROOT / "build/re/nds")
    args = parser.parse_args()
    result = extract(args.rom, args.out, args.evidence_dir)
    print(
        json.dumps(
            {
                key: result[key]
                for key in ("source", "named_files", "fat_entries", "message_tables")
            },
            indent=2,
        )
    )


if __name__ == "__main__":
    main()
