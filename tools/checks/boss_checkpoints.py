"""Turn data/boss_solutions.json into developer-menu rows in data/checkpoints.json.

Each row replays the solver's recorded inputs until the scene's own battle
instruction fires. Rerunning replaces its roster's rows and retains other encounters. Bosses the
solver could not start get no row, and are printed.

    python tools/checks/boss_solver.py
    python tools/checks/boss_checkpoints.py
"""

from __future__ import annotations

import json
import re
import sys

import toolpath  # noqa: F401
import ds_names
from battle_trace import ROOT
from checkpoints import SNES_FLAGS_SKIP

# Story order: the level and party a walkthrough recommends, and the gear tier
# (data/checkpoints.json `gear`) a player has by then. Levels follow IcyBrian's
# walkthrough suggestions (Yakra 7, Dragon Tank 9, Guardian 10, Heckran and
# Zombor 12, Masa & Mune and Nizbel 15, Magus's castle 20, Magus and Azala 25,
# Golem 27, the Mud Imp 30, Giga Gaia and Dalton 32, the Golem twins 35, the
# Lavos Spawn 40) and StrategyWiki's level-45 minimum for the final battle;
# optional fights sit between Death Peak and the Black Omen at 40.
ROSTER = {
    "Guardian": (10, [0, 1, 2], "future"),
    "R-Series": (15, [0, 2, 3], "future"),
    "Heckran": (12, [0, 1, 2], "medina"),
    "Zombor": (12, [0, 2, 4], "medina"),
    "Dragon Tank": (9, [1, 2, 3], "present"),
    "Yakra": (7, [0, 2, 4], "cathedral"),
    "Gran & Leon": (15, [0, 2, 4], "medina"),
    "Krawlie": (16, [0, 2, 4], "medina"),
    "Vilepillar": (40, [0, 1, 2], "endgame"),
    "Nizbel": (15, [0, 5, 4], "medina"),
    "Slash": (20, [0, 2, 4], "magus"),
    "Flea": (20, [0, 2, 4], "magus"),
    "Ozzie": (20, [0, 2, 4], "magus"),
    "Magus": (25, [0, 2, 4], "magus"),
    "Nizbel II": (25, [0, 5, 4], "prehistory"),
    "Black Tyranno": (25, [0, 2, 5], "prehistory"),
    "Golem": (27, [1, 2, 3], "zeal"),
    "Dalton": (32, [0, 2, 4], "zeal"),
    "Golem Sisters": (35, [1, 2, 3], "zeal"),
    "Golem Boss": (38, [1, 2, 3], "last-village"),
    "King Dalton": (38, [0, 2, 4], "last-village"),
    "Mammon Machine": (45, [0, 1, 2], "endgame"),
    "Queen Zeal": (45, [0, 1, 2], "endgame"),
    "Queen Zeal (final)": (45, [0, 1, 2], "endgame"),
    "Lavos Spawn": (40, [0, 1, 2], "last-village"),
    "Giga Gaia": (32, [0, 3, 5], "zeal"),
    "Son of the Sun": (40, [0, 2, 3], "endgame"),
    "Melphyx": (40, [0, 3, 5], "endgame"),
    "Rust Tyranno": (40, [0, 3, 4], "endgame"),
    "Yakra XIII": (40, [0, 1, 4], "endgame"),
    "Mother Brain": (40, [0, 3, 2], "endgame"),
    "Atropos XR": (40, [3, 0, 2], "endgame"),
    "Giga Mutant": (45, [0, 1, 2], "endgame"),
    "Terra Mutant": (45, [0, 1, 2], "endgame"),
    "Mega Mutant": (45, [0, 1, 2], "endgame"),
    "Ozzie the Great": (40, [0, 2, 4], "endgame"),
    "Super Slash": (40, [0, 2, 4], "endgame"),
    "Diva Flea": (40, [0, 2, 4], "endgame"),
    "Ozzie (last stand)": (40, [0, 2, 4], "endgame"),
    "Blue Mudbeast": (30, [0, 1, 2], "zeal"),
    "Lavos Shell": (45, [0, 1, 2], "endgame"),
    "Lavos (Ocean Palace)": (35, [0, 1, 2], "zeal"),
    "Lavos Inner": (45, [0, 1, 2], "endgame"),
    "Lavos Core": (45, [0, 1, 2], "endgame"),
    "Magus (Ocean)": (38, [0, 1, 2], "last-village"),
}

# A fight's preparation beyond level and party, as checkpoint global/system patches.
# Magus: the magic Spekkio has given (global $1E0: Crono, Marle, Lucca, Frog), so the
# level's TP teaches Lightning II, Fire II and Water II by the ROM's own costs, and the gear
# a player has by then (walkthroughs: Medina's Crimson Blade and Titanium Vests, the Factory's
# Plasma Gun, an Iron Helm each; Frog's Grandleon, $2769, lowers Magus's magic defense),
# with healing items in the first inventory slots ($2400 ids, $2500 counts).
MAGUS_GEAR = {
    "0x2627": 0x7E,
    "0x2628": 0x60,
    "0x2629": 0x05,  # Crono: Iron Helm, Titanium Vest, Crimson Blade
    "0x26C7": 0x7E,
    "0x26C8": 0x60,
    "0x26C9": 0x23,  # Lucca: Iron Helm, Titanium Vest, Plasma Gun
    "0x2767": 0x7E,
    "0x2768": 0x60,
    "0x2769": 0x3D,  # Frog: Iron Helm, Titanium Vest, Grandleon
    "0x2400": 0xBE,
    "0x2401": 0xBD,
    "0x2402": 0xC0,  # Mid-Potion, Potion, Ether
    "0x2403": 0xC6,
    "0x2404": 0xC7,
    "0x2405": 0xC8,  # Panacea, Athenian Water, Shelter
    "0x2500": 10,
    "0x2501": 10,
    "0x2502": 5,
    "0x2503": 5,
    "0x2504": 5,
    "0x2505": 2,
}
PREP = {
    "Magus": {"global": {"0x1E0": 0x17}, "system": MAGUS_GEAR},
}

# Fights whose solver state is a shortcut (story 0, or a later era) start from a
# story row instead. Those rows carry SNES-observed flags, so what follows the
# fight (the castle after Yakra, the bridge after the Dragon Tank) still holds.
STORY_ROW = {"Yakra": "yakra", "Dragon Tank": "prison-office", "Magus (Ocean)": "north-cape"}
_PRESS = [dict(kind="wait", frames=20), dict(kind="hold", keys=1, frames=4)]
# The bridge script stages the Dragon Tank once the party walks in from the
# office: Lucca's line near x=412, then the pan and the battle near x=216.
ENTRY = {
    "Dragon Tank": dict(
        x=712,
        y=159,
        facing=2,
        previous_scene=29,
        previous_x=5,
        previous_y=5,
        description=(
            "Dragon Tank: enter the bridge from the office and walk left; the original "
            "bridge script stages the fight. SNES-observed story flags; prepared party."
        ),
        steps=[dict(kind="wait", frames=30), dict(kind="hold", keys=32, frames=320)]
        + _PRESS * 20
        + [dict(kind="hold", keys=32, frames=300)]
        + _PRESS * 40
        + [dict(kind="battle")],
        timeout=30 + 320 + 24 * 20 + 300 + 24 * 40 + 1200,
    ),
    # North Cape (428): Magus, object 16 at tile (7,6), plays the flashback
    # (object 9 function 1, scenes 415/423/464) when talked to with global
    # $0138 clear; the return asks "You wish to fight me?" and Yes reaches
    # object 7's D8. Invoking that function from the cape's foot left the
    # source camera at the entry, so the formation scan found no Magus.
    "Magus (Ocean)": dict(
        x=120,
        y=143,
        facing=0,
        description=(
            "Magus at North Cape: talk to him below his spot; the original flashback "
            'and "fight me?" Yes stage the battle. Prepared party.'
        ),
        steps=[
            dict(kind="wait", frames=30),
            dict(kind="hold", keys=64, frames=8),
            dict(kind="wait", frames=8),
            dict(kind="hold", keys=1, frames=4),
            dict(kind="battle"),
        ],
        timeout=30 + 8 + 8 + 4 + 6350,
    ),  # the flashback's fades from black included
}

# Rows the ROM's own route defines without a solver state: the scene, entry and
# story come from the script. Golem Sisters: scene 414 loads Golem (95) twice;
# object 0 arms object 12 while story < C9 and global $F8 bit 7 is clear, and
# object 12 calls Dalton's scene once the lead walks above tile row 19 from
# scene 413's entrance (128,463).
# The Factory staircase follows four-pixel corners. Eight-update input groups
# retain the observed neutral visits and follower history before Robo's scene.
R_SERIES_WALK = (
    (32, 16),
    (128, 44),
    (32, 4),
    (128, 4),
    (32, 4),
    (128, 4),
    (32, 4),
    (128, 4),
    (32, 4),
    (128, 4),
    (32, 308),
    (64, 4),
    (32, 4),
    (64, 4),
    (32, 4),
    (64, 4),
    (32, 4),
    (64, 4),
    (32, 8),
    (64, 336),
    (16, 8),
)
R_SERIES_STEPS = (
    [dict(kind="wait", frames=244)]
    + [
        step
        for keys, frames in R_SERIES_WALK
        for first in range(0, frames, 8)
        for step in (
            dict(kind="hold", keys=keys, frames=min(8, frames - first)),
            dict(kind="wait", frames=1),
        )
    ]
    + [dict(kind="battle")]
)

# From the entrance of a room in Ozzie's Fort up to its fight.
FORT_WALK = [
    dict(kind="wait", frames=30),
    dict(kind="approach", keys=64, frames=400),
    dict(kind="battle"),
]
ROUTE = {
    # Scene 172: the walk to Magus stops for two scenes on the way, and the fight
    # starts from his talk function. Up is held throughout, with A every other
    # group, so the approach does not depend on when a scene returns control.
    "Magus": dict(
        steps=[dict(kind="hold", keys=64 | (group & 1), frames=20) for group in range(200)]
        + [dict(kind="battle")],
        timeout=7000,
    ),
    # The sewer room 236 stages enemy 4 itself when the lead walks right.
    "Krawlie": dict(
        scene=236,
        x=584,
        y=128,
        facing=3,
        previous_scene=236,
        previous_x=36,
        previous_y=7,
        steps=[dict(kind="approach", keys=16, frames=80), dict(kind="battle")],
        timeout=4000,
    ),
    # Scene 363 object 22 requires D2=0, tile y=25 and x<=16 before
    # scattering the party and summoning object 21's F3 sprite.
    "Golem Boss": dict(
        scene=363,
        x=232,
        y=383,
        facing=0,
        story=0xCF,
        era=1,
        previous_scene=363,
        previous_x=14,
        previous_y=23,
        **{"global": {"85": 0x80, "175": 0x67, "186": 0x8E, "210": 0}},
        reserve=[5, 4],
        description=(
            "Golem Boss: walk south along the Blackbird wing into its original "
            "summoning scene. Prepared entry and party."
        ),
        steps=[
            dict(kind="wait", frames=60),
            dict(kind="hold", keys=128, frames=70),
            dict(kind="battle"),
        ],
        timeout=12000,
    ),
    # The fort's four fights are in four rooms: Flea alone in 183 (from 177), Slash
    # alone in 184 (from 178), all three in 180 and Ozzie alone in 181 (from 180).
    # Global $A1 bits 2 and 3 mark the solo fights won, so theirs start with them
    # clear. The fight with all three starts as the party arrives; the others wait
    # for the lead at tile row 40, or 38 for Ozzie's last.
    "Diva Flea": dict(
        scene=183,
        x=632,
        y=735,
        facing=0,
        story=0xD5,
        previous_scene=177,
        previous_x=6,
        previous_y=4,
        **{"global": {"85": 0x80, "161": 0}},
        description=(
            "Diva Mayon\u00e9: walk up in her room of the fort; the original scene stages the "
            "fight. Prepared party."
        ),
        steps=FORT_WALK,
        timeout=6000,
    ),
    "Super Slash": dict(
        scene=184,
        x=632,
        y=735,
        facing=0,
        story=0xD5,
        previous_scene=178,
        previous_x=22,
        previous_y=12,
        **{"global": {"85": 0x80, "161": 0}},
        description=(
            "Super Soizo: walk up in his room of the fort; the original scene stages the "
            "fight. Prepared party."
        ),
        steps=FORT_WALK,
        timeout=6000,
    ),
    "Ozzie the Great": dict(
        scene=180,
        x=664,
        y=367,
        facing=0,
        story=0xD5,
        previous_scene=179,
        previous_x=10,
        previous_y=32,
        **{"global": {"85": 0x80, "161": 0x0C}},
        description=(
            "Vynega the Great, Super Soizo and Diva Mayon\u00e9: arrive in the fort's hall "
            "after both solo fights. Prepared party."
        ),
        steps=[dict(kind="battle")],
        timeout=6000,
    ),
    "Ozzie (last stand)": dict(
        scene=181,
        x=376,
        y=735,
        facing=0,
        story=0xD5,
        previous_scene=180,
        previous_x=40,
        previous_y=4,
        **{"global": {"85": 0x80, "161": 0x1C}},
        description=(
            "Vynega alone in the last room of the fort, after the fight with all three. "
            "Prepared party."
        ),
        steps=FORT_WALK,
        timeout=6000,
    ),
    # Scene 235 object 10 restores power at story 3F and sets $1ED. Its
    # elevator's E0 E6 02 1A 3B returns to (424,960), setting $58 bit 4.
    "R-Series": dict(
        scene=230,
        x=424,
        y=960,
        facing=1,
        story=0x3F,
        previous_scene=235,
        previous_x=51,
        previous_y=8,
        era=2,
        **{"global": {"85": 0x80, "88": 0x15, "493": 1}},
        description=(
            "R-Series: return after restoring Factory power; the original Robo scene "
            "stages all six robots. Prepared party."
        ),
        steps=R_SERIES_STEPS,
        timeout=12000,
    ),
    "Heckran": dict(
        scene=47,
        x=840,
        y=544,
        story=0x4E,
        previous_scene=47,
        previous_x=14,
        previous_y=33,
        description=(
            "Heckran: walk north from the cave entrance and let the scene stage its battle; "
            "prepared party and flags."
        ),
        steps=[
            dict(kind="wait", frames=123),
            dict(kind="hold", keys=64, frames=40),
            dict(kind="battle"),
        ],
        timeout=2880,
    ),
    "Rust Tyranno": dict(
        scene=197,
        x=128,
        y=976,
        story=0xD5,
        previous_scene=197,
        previous_x=8,
        previous_y=41,
        description=(
            "Rust Tyranno: enter from the chamber entrance and walk the original approach "
            "before the countdown battle; prepared party and flags."
        ),
        steps=[
            dict(kind="wait", frames=226),
            dict(kind="hold", keys=16, frames=56),
            dict(kind="hold", keys=64, frames=288),
            dict(kind="battle"),
        ],
        timeout=2400,
    ),
    # Scene 169, object 9 sets A3 bit 6 and scatters the followers after
    # Lost Souls. The subsequent approach retains their original centering.
    "Slash": dict(
        scene=169,
        x=136,
        y=943,
        story=0x88,
        previous_scene=169,
        previous_x=8,
        previous_y=58,
        **{"global": {"85": 0x80, "163": 0x32}},
        description=(
            "Soizo: complete Lost Souls and follow the original approach into the "
            "unarmed fight. Prepared party."
        ),
        steps=[
            dict(kind="wait", frames=60),
            dict(kind="hold", keys=64, frames=300),
            dict(kind="wait", frames=10),
            dict(kind="hold", keys=1, frames=4),
            dict(kind="encounter", frames=9000),
            dict(kind="hold", keys=64, frames=100),
            dict(kind="hold", keys=1, frames=4),
            dict(kind="battle"),
        ],
        timeout=12000,
    ),
    # F6:15B6 selects map 188 and script 511. Scene 396 aliases that script
    # with placeholder map 0. The scene-395 exit supplies (128,239).
    "Giga Gaia": dict(
        scene=397,
        x=128,
        y=239,
        facing=0,
        story=0xB4,
        previous_scene=395,
        previous_x=60,
        previous_y=1,
        description=(
            "Giga Gaia: approach the Mount Woe summit from its southern entrance. Prepared party."
        ),
        steps=[
            dict(kind="wait", frames=30),
            dict(kind="free", frames=30),
            dict(kind="approach", keys=64, frames=600),
            dict(kind="battle"),
        ],
        timeout=6000,
    ),
    "Golem Sisters": dict(
        scene=414,
        x=128,
        y=463,
        facing=0,
        story=0xC8,
        era=5,
        previous_scene=413,
        previous_x=15,
        previous_y=4,
        description=(
            "Golem Sisters: walk up from the Ocean Palace entrance; Dalton's original "
            "scene stages the fight. Prepared party and story."
        ),
        steps=[
            dict(kind="wait", frames=30),
            dict(kind="approach", keys=64, frames=600),
            dict(kind="battle"),
        ],
        timeout=30 + 600 + 3000,
    ),
}


# Leene Square's first-day Fair events (scene 5, 0x04CE..0x05C9) set global
# $55 bit 7, which removes the two NPCs on the stairs to the telepod (scene 439
# objects 16/17). No later event clears it, so every state past the Fair's
# first day carries it.
FAIR_FLAG, FAIR_DONE_BIT, FAIR_DONE_STORY = "85", 0x80, 8


def slug(name: str) -> str:
    return "boss-" + re.sub(
        "-+", "-", "".join(c.lower() if c.isalnum() else "-" for c in name).strip("-")
    )


def main() -> int:
    solved = json.loads((ROOT / "data/boss_solutions.json").read_text())
    path = ROOT / "data/checkpoints.json"
    catalog = json.loads(path.read_text(encoding="utf-8"))
    scenes = {
        s["id"]: s
        for s in json.loads((ROOT / "build/generated/opening-assets-manifest.json").read_text())[
            "scenes"
        ]
    }
    managed = {slug(name) for name in ROSTER}
    rows = [r for r in catalog["checkpoints"] if r["id"] not in managed]
    # A fight the oracle movies reach takes the story the original has there
    # (tools/checks/checkpoint_snes_flags.py); the solver's value only opens the script.
    snes = json.loads((ROOT / "data/checkpoint-snes-flags.json").read_text())["rows"]
    by_id = {r["id"]: r for r in rows}
    added, missing = 0, []
    for name, level_party in ROSTER.items():
        s = solved.get(name)
        if name in ROUTE:
            # Route overrides can replace a solver's entry or only its flags.
            # Keep the recorded tuple inputs until the final recipe override.
            source = s if s and "failed" not in s else {}
            entry = {
                key: value
                for key, value in ROUTE[name].items()
                if key in ("scene", "x", "y", "story", "era")
            }
            s = dict(
                source,
                **entry,
                flags=source.get("flags", {}),
                steps=source.get("steps", []),
                frames=source.get("frames", 0),
            )
        if not s or "failed" in s or "steps" not in s:
            missing.append(name)
            continue
        # The rows are keyed by the names of the originals and shown under this game's.
        shown = ds_names.rename_characters(name)
        level, party, gear = level_party
        prep = PREP.get(name, {})
        flags = {
            **{k: v for k, v in (s["flags"] or {}).items() if k != "0"},
            **prep.get("global", {}),
        }
        story = snes[slug(name)]["story"] if slug(name) in snes else s["story"]
        # The SNES state already holds what the original's own play set before the
        # fight; the solver's shortcut flags stay only where the arena needs them.
        if slug(name) in snes:
            flags = {k: v for k, v in flags.items() if int(k, 0) in SNES_FLAGS_SKIP}
        if story >= FAIR_DONE_STORY:
            flags[FAIR_FLAG] = flags.get(FAIR_FLAG, 0) | FAIR_DONE_BIT
        # Scene 493 removes Crono at story 204; the Death Peak returns him at 214.
        gone = 204 <= story < 214
        if gone:
            party = [c for c in party if c][:3] or [1, 2, 3]
        # An unplaced object or the solver's default can fall outside the map, and
        # the menu refuses such a row. Invoked fights don't depend on the spot.
        bx, by, bw, bh = scenes[s["scene"]]["bounds"]
        if not (bx <= s["x"] < bx + bw and by <= s["y"] < by + bh):
            s = dict(s, x=bx + bw // 2, y=by + bh // 2)
        rows.append(
            dict(
                id=slug(name),
                label="Boss: " + shown[:24],
                description=f"{shown}: the scene script runs to its own battle; prepared party and flags, not an earned route.",
                group="boss",
                scene=s["scene"],
                x=s["x"],
                y=s["y"],
                facing=0,
                story=story,
                level=level,
                gear=gear,
                previous_scene=s["scene"],
                previous_x=s["x"] // 16,
                previous_y=s["y"] // 16,
                era=s.get("era", 1),
                party=party,
                reserve=[c for c in (0, 1, 2, 3, 4, 5) if c not in party and not (gone and c == 0)],
                **({"global": flags} if flags else {}),
                **({"system": dict(prep["system"])} if "system" in prep else {}),
                timeout=s["frames"] + 1200,
                steps=[
                    dict(kind="invoke", keys=f)
                    if k == "invoke"
                    else dict(kind="hold", keys=k, frames=f)
                    if k
                    else dict(kind="wait", frames=f)
                    for k, f in s["steps"]
                ]
                + [dict(kind="battle")],
            )
        )
        if name in STORY_ROW:
            base = by_id[STORY_ROW[name]]
            rows[-1].update(
                era=base["era"],
                party=list(base["party"]),
                reserve=list(
                    base.get("reserve") or [c for c in (0, 1, 2, 3, 4, 5) if c not in base["party"]]
                ),
                **ENTRY.get(name, {}),
            )
            if slug(name) not in snes:
                rows[-1].update(story=base["story"], **{"global": dict(base.get("global", {}))})
        if name in ROUTE:
            rows[-1].update(ROUTE[name])
        if slug(name) in snes:
            observed = snes[slug(name)]
            rows[-1].update(
                story=story, party=list(observed["party"]), reserve=list(observed["reserve"])
            )
        added += 1
    catalog["checkpoints"] = rows
    path.write_text(
        json.dumps(catalog, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n"
    )
    print(f"{added} boss checkpoints; no solution: {missing}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
