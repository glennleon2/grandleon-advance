"""Generate the DS Extras navigation and Music Box title catalog."""

from __future__ import annotations
import argparse
import json
from pathlib import Path
from extract_nds_assets import ROOT, write_json
import extras_text

LABELS = [
    "Theater",
    "Art Gallery",
    "Music Box",
    "Dojo",
    "Bestiary",
    "Item Encyclopedia",
    "Ending Log",
    "Treasure Atlas",
]


def extract_extras(out=ROOT / "build/generated/nds"):
    music = json.loads((ROOT / "data/nds-music-box.json").read_text(encoding="utf-8"))
    result = dict(
        schema_version=1,
        title_menu=dict(label="Extras", requires_saved_file=True, save_selection=True),
        in_game_menu=["Bestiary"],
        settings_shortcuts=[],
        sections=[
            dict(index=i, label=label, title_menu=True, in_game_menu=i == 4)
            for i, label in enumerate(LABELS)
        ],
        music_box=music,
        implemented_views=[
            "Theater",
            "Music Box",
            "Dojo",
            "Bestiary",
            "Item Encyclopedia",
            "Ending Log",
            "Treasure Atlas",
        ],
        native_visible_sections=LABELS[:1] + LABELS[2:],
        omitted_by_design=["Art Gallery"],
        limitations=[
            "The Art Gallery is omitted by design.",
            "Atlas uses era lists of482 reachable field maps rather than DS world-overview navigation.",
            "Dreams Epilogue requires its genuine native gameplay handoff before automatic discovery.",
            "New DS assets preserve wide identities; original eight-bit combat and inventory remain separate.",
        ],
    )
    write_json(Path(out) / "extras-menu.json", result)
    return result


def generate_c(path):
    music = json.loads((ROOT / "data/nds-music-box.json").read_text(encoding="utf-8"))
    tracks = music["tracks"]
    if [r["index"] for r in tracks] != list(range(69)):
        raise ValueError("Expected the 69 source Music Box titles in source order")
    if len({r["gba_song"] for r in tracks}) != len(tracks):
        raise ValueError("Each native song must bind one source Music Box title")
    for r in tracks:
        if not (0 <= r["gba_song"] < 0x53 or 92 <= r["gba_song"] <= 95):
            raise ValueError("Invalid native song mapping")
    lines = [
        "/* Generated DS Music Box titles and explicit native song bindings. */",
        '#include "extras_assets.h"',
        "const char *const ct_extra_labels[CT_EXTRA_COUNT] = {"
        + ", ".join(json.dumps(x) for x in LABELS)
        + "};",
        "const CtMusicBoxTrack ct_music_box_tracks[] = {",
    ]
    lines += [
        "    {"
        + extras_text.c_string(extras_text.label(r["title"]))
        + f", {r['index']}, {r['gba_song']}"
        + "},"
        for r in tracks
    ]
    lines += ["};", f"const unsigned ct_music_box_track_count = {len(tracks)};", ""]
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines), encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generate-c", type=Path)
    args = parser.parse_args()
    if args.generate_c:
        generate_c(args.generate_c)
        extract_extras()
    else:
        extract_extras()
