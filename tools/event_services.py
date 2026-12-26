"""Shared registry of FF screen services and engine-owned script memory.

data/event-services.json is the one place to admit a service: it generates the
VM's dispatch table and supplies the static audit's status. Memory rows record
who consumes a script-visible address; `gap` rows are the known missing work.
"""

import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
REGISTRY = json.loads((ROOT / "data/event-services.json").read_text())


def _table():
    table = [REGISTRY["ff_default"]] * 256
    for row in REGISTRY["ff_selectors"]:
        for x in range(int(row["first"], 16), int(row["last"], 16) + 1):
            if table[x] is not REGISTRY["ff_default"]:
                raise ValueError(f"FF{x:02X} is registered twice")
            table[x] = row
    return table


FF_TABLE = _table()
MEMORY = [dict(r, first=int(r["first"], 16), last=int(r["last"], 16)) for r in REGISTRY["memory"]]


def ff_service(selector):
    return FF_TABLE[selector]


def memory_service(address):
    for row in MEMORY:
        if row["first"] <= address <= row["last"]:
            return row
    return None


def gaps():
    return [row for row in MEMORY if row["status"] == "gap"]


def generate_c():
    values = ",".join(f"EVENT_FF_{row['action']}" for row in FF_TABLE)
    return "const uint8_t event_ff_actions[256] = {\n" + values + "\n};\n"
