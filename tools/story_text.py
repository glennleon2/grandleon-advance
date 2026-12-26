"""Bind DS story wording to the original event VM's message keys.

Atel script IDs and message indices are shared between releases. Each
table binding is established by B8 instructions in the two local ROMs.
Only text changes; the SNES event programs and choice results stay intact.
"""

from __future__ import annotations

from collections import defaultdict
import json
import re

import ds_names
from dream_content import ARM9_SHA
from dialogue_restoration import restore
from dream_text import adapt_instructions, decode, message_buttons, message_characters
from extract_nds_assets import ROOT, sha256, write_json
from nds_dungeons import script_header
from nds_events import instruction_length, message_banks
from dialogue_layout import choice_layout, flow_text

CHOICE_OPS = (0xC0, 0xC3, 0xC4)
NUMBER_TOKEN = re.compile("\x01[\x0d-\x0f]")


def instructions(data):
    """Read each declared function segment without crossing opaque tails."""
    header = script_header(data)
    starts = header["distinct_function_starts"]
    for start, end in zip(starts, starts[1:] + [len(data)]):
        offset = start
        while offset < end:
            size = instruction_length(data, offset)
            if size is None or offset + size > end:
                break
            yield data[offset : offset + size]
            offset += size


class StoryText:
    def __init__(self, scenes):
        self.root = ROOT / "build/generated/nds"
        self.inventory = {
            row["path"]: row for row in json.loads((self.root / "filesystem.json").read_text())
        }
        arm9 = (ROOT / "build/re/nds/arm9-decoded.bin").read_bytes()
        if sha256(arm9) != ARM9_SHA:
            raise ValueError("Changed DS message bank bindings")
        self.characters = message_characters(self.source("msg/big/msgcmn.fnt"))
        self.banks = message_banks(arm9, self.root / "messages")
        self.bindings = defaultdict(set)
        self.choices = defaultdict(set)
        self.witnesses = []
        for scene in scenes:
            self.bind_scene(scene)
        if any(len(banks) != 1 for banks in self.bindings.values()):
            raise ValueError("Ambiguous SNES to DS message bank binding")
        self.tables = {}

    def source(self, path):
        data = (self.root / "nitrofs" / path).read_bytes()
        if sha256(data) != self.inventory[path]["sha256"]:
            raise ValueError(f"Changed DS story source: {path}")
        return data

    def bind_scene(self, scene):
        if not scene["tables"]:
            return
        path = f"PS_BIN/Atel/Atel_{scene['script']:04d}.dat"
        rows = list(instructions(self.source(path)))
        banks = {row[1] for row in rows if row[0] == 0xB8}
        if len(scene["tables"]) != 1 or len(banks) != 1:
            raise ValueError(f"Ambiguous story script bank: {scene['script']}")
        table = scene["tables"][0]
        bank = next(iter(banks))
        self.bindings[table].add(bank)
        for row in rows:
            if row[0] in CHOICE_OPS:
                self.choices[table, int.from_bytes(row[1:3], "little")].add(row[3])
        self.witnesses.append(
            dict(
                scene=scene["scene"],
                script=scene["script"],
                table=table,
                bank=bank,
                ds_script_sha256=self.inventory[path]["sha256"],
                snes_script_sha256=scene["sha256"],
            )
        )

    def message(self, table, index, original, choice_flags=()):
        (bank,) = self.bindings[table]
        name = self.banks[bank]["table"]
        if name not in self.tables:
            data = self.source(f"msg/big/{name}.msg")
            rows = json.loads((self.root / "messages" / f"{name}.json").read_text())["rows"]
            for row in rows:
                raw = bytes.fromhex(row["raw_hex"])
                offset = row["file_offset"]
                if data[offset : offset + len(raw)] != raw:
                    raise ValueError("DS story message differs from source payload")
            self.tables[name] = rows
        row = self.tables[name][index]
        value, unknown = decode(
            bytes.fromhex(row["raw_hex"]),
            self.characters,
            button_labels=message_buttons(name, index),
        )
        if unknown:
            raise ValueError(f"Unsupported DS story control: {name}:{index}: {unknown}")
        value = restore(name, index, value)
        value = adapt_instructions(value, name, index)
        # SNES CA supplies a category-local item ID in local 00; it does
        # not supply the packed DS award selector used by bonus scenes.
        value = value.replace("\x01\x21", "\x01\x1f")
        numbers = iter(NUMBER_TOKEN.findall(original))
        if len(NUMBER_TOKEN.findall(value)) != len(NUMBER_TOKEN.findall(original)):
            raise ValueError(f"Different story numeric parameters: {name}:{index}")
        value = NUMBER_TOKEN.sub(lambda match: next(numbers), value)
        if len(choice_flags) > 1:
            raise ValueError(f"Ambiguous SNES choice flags: {name}:{index}")
        for flags in choice_flags:
            source_flags = self.choices[table, index]
            if len(source_flags) != 1:
                raise ValueError(f"Ambiguous DS choice flags: {name}:{index}")
            try:
                value = choice_layout(value, next(iter(source_flags)), flags)
            except ValueError as error:
                raise ValueError(f"{name}:{index}: {error}; {value!r}") from error
        return flow_text(ds_names.rename_ds_text(value))

    def report(self, count):
        write_json(
            self.root / "story-text.json",
            dict(
                converted_messages=count,
                unconverted_messages=0,
                bindings={
                    f"{table:06X}": next(iter(banks))
                    for table, banks in sorted(self.bindings.items())
                },
                witnesses=self.witnesses,
                source="Verified local English DS ROM message banks; original SNES event keys",
                adaptations=[
                    "SNES item and numeric parameter bindings",
                    "SNES choice result lines with DS option order",
                    "Existing shared renamed-character and Epoch tokens",
                ],
            ),
        )
