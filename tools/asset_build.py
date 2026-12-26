"""Extract every game asset from the player's ROMs, once.

Each step is one tool in this folder. Its first run records the files it read,
the modules it imported and the files it wrote (tools/run_step.py); later
builds skip it while all of those are unchanged. Steps that do not need each
other run side by side.
"""

from __future__ import annotations

import hashlib
import json
import os
import subprocess
import sys
import threading
import time
from concurrent.futures import FIRST_COMPLETED, ThreadPoolExecutor, wait
from dataclasses import dataclass
from pathlib import Path

import roms

ROOT = Path(__file__).resolve().parents[1]
STAMPS = ROOT / "build/stamps"
LOGS = ROOT / "build/logs"
DIGESTS = ROOT / "build/file-digests.json"
GENERATED = "build/generated"
PARALLEL_STEPS = max(2, min(8, (os.cpu_count() or 2) // 2))
# NumPy's matrix library starts a thread for every processor in every step.
STEP_ENVIRONMENT = {
    "PYTHONIOENCODING": "utf-8",
    "OPENBLAS_NUM_THREADS": str(max(1, (os.cpu_count() or 2) // PARALLEL_STEPS)),
}


@dataclass(frozen=True)
class Step:
    """One tool run. `after` names the steps whose files it reads."""

    name: str
    command: str
    after: tuple[str, ...] = ()

    @property
    def arguments(self):
        return ["tools/" + self.command.split()[0], *self.command.split()[1:]]


def step(name, command, *after):
    return Step(name, command, after)


OUT = f"--out {GENERATED}"
STEPS = (
    # The DS cartridge's file system, code and decoded tables.
    step("nds files", "extract_nds_assets.py"),
    step("nds content", "decode_nds_content.py", "nds files"),
    step(
        "nds catalogs",
        f"nds_runtime_assets.py --generate-c {GENERATED}/nds_runtime_assets.c",
        "nds content",
    ),
    step("nds extras", f"nds_extras.py --generate-c {GENERATED}/extras_assets.c", "nds content"),
    step(
        "nds viewers",
        f"extras_viewer_assets.py --out {GENERATED}/extras_viewer_assets.c",
        "nds content",
    ),
    step("nds unlocks", "nds_extras_unlocks.py", "nds content"),
    step("nds artwork", "nds_extra_views.py", "nds catalogs"),
    step("nds music", "nds_music.py --generate-assets", "nds content"),
    step("nds battles", "dream_content.py", "nds catalogs"),
    step("nds routes", "dream_routes.py", "nds catalogs"),
    step("nds dialogue", "dream_text.py", "nds routes"),
    step("nds actors", "dream_sprite_assets.py", "nds routes"),
    step("nds rooms", "dream_field_assets.py", "nds routes"),
    step("nds boss stage", "eclipse_stage_assets.py", "nds content"),
    step("nds movies", f"theater_movies.py --out {GENERATED}/theater_movies.s", "nds content"),
    step("lavos stage", "lavos_stage_assets.py"),
    step("map paper", f"area_map_paper.py {OUT}", "nds content"),
    step("map stairs", f"area_map_stairs.py {OUT}"),
    # The SNES cartridge's maps, scripts, text, art and music.
    step("maps", f"extract_opening_assets.py {OUT}", "nds catalogs"),
    step("events", f"extract_events.py {OUT}", "nds catalogs"),
    step("music", f"extract_music.py {OUT}", "nds catalogs"),
    step("title", f"extract_boot_assets.py {OUT}", "nds catalogs"),
    step("title tiles", "pack_title_assets.py", "title"),
    step("gate warp", f"extract_warp_assets.py {OUT}", "nds catalogs"),
    step("battles", f"extract_battle_assets.py {OUT}", "nds catalogs"),
    step("battle animation", f"extract_battle_animation_assets.py {OUT}", "nds catalogs"),
    step("battle scripts", f"extract_battle_script_assets.py {OUT}", "nds catalogs"),
    step("dissolves", "extract_dissolve_deltas.py", "maps", "nds actors"),
    step("overworld", f"extract_world_ambient.py {OUT}", "nds catalogs"),
    step("overworld labels", f"extract_world_labels.py {OUT}", "nds catalogs"),
    step("overworld travel", f"extract_world_travel.py {OUT}", "nds catalogs"),
    step("shops", f"extract_shop_assets.py {OUT}", "nds catalogs"),
    step("captions", f"extract_field_caption.py {OUT}", "nds catalogs"),
    step("staff pages", f"extract_credits_assets.py {OUT}", "nds catalogs"),
    step("map animation", f"extract_field_animation.py {OUT}", "maps"),
    # Cutscenes that depend on what the running SNES game shows.
    step("start state", "snes_oracle.py --route data/bedroom-oracle-route.json", "nds catalogs"),
    step("sequences", "extract_sequence_assets.py", "nds catalogs"),
    step("sequence recordings", f"extract_sequence_streams.py capture {OUT}", "start state"),
    step("sequence streams", f"extract_sequence_streams.py encode {OUT}", "sequence recordings"),
    step("sequence playback", "pack_sequence_playback.py", "sequence streams"),
    step("planet probe", "probe_lavos_fall.py", "start state"),
    step(
        "planet recording",
        "extract_sequence_streams.py capture --only 24"
        " --out build/re/native-lavos-source/presentation",
        "start state",
    ),
    step("planet scene", f"extract_lavos_fall_assets.py {OUT}", "planet probe", "planet recording"),
    step("eruption scene", f"extract_lavos_rise_assets.py {OUT}", "nds catalogs"),
    step("crash probe", "probe_epoch_crash.py", "start state"),
    step("crash scene", f"extract_epoch_crash_assets.py {OUT}", "crash probe"),
    step("crash samples", f"extract_epoch_crash_samples.py {OUT}", "crash probe", "sequences"),
    # Material made for this port.
    step("window font", "make_small_font.py"),
    step("checkpoints", f"checkpoints.py --generate {GENERATED}/checkpoint_assets.c"),
    step("health page", f"make_health_page.py {OUT}"),
    step("dialogue portraits", f"make_dialogue_portraits.py {OUT}"),
    # Lossless packing of the finished arrays.
    step(
        "check", "check_generated_assets.py", "map animation", "events", "overworld", "staff pages"
    ),
    step("pack", "pack_assets.py", "check", "nds rooms", "nds actors"),
    step("share", "share_exact_assets.py", "pack", "shops", "dissolves"),
)


class FileDigests:
    """SHA-256 of project files, remembered while size and time are unchanged."""

    def __init__(self):
        try:
            self.known = json.loads(DIGESTS.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            self.known = {}
        self.lock = threading.Lock()

    def __call__(self, name):
        try:
            stat = (ROOT / name).stat()
        except OSError:
            return None
        key = [stat.st_size, stat.st_mtime_ns]
        record = self.known.get(name)
        if record is None or record[:2] != key:
            with (ROOT / name).open("rb") as stream:
                record = [*key, hashlib.file_digest(stream, "sha256").hexdigest()]
            with self.lock:
                self.known[name] = record
        return record[2]

    def save(self):
        with self.lock:
            DIGESTS.write_text(json.dumps(self.known), encoding="utf-8")


def file_name(name):
    return name.replace(" ", "-")


class Build:
    """One pass over the steps, running those that are out of date."""

    def __init__(self, forced=()):
        self.steps = {row.name: row for row in STEPS}
        unknown = set(forced) - set(self.steps)
        if unknown:
            raise SystemExit(f"Unknown steps: {', '.join(sorted(unknown))}")
        self.forced = set(forced)
        self.digest = FileDigests()
        self.stamps = {}
        self.began = {}

    def stamp_path(self, name):
        return STAMPS / (file_name(name) + ".json")

    def current(self, row):
        """The stamp of a step whose command, inputs and outputs are unchanged."""
        if row.name in self.forced:
            return None
        try:
            stamp = json.loads(self.stamp_path(row.name).read_text(encoding="utf-8"))
        except (OSError, ValueError):
            return None
        if stamp["command"] != row.command:
            return None
        if not all((ROOT / name).exists() for name in stamp["outputs"]):
            return None
        if any(self.digest(name) != digest for name, digest in stamp["inputs"].items()):
            return None
        return stamp

    def run(self, row):
        """Bring one step up to date and return its record."""
        stamp = self.current(row)
        if stamp is not None:
            return stamp
        self.stamp_path(row.name).unlink(missing_ok=True)
        record = STAMPS / (file_name(row.name) + ".new")
        log = LOGS / (file_name(row.name) + ".log")
        begin = time.monotonic()
        self.began[row.name] = time.time()
        with log.open("w", encoding="utf-8") as stream:
            result = subprocess.run(
                [sys.executable, "tools/run_step.py", str(record), *row.arguments],
                cwd=ROOT,
                stdout=stream,
                stderr=subprocess.STDOUT,
                env={**os.environ, **STEP_ENVIRONMENT},
            )
        if result.returncode:
            tail = log.read_text(encoding="utf-8", errors="replace").splitlines()[-15:]
            raise SystemExit("\n".join([f"{row.name} failed; see {log}", *tail]))
        used = json.loads(record.read_text(encoding="utf-8"))
        record.unlink()
        print(f"  {row.name}: {time.monotonic() - begin:.0f} s", flush=True)
        return dict(command=row.command, **used)

    def ancestors(self, name):
        found = set()
        for parent in self.steps[name].after:
            found |= {parent} | self.ancestors(parent)
        return found

    def check_order(self):
        """Every generated file a step reads must come from a step it runs after."""
        makers = {}
        for name, stamp in self.stamps.items():
            for output in stamp["outputs"]:
                makers.setdefault(output, set()).add(name)
        for name, stamp in self.stamps.items():
            allowed = self.ancestors(name) | {name}
            for used in stamp["inputs"]:
                if used in makers and not makers[used] & allowed:
                    maker = ", ".join(sorted(makers[used]))
                    raise SystemExit(f"Step '{name}' reads {used} but does not run after '{maker}'")

    def edited_since(self, name, began):
        """Whether one of the step's tools or data files was changed while it ran."""
        sources = (n for n in self.stamps[name]["inputs"] if n.startswith(("tools/", "data/")))
        return any((ROOT / n).stat().st_mtime > began for n in sources)

    def write_stamps(self):
        """Record the finished steps with the files as the whole build left them.

        The packing steps rewrite some of their own inputs, so digests are taken
        only once nothing else will change those files.
        """
        for name, began in self.began.items():
            if name in self.stamps and not self.edited_since(name, began):
                stamp = dict(self.stamps[name])
                stamp["inputs"] = {used: self.digest(used) for used in stamp["inputs"]}
                self.stamp_path(name).write_text(json.dumps(stamp, indent=1), encoding="utf-8")
        self.digest.save()

    def all(self):
        waiting, running = dict(self.steps), {}
        with ThreadPoolExecutor(PARALLEL_STEPS) as pool:
            try:
                while waiting or running:
                    ready = [r for r in waiting.values() if all(p in self.stamps for p in r.after)]
                    for row in ready:
                        running[pool.submit(self.run, row)] = waiting.pop(row.name).name
                    done, _ = wait(running, return_when=FIRST_COMPLETED)
                    for future in done:
                        self.stamps[running.pop(future)] = future.result()
            finally:
                pool.shutdown(cancel_futures=True)
                self.write_stamps()
        self.check_order()


def extract_assets(forced=()):
    """Extract what is missing or out of date; return the names of the steps that ran."""
    for extension in roms.SHA256:
        roms.find_rom(extension)
    STAMPS.mkdir(parents=True, exist_ok=True)
    LOGS.mkdir(parents=True, exist_ok=True)
    build = Build(forced)
    build.all()
    return list(build.began)
