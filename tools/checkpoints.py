"""Shared development checkpoint catalog and native ROM-table generator.

Named presets are deterministic new-game loadouts, not earned progress. Both
the native developer menu and host FRAM fixtures use these same entry/state
recipes. Importing this module does not read a game ROM or start an emulator.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import json
from pathlib import Path
import re
import struct

ROOT = Path(__file__).resolve().parents[1]
CATALOG_PATH = ROOT / "data/checkpoints.json"
TIMELINE_PATH = ROOT / "data/story-timeline.json"
SNES_FLAGS_PATH = ROOT / "data/checkpoint-snes-flags.json"
# Globals a row never takes from an SNES state (tools/checks/checkpoint_snes_flags.py):
# opened treasure $01-$40 (rows start with chests closed), the Fair verdict
# $54/$55 and the per-room $1EE. Byte 0 is the row's own story value.
SNES_FLAGS_SKIP = frozenset({0, 0x54, 0x55, 0x1EE} | set(range(0x01, 0x41)))
# The rooms of the Vortex routes and Time's Eclipse (tools/dream_routes.py).
DREAM_SCENES = frozenset(range(591, 668)) - {651, 652, 653, 654, 656, 657, 658}
KINDS = {"wait": 0, "hold": 1, "free": 2, "approach": 3, "battle": 4, "invoke": 5, "encounter": 6}
GLOBAL, SYSTEM, NAMES, PAYLOAD = 32, 608, 544, 4704
# The eighth name, the time machine's, is set at new game ($7E:2C23 + 42).
DEFAULT_NAMES = ("Crono", "Marle", "Lucca", "Robo", "Frog", "Ayla", "Magus", "Epoch")


@dataclass(frozen=True)
class SceneFixture:
    label: str
    scene: int
    x: int
    y: int
    facing: int = 0
    story: int = 12
    previous_scene: int = 497
    previous_x: int = 55
    previous_y: int = 27
    era: int = 1


def _integer(value, low, high, name):
    if isinstance(value, bool) or not isinstance(value, int) or not low <= value <= high:
        raise ValueError(f"{name} must be an integer in {low}..{high}")
    return value


def _text(value, name):
    if not isinstance(value, str) or not value or any(ord(c) < 32 or ord(c) > 126 for c in value):
        raise ValueError(f"{name} must be nonempty printable ASCII")
    return value


def _shown_text(value, name):
    """Text the menu draws: ASCII and the one accented letter in its font."""
    if isinstance(value, str):
        _text(value.replace("\u00e9", "e"), name)
        return value
    return _text(value, name)


def _patches(data, limit, name):
    if not isinstance(data, dict):
        raise ValueError(f"{name} must be an offset/value object")
    result = {}
    for key, value in data.items():
        try:
            offset = (
                int(key, 0) if isinstance(key, str) and key.lower().startswith("0x") else int(key)
            )
        except (TypeError, ValueError) as error:
            raise ValueError(f"{name} has invalid offset {key!r}") from error
        _integer(offset, 0, limit - 1, name + " offset")
        if offset in result:
            raise ValueError(f"{name} repeats offset {offset}")
        result[offset] = _integer(value, 0, 255, name + " value")
    return result


def _system_patches(data, name):
    result = _patches(data, 0x4000, name)
    if any(not 0x2000 <= offset < 0x3000 for offset in result):
        raise ValueError(f"{name} must use persistent source addresses0x2000..0x2fff")
    return result


def _story_level(levels, story):
    return [level for start, level in levels if start <= story][-1]


# Character sheets are 0x50 bytes from $2600; helm, armour and weapon sit at
# +0x27, +0x28 and +0x29 (the slots C2:9261 visits).
SHEET_BASE, SHEET_SIZE = 0x2600, 0x50
GEAR_SLOTS = {"helm": 0x27, "armor": 0x28, "weapon": 0x29}


def _gear_tiers(gear):
    """Validate the catalog's gear table: story bands naming loadout tiers."""
    if not isinstance(gear, dict) or set(gear) - {"description", "stories", "tiers"}:
        raise ValueError("Invalid checkpoint gear table")
    tiers, stories = gear.get("tiers", {}), gear.get("stories", [])
    if not isinstance(tiers, dict) or not isinstance(stories, list):
        raise ValueError("Gear needs a tiers object and a stories list")
    result = {}
    for name, tier in tiers.items():
        if not isinstance(tier, dict) or set(tier) - set(GEAR_SLOTS) - {"items"}:
            raise ValueError(f"Invalid gear tier {name!r}")
        sheet = {}
        for slot, offset in GEAR_SLOTS.items():
            for member, item in tier.get(slot, {}).items():
                character = _integer(int(member), 0, 6, f"gear {name} {slot} member")
                sheet[SHEET_BASE + SHEET_SIZE * character + offset] = _integer(
                    item, 1, 0xBB, f"gear {name} item"
                )
        items = tier.get("items", [])
        if not isinstance(items, list) or any(len(entry) != 2 for entry in items):
            raise ValueError(f"Gear tier {name!r} items must be [id, count] pairs")
        for item, count in items:
            _integer(item, 0xBD, 0xD4, f"gear {name} consumable")
            _integer(count, 1, 99, f"gear {name} count")
        result[name] = (sheet, [tuple(entry) for entry in items])
    if any(not isinstance(entry, list) or len(entry) != 2 for entry in stories):
        raise ValueError("Gear stories must be [story, tier] pairs")
    if any(a[0] >= b[0] for a, b in zip(stories, stories[1:])) or any(
        t not in result for _, t in stories
    ):
        raise ValueError("Gear stories must ascend and name known tiers")
    return result, stories


def _story_gear(stories, story):
    named = [tier for start, tier in stories if start <= story]
    return named[-1] if named else None


# Global $A6 bits 0-2 record the gates found, which the End of Time pillars
# test (scene 464 objects 18-23): bit 0 the Leene Square and Truce Canyon
# gates (scenes 8 and 113, story >= 72), bit 1 Guardia Forest and Bangor Dome
# (scenes 20 and 208), bit 2 Tyran Fortress and Earthbound (scenes 307, 396,
# 397). Those gate functions write no story value, so the timeline cannot
# carry them. The story points come from the SNES save library: bit 0 is
# first held at story 84, bit 2 at 159, bit 1 by 171 with bit 2 cleared by
# scene 307, and all three from 187. The upper bits mark the last arrival
# and are cleared on reaching the End of Time.
GATE_DISCOVERY = ((84, 0x01), (159, 0x05), (171, 0x03), (187, 0x07))
GATE_DISCOVERY_OFFSET = 0xA6
GATE_DISCOVERY_MASK = 0x07


def _gate_discovery(story):
    found = [bits for start, bits in GATE_DISCOVERY if start <= story]
    return found[-1] if found else 0


def _story_state(story, base_global):
    """Replay original story writes (tools/checks/story_timeline.py) up to `story`."""
    flags, items = dict(base_global), []
    timeline = json.loads(TIMELINE_PATH.read_text())["deltas"]
    for key in sorted(timeline, key=int):
        if int(key) > story:
            break
        for kind, target, *rest in timeline[key]:
            if kind == "byte":
                flags[target] = rest[0]
            elif kind == "set":
                flags[target] = flags.get(target, 0) | 1 << rest[0]
            elif kind == "clear":
                flags[target] = flags.get(target, 0) & ~(1 << rest[0])
            elif kind == "add" and target not in items:
                items.append(target)
            elif kind == "remove" and target in items:
                items.remove(target)
    gates = flags.get(GATE_DISCOVERY_OFFSET, 0) & ~GATE_DISCOVERY_MASK
    if gates | _gate_discovery(story):
        flags[GATE_DISCOVERY_OFFSET] = gates | _gate_discovery(story)
    # Scene 163 (C0/3A68): Frog takes the Grandleon at the Magic Cave.
    return flags, {"items": items, "sheet": {0x2769: 0x3D} if story >= 135 else {}}


# When each character can belong to the party: (first story, last story,
# always present). The bounds come from the field programs' D0, D1, D3 and D4
# calls and the rosters of the SNES save library.
CRONO, MARLE, LUCCA, ROBO, FROG, AYLA, MAGUS = range(7)
MEMBERSHIP = {
    CRONO: ((0x00, 0xCB, True), (0xD5, 0xFF, False)),  # lost at 0xCC, scene 467
    MARLE: ((0x08, 0x0B, False), (0x12, 0xFF, True)),
    LUCCA: ((0x08, 0x11, False), (0x12, 0xFF, True)),
    ROBO: ((0x3C, 0xFF, True),),  # scene 226
    FROG: ((0x15, 0x1C, False), (0x84, 0xFF, True)),  # scenes 129 and 141
    AYLA: ((0x78, 0x7B, False), (0x8A, 0xFF, True)),  # scene 275 both times
    MAGUS: ((0xD4, 0xFF, False),),  # scene 428, by choice
}
PARTY_LOCKS = 0x1DF


def check_cast(ident, story, party, reserve, locks):
    """Reject a roster the original story cannot produce at this point."""
    roster = set(party) | set(reserve)
    for member, windows in MEMBERSHIP.items():
        window = next((w for w in windows if w[0] <= story <= w[1]), None)
        if window is None and member in roster:
            raise ValueError(
                f"{ident}: character {member} cannot be in the party at story {story:#x}"
            )
        if window is not None and window[2] and member not in roster:
            raise ValueError(f"{ident}: character {member} is missing at story {story:#x}")
    for member in reserve:
        if locks & 0x80 >> member:
            raise ValueError(f"{ident}: character {member} is locked into the active party")


def _snes_globals(ident, story, story_global, snes_rows):
    """The timeline replay with the row's SNES-observed globals laid over it."""
    observed = snes_rows.get(ident)
    if observed is None:
        return story_global
    if observed["story"] != story:
        raise ValueError(
            f"{ident}: story {story} differs from its SNES state ({observed['story']})"
        )
    state = bytes.fromhex(observed["global"])
    result = dict(story_global)
    for offset in range(0x200):
        if offset not in SNES_FLAGS_SKIP and state[offset] != result.get(offset, 0):
            result[offset] = state[offset]
    return result


def _place_items(state, own_system, gear_items=()):
    """Key items follow a preset's own inventory slots; sheets are absolute.

    A gear tier's consumables fill the first slots when the row names none."""
    used = [offset - 0x2400 for offset in own_system if 0x2400 <= offset < 0x2500]
    result = dict(state["sheet"])
    if not used:
        for slot, (item, count) in enumerate(gear_items):
            result.update({0x2400 + slot: item, 0x2500 + slot: count})
        used = [len(gear_items) - 1] if gear_items else []
    slot = max(used, default=-1) + 1
    for item in state["items"]:
        result.update({0x2400 + slot: item, 0x2500 + slot: 1})
        slot += 1
    return result


def validate_catalog(data):
    """Validate schema version1 and return independent, normalized recipes."""
    if not isinstance(data, dict) or type(data.get("version")) is not int or data["version"] != 1:
        raise ValueError("Expected checkpoint catalog version1")
    if set(data) - {"version", "baseline", "levels", "gear", "checkpoints"}:
        raise ValueError("Unknown checkpoint catalog field")
    baseline = data.get("baseline", {})
    if not isinstance(baseline, dict) or set(baseline) - {"description", "global", "system"}:
        raise ValueError("Invalid checkpoint baseline")
    base_global = _patches(baseline.get("global", {}), 0x200, "baseline global")
    base_system = _system_patches(baseline.get("system", {}), "baseline system")
    levels = data.get("levels", [[0, 1]])
    if (
        not isinstance(levels, list)
        or not levels
        or levels[0][0] != 0
        or any(a[0] >= b[0] for a, b in zip(levels, levels[1:]))
    ):
        raise ValueError("Levels must ascend from story0")
    gear_tiers, gear_stories = _gear_tiers(data.get("gear", {}))
    rows = data.get("checkpoints")
    if not isinstance(rows, list) or not rows or len(rows) > 255:
        raise ValueError("Expected 1..255 checkpoint recipes")
    from opening_content import SCENE_ORDER
    from sanctum_quests import SCENES as SANCTUM_SCENES

    snes_rows = json.loads(SNES_FLAGS_PATH.read_text())["rows"] if SNES_FLAGS_PATH.exists() else {}
    ids, result = set(), []
    fields = {
        "id",
        "label",
        "description",
        "group",
        "scene",
        "x",
        "y",
        "facing",
        "story",
        "previous_scene",
        "previous_x",
        "previous_y",
        "era",
        "plane",
        "rng",
        "party",
        "reserve",
        "global",
        "system",
        "timeout",
        "steps",
        "intro",
        "vehicle",
        "level",
        "gear",
    }
    for source in rows:
        if not isinstance(source, dict) or set(source) - fields:
            raise ValueError("Unknown checkpoint recipe field")
        row = dict(source)
        ident = _text(row.get("id"), "checkpoint id")
        if not re.fullmatch("[a-z0-9]+(?:-[a-z0-9]+)*", ident) or ident in ids:
            raise ValueError("Checkpoint ids must be unique lowercase words with hyphens")
        ids.add(ident)
        for key in ("label", "description"):
            _shown_text(row.get(key), f"{ident} {key}")
        if "group" in row:
            _text(row["group"], ident + " group")
        for key, maximum in (
            ("scene", 65535),
            ("x", 4095),
            ("y", 4095),
            ("previous_scene", 65535),
            ("previous_x", 255),
            ("previous_y", 255),
            ("facing", 3),
            ("story", 255),
            ("era", 7),
        ):
            _integer(row.get(key), 0, maximum, ident + " " + key)
        if row["scene"] not in SCENE_ORDER + (433,) and row["scene"] not in (
            *DREAM_SCENES,
            *SANCTUM_SCENES,
        ):
            raise ValueError(f"{ident}: scene {row['scene']} is not extracted")
        row["plane"] = _integer(row.get("plane", 1), 0, 2, ident + " plane")
        row["rng"] = _integer(row.get("rng", 0), 0, 255, ident + " rng")
        row["timeout"] = _integer(row.get("timeout", 4000), 1, 65535, ident + " timeout")
        # The New Game world-map opening (world_intro_begin) instead of a resume.
        row["intro"] = row.get("intro", False)
        if not isinstance(row["intro"], bool) or (row["intro"] and row["scene"] != 0x1F0):
            raise ValueError(f"{ident}: intro is a boolean for the 1000 A.D. world only")
        party = row.get("party")
        if not isinstance(party, list) or not 1 <= len(party) <= 3:
            raise ValueError(f"{ident}: party must contain 1..3 unique character ids")
        for member in party:
            _integer(member, 0, 6, ident + " party member")
        if len(set(party)) != len(party):
            raise ValueError(f"{ident}: party must contain unique character ids")
        row["party"] = list(party)
        # Explicit original vehicle records. Arbitrary transient system RAM
        # patches remain forbidden; these are the low records FF:FA7B saves.
        vehicle = row.get("vehicle")
        row["vehicle"] = {}
        if vehicle is not None:
            if (
                not isinstance(vehicle, dict)
                or set(vehicle) - {"kind", "x", "y", "world", "wings", "riding"}
                or vehicle.get("kind") not in ("epoch", "dactyl")
            ):
                raise ValueError(f"{ident}: invalid vehicle recipe")
            kind = 2 if vehicle["kind"] == "epoch" else 3
            vx = _integer(vehicle.get("x"), 0, 1535, ident + " vehicle x")
            vy = _integer(vehicle.get("y"), 0, 1023, ident + " vehicle y")
            world = _integer(vehicle.get("world", row["scene"]), 496, 503, ident + " vehicle world")
            if row["scene"] != world or (kind == 3 and world != 499):
                raise ValueError(f"{ident}: vehicle must be on its original world")
            wings, riding = vehicle.get("wings", kind == 2), vehicle.get("riding", False)
            if not isinstance(wings, bool) or not isinstance(riding, bool) or (kind == 3 and wings):
                raise ValueError(f"{ident}: invalid vehicle wings/riding flags")
            base = 0x290 if kind == 2 else 0x29A
            row["vehicle"] = {
                0x27E: kind if riding else 0,
                0x27F: kind if riding else 0,
                0x28F: kind if riding else 0,
                base: vx & 255,
                base + 1: vx >> 8,
                base + 2: vy & 255,
                base + 3: vy >> 8,
                base + 4: 0x80 | (0x20 if wings else 0) | (0x40 | len(party) if riding else 0),
            }
            if kind == 2:
                row["vehicle"].update({0x29F: world & 255, 0x2A0: world >> 8})
        reserve = row.get("reserve", [])
        if not isinstance(reserve, list) or len(reserve) > 6:
            raise ValueError(f"{ident}: reserve must contain 0..6 unique character ids")
        for member in reserve:
            _integer(member, 0, 6, ident + " reserve member")
        if len(set(party + reserve)) != len(party) + len(reserve):
            raise ValueError(f"{ident}: active and reserve members must be unique")
        row["reserve"] = list(reserve)
        observed = snes_rows.get(ident)
        if observed is not None and [party, row["reserve"]] != [
            observed["party"],
            observed["reserve"],
        ]:
            raise ValueError(
                f"{ident}: party and reserve differ from its SNES state "
                f"{observed['party']} {observed['reserve']}"
            )
        row["level"] = _integer(
            row.get("level", _story_level(levels, row["story"])), 1, 99, ident + " level"
        )
        story_global, story_system = _story_state(row["story"], base_global)
        story_global = _snes_globals(ident, row["story"], story_global, snes_rows)
        own_system = _system_patches(row.get("system", {}), ident + " system")
        row["global"] = {
            **story_global,
            **_patches(row.get("global", {}), 0x200, ident + " global"),
        }
        check_cast(ident, row["story"], party, row["reserve"], row["global"].get(PARTY_LOCKS, 0))
        # The loadout a walkthrough has by this point: a row's own `gear` tier
        # (boss rows whose story value only opens the arena) or its story band.
        tier = row.get("gear", _story_gear(gear_stories, row["story"]))
        if tier is not None and tier not in gear_tiers:
            raise ValueError(f"{ident}: unknown gear tier {tier!r}")
        gear_sheet, gear_items = gear_tiers[tier] if tier else ({}, ())
        placed = _place_items(story_system, own_system, gear_items)
        story_sheet = {k: v for k, v in placed.items() if not 0x2400 <= k < 0x2600}
        row["system"] = {
            **base_system,
            **{k: v for k, v in placed.items() if 0x2400 <= k < 0x2600},
            **story_sheet,
            **gear_sheet,
            **own_system,
        }
        # Explicit active/reserve roster, independent of the last loaded preset.
        roster = party + [0x80] * (3 - len(party)) + reserve
        row["system"].update({0x2980 + i: roster[i] if i < len(roster) else 0x80 for i in range(9)})
        if 0 in row["global"] and row["global"][0] != row["story"]:
            raise ValueError(f"{ident}: conflicting storyline patch")
        row["global"].pop(0, None)
        if len(row["global"]) + len(row["system"]) + len(row["vehicle"]) > 255:
            raise ValueError(f"{ident}: too many persistent patches")
        steps = row.get("steps", [])
        if not isinstance(steps, list) or len(steps) > 255:
            raise ValueError(f"{ident}: invalid input steps")
        normalized = []
        for index, source_step in enumerate(steps):
            if not isinstance(source_step, dict) or set(source_step) - {"kind", "keys", "frames"}:
                raise ValueError(f"{ident}: invalid input step")
            step = dict(source_step)
            if step.get("kind") not in KINDS:
                raise ValueError(f"{ident}: unknown step kind")
            step["keys"] = _integer(step.get("keys", 0), 0, 0x3FF, ident + " keys")
            step["frames"] = _integer(step.get("frames", 1), 1, 65535, ident + " frames")
            if step["kind"] == "battle" and index != len(steps) - 1:
                raise ValueError(f"{ident}: battle wait must finish the input sequence")
            normalized.append(step)
        row["steps"] = normalized
        result.append(row)
    if set(snes_rows) - ids:
        raise ValueError(f"SNES flags for unknown rows: {sorted(set(snes_rows) - ids)}")
    return tuple(result)


def load_catalog(path=CATALOG_PATH):
    return validate_catalog(json.loads(Path(path).read_text(encoding="utf-8")))


def get_checkpoint(ident):
    for row in load_catalog():
        if row["id"] == ident:
            return row
    raise ValueError(f"Unknown checkpoint {ident!r}")


def scene_fixture(row):
    if isinstance(row, str):
        row = get_checkpoint(row)
    return SceneFixture(
        row["id"],
        *(
            row[key]
            for key in (
                "scene",
                "x",
                "y",
                "facing",
                "story",
                "previous_scene",
                "previous_x",
                "previous_y",
                "era",
            )
        ),
    )


def early_fixtures():
    return tuple(scene_fixture(row) for row in load_catalog() if row.get("group") == "early")


EARLY_FIXTURES = early_fixtures()


def generate_c(catalog):
    """Return immutable C tables for already-validated catalog recipes."""
    rows = validate_catalog(catalog) if isinstance(catalog, dict) else tuple(catalog)
    out = [
        "/* Generated from data/checkpoints.json; edit the catalog, not this file. */",
        '#include "checkpoint.h"',
        "",
    ]
    for index, row in enumerate(rows):
        out.append(f"static const CtCheckpointPatch checkpoint_patches_{index}[] = {{")
        for space, key in ((1, "global"), (2, "system"), (2, "vehicle")):
            out.extend(
                f"    {{{offset},{space},{value}}}," for offset, value in sorted(row[key].items())
            )
        out.append("};")
        if row["steps"]:
            out.append(f"static const CtCheckpointStep checkpoint_steps_{index}[] = {{")
            out.extend(
                f"    {{{s['keys']},{s['frames']},{KINDS[s['kind']]}}}," for s in row["steps"]
            )
            out.append("};")
    out.append("const CtCheckpoint ct_checkpoints[] = {")
    for index, row in enumerate(rows):
        strings = ",".join(json.dumps(row[key]) for key in ("id", "label", "description"))
        numbers = ",".join(
            str(row[key])
            for key in (
                "scene",
                "x",
                "y",
                "previous_scene",
                "facing",
                "story",
                "previous_x",
                "previous_y",
                "era",
                "plane",
                "rng",
            )
        )
        steps = f"checkpoint_steps_{index}" if row["steps"] else "0"
        count = len(row["global"]) + len(row["system"]) + len(row["vehicle"])
        out.append(
            f"    {{{strings},{numbers},checkpoint_patches_{index},{steps},"
            f"{row['timeout']},{count},{len(row['steps'])},{int(row['intro'])},{row['level']}}},"
        )
    out.extend(("};", f"const unsigned ct_checkpoint_count = {len(rows)};", ""))
    return "\n".join(out)


def apply_named_persistent(body, ident):
    """Apply a complete named preset to a writable native4704-byte payload.

    Callers own the FRAM journal header/checksum. Rebuild original new-game
    character sheets instead of inheriting an arbitrary seed's late-game stats.
    ROM validation is the ordinary extractor's; no source game data is embedded
    into the checkpoint catalog itself.
    """
    if len(body) not in (PAYLOAD, PAYLOAD + 19):
        raise ValueError("Expected a native4704/4723-byte save payload")
    row = get_checkpoint(ident)
    from extract_assets import read_rom

    rom = read_rom()
    body[:] = bytes(PAYLOAD + (19 if row["vehicle"] else 0))
    body[SYSTEM + 0x600 : SYSTEM + 0x880] = rom[0xC0000:0xC0280]
    for index, name in enumerate(DEFAULT_NAMES):
        at = NAMES + index * 8
        body[at : at + 8] = name.encode("ascii").ljust(8, b"\0")
    body[SYSTEM + 0x990 : SYSTEM + 0x993] = bytes((0x84, 0xA0, 1))
    struct.pack_into("<HHH", body, 0, row["scene"], row["x"], row["y"])
    body[6] = row["facing"]
    struct.pack_into("<H", body, 24, row["previous_scene"])
    body[26:32] = bytes(
        (row["previous_x"], row["previous_y"], row["facing"], row["plane"], row["rng"], row["era"])
    )
    body[GLOBAL] = row["story"]
    for offset, value in row["global"].items():
        body[GLOBAL + offset] = value
    for offset, value in row["system"].items():
        if not 0x2000 <= offset < 0x3000:
            raise ValueError("Native FRAM cannot serialize a transient system patch")
        body[SYSTEM + offset - 0x2000] = value
    for offset, value in row["vehicle"].items():
        if offset in (0x27E, 0x27F):
            body[PAYLOAD + offset - 0x27E] = value
        elif 0x290 <= offset <= 0x2A0:
            body[PAYLOAD + 2 + offset - 0x290] = value
    return body


def prepare_named_save(ident):
    """Create a new native file1 checkpoint and its explicit fixture provenance.

    The returned battery image is separate from the player's save. There is
    no seed requirement: catalog presets always begin with original new-game
    sheets and deterministic complete state.
    """
    import hashlib

    body = bytearray(PAYLOAD)
    apply_named_persistent(body, ident)
    header = bytearray(24)
    header[:4] = b"CTAS"
    struct.pack_into("<HHI", header, 4, 3 if len(body) > PAYLOAD else 2, len(body), 1)
    struct.pack_into("<I", header, 16, 0xFFFFFFFE)
    header[20] = 0xA5
    digest = 2166136261
    for part in (header[:12], body):
        for byte in part:
            digest = ((digest ^ byte) * 16777619) & 0xFFFFFFFF
    struct.pack_into("<I", header, 12, digest)
    battery = bytearray(b"\xff" * 32768)
    battery[:24] = header
    battery[24 : 24 + len(body)] = body
    raw = bytes(battery)
    provenance = {
        "checkpoint": ident,
        "catalog_sha256": hashlib.sha256(CATALOG_PATH.read_bytes()).hexdigest(),
        "fixture_battery_sha256": hashlib.sha256(raw).hexdigest(),
        "baseline": "Original new-game names, stats/equipment, empty inventory and Wait defaults",
        "scope": "Prepared scene entry and persistent state; not an earned story traversal",
        "input_recipe": get_checkpoint(ident)["steps"],
        "runner": "The developer menu runs this input recipe; a plain Continue restores only its entry",
    }
    return raw, provenance


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generate", type=Path, help="Write the shared native C tables")
    parser.add_argument("--catalog", type=Path, default=CATALOG_PATH)
    parser.add_argument("--list", action="store_true", help="List stable checkpoint ids")
    parser.add_argument("--export", metavar="ID", help="Export a named native FRAM checkpoint")
    parser.add_argument(
        "--output",
        type=Path,
        help="Export path; defaults to build/test-fixtures/checkpoint-ID.fram",
    )
    args = parser.parse_args()
    rows = load_catalog(args.catalog)
    if args.generate:
        args.generate.parent.mkdir(parents=True, exist_ok=True)
        args.generate.write_text(generate_c(rows), encoding="ascii")
    if args.output and not args.export:
        parser.error("--output requires --export")
    if args.export:
        if args.catalog != CATALOG_PATH:
            parser.error("--export uses the shared project catalog")
        raw, provenance = prepare_named_save(args.export)
        destination = args.output or ROOT / "build/test-fixtures" / f"checkpoint-{args.export}.fram"
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes(raw)
        destination.with_suffix(destination.suffix + ".json").write_text(
            json.dumps(provenance, indent=2) + "\n"
        )
        print(f"Exported {args.export}: {destination}")
    if args.list or not (args.generate or args.export):
        print("\n".join(f"{row['id']}: {row['label']}" for row in rows))


if __name__ == "__main__":
    main()
