"""Derive data/story-timeline.json from the original field programs.

Every source story write (opcode 5A) is paired with the persistent bit, byte and
inventory writes in the same event function. Developer checkpoints replay those
deltas up to their story value. Linear scan: branch-exclusive writes share a
function, so transient work bytes and alternative routes are excluded below.
Writes outside story-advancing functions are local room state and stay unset.

    python tools/checks/story_timeline.py          write the data file
    python tools/checks/story_timeline.py --check  fail if it differs from the ROM
"""

from __future__ import annotations

import argparse
import json
import sys

import toolpath  # noqa: F401
from extract_assets import ROOT, read_rom

sys.path.insert(0, str(ROOT / "third_party/belthasar/assets"))
import script
import world_script_walk

OUTPUT = ROOT / "data/story-timeline.json"
# Field working bytes: gate transit, screen state, cutscene counters and the
# trial's/Blackbird's per-route records. None describes story progress.
# $1F0 bits 4/5 select the Arris Dome recording's world load (the 2300 A.D.
# world script tests bit 4 and loads the globe); saves after it hold only bit 0.
TRANSIENT = {
    0x050,
    0x059,
    0x05B,
    0x062,
    0x0B5,
    0x0B6,
    0x0B7,
    0x0B8,
    0x0C7,
    0x0C8,
    0x0C9,
    0x0DB,
    0x0E0,
    0x15C,
    0x16E,
    0x1AA,
    0x1ED,
    0x1F0,
}
# $7F:01F0-01FF are mirrored at $1BA7-$1BB6 while a world map runs. A bit an
# era script clears with op 15 is a one-shot trigger: a field program sets it
# and the next visit to that world plays the cutscene and clears it (the 2300
# A.D. script's bit 0 of $1F3 is the attract demo's flyover into location
# 433). A checkpoint never stands between the set and the clear.
WORLD_STORY_FLAGS = 0x1BA7
# Execution-room escape: the same story value as the supervisor route's scene 29.
ALTERNATIVE = {(30, 0x92)}
# Persistent clears made by functions that write no story value, placed at the
# story value that follows them. Scene 28's bridge function clears $5A bit 0,
# which scene 8 sets at story 0x27 while Lucca stays at the Fair, when she
# rejoins in the prison. The bridge comes after the office's 0x2E (scenes
# 29/30) and before the forest's 0x30 (scene 21). Scene 4 loads Lucca as the
# playable character only with the bit clear.
#
# The other entries are bounded by SNES states: each bit is still held, or not
# yet set, in the last state before the story value and clear in the first one
# from it on. $1DF holds the members who may not leave the active party
# (0x80 >> character). Scene 275 releases Frog at 0x8A and scene 307 releases
# Ayla before 0x9F. Scene 371 locks only members who are aboard the Blackbird,
# never Frog or Ayla, who wait in the reserve, and scene 377 releases them.
ROOM_CLEARS = {
    0x0C: [["clear", 0x055, 3]],  # scene 439
    0x30: [["clear", 0x05A, 0]],  # scene 28
    0x7B: [["clear", 0x19B, 4]],  # scene 41
    0x87: [["clear", 0x0A6, 7]],  # scene 464
    0x8A: [["clear", 0x1DF, 3]],  # scene 275
    0x98: [["clear", 0x063, 0]],  # scene 299
    0x9F: [["clear", 0x1DF, 2]],  # scene 307
    0xC6: [["clear", 0x057, 7]],  # scenes 396 and 397
    0xCF: [["clear", 0x1DF, 2], ["clear", 0x1DF, 3]],  # scene 371
    0xD2: [
        ["clear", 0x0BA, 0],
        ["clear", 0x1DF, 4],
        ["clear", 0x1DF, 5],
        ["clear", 0x1DF, 6],
    ],  # scene 377
    0xD4: [["clear", 0x138, 7]],  # scene 428
}


def scene_program(rom, scene):
    at = 0x360000 + scene * 14
    return script.load_script(rom, int.from_bytes(rom[at + 8 : at + 10], "little"))


def function_writes(body, start, end):
    p = start
    while p < end:
        n = script.op_len(body, p)
        op, a = body[p], body[p + 1 : p + n]
        # 56 vv 00 00 stores a byte at $7F0000, the story counter itself
        # (C0:69A6 stores at $7F0000,X). Tata's father sets 102 this way (scene 152), with the
        # Hero Medal that Frog's scene 141 needs; scenes 20 and 235 set 51/63.
        if op == 0x5A or (op == 0x56 and a[1] == 0 and a[2] == 0):
            yield "story", a[0], 0
        elif op in (0x65, 0x66):
            yield "set" if op == 0x65 else "clear", a[1] + (256 if a[0] & 128 else 0), a[0] & 7
        elif op == 0x56:
            yield "byte", a[1] | a[2] << 8, a[0]
        elif op in (0xCA, 0xCB):
            yield "add" if op == 0xCA else "remove", a[0], 0
        p += max(n, 1)


def world_triggers(rom):
    """The (offset, bit) pairs of $7F:01F0-01FF that era scripts consume."""
    walk, _native = world_script_walk.walk_rom(rom)
    triggers = set()
    for offset in range(0x10):
        mask = walk.cleared.get(WORLD_STORY_FLAGS + offset, 0)
        triggers.update((0x1F0 + offset, bit) for bit in range(8) if mask >> bit & 1)
    return triggers


def build(rom):
    deltas = {}
    triggers = world_triggers(rom)
    for scene in range(512):
        try:
            functions, body = scene_program(rom, scene)
        except ValueError:  # the catalog's retained unusable source packets
            continue
        starts = sorted({p for f in functions for p in f if 0 <= p < len(body)})
        for start, end in zip(starts, starts[1:] + [len(body)]):
            if (scene, start) in ALTERNATIVE:
                continue
            try:
                writes = list(function_writes(body, start, end))
            except IndexError:
                continue
            stories = [w[1] for w in writes if w[0] == "story"]
            story = None
            for index, (kind, a, b) in enumerate(writes):
                if kind == "story":
                    story = a
                    continue
                if not stories or (kind in ("set", "clear", "byte") and a in TRANSIENT):
                    continue
                if kind == "set" and (a, b) in triggers:
                    continue
                # Writes before a function's first story value lead up to it.
                target = story if story is not None else stories[0]
                # Melchior's scene 40 lists its later handover first: item
                # exchanges complete at the function's final story value.
                if kind in ("add", "remove"):
                    target = max(stories)
                row = deltas.setdefault(target, [])
                entry = [kind, a, b] if kind in ("set", "clear", "byte") else [kind, a]
                if entry not in row:
                    row.append(entry)
    for story, entries in ROOM_CLEARS.items():
        row = deltas.setdefault(story, [])
        row.extend(entry for entry in entries if entry not in row)
    return {
        "schema_version": 1,
        "scope": "Static original event writes grouped by story value; see tools/checks/story_timeline.py",
        "deltas": {str(k): deltas[k] for k in sorted(deltas)},
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    text = json.dumps(build(read_rom()), separators=(",", ":")) + "\n"
    if args.check:
        return 0 if OUTPUT.read_text() == text else 1
    OUTPUT.write_text(text)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
