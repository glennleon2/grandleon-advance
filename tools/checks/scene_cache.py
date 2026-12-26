"""Local cache of decoded scenes shared by the checks that read many of them.

Only JSON data is loaded. ROM and every decoder source participate in the key;
changing an extractor cannot reuse old geometry or graphics silently.
"""

from __future__ import annotations

import base64
import gzip
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def decoder_digest():
    digest = hashlib.sha256(b"ct-scene-cache-v1")
    paths = [
        Path(__file__),
        ROOT / "tools/extract_opening_assets.py",
        ROOT / "tools/gba_video.py",
        ROOT / "tools/field_palette.py",
        ROOT / "tools/field_tiles.py",
        ROOT / "tools/cloud_seams.py",
        ROOT / "tools/hull_light.py",
        ROOT / "tools/world_script_walk.py",
        *sorted((ROOT / "third_party/belthasar/assets").glob("*.py")),
    ]
    for path in paths:
        digest.update(path.name.encode())
        digest.update(path.read_bytes())
    return digest.hexdigest()


def _encode(value):
    if isinstance(value, (bytes, bytearray)):
        return {"$bytes": base64.b64encode(value).decode("ascii")}
    if isinstance(value, dict):
        if any(not isinstance(key, str) for key in value):
            return {"$pairs": [[_encode(key), _encode(item)] for key, item in value.items()]}
        return {key: _encode(item) for key, item in value.items()}
    if isinstance(value, tuple):
        return {"$tuple": [_encode(item) for item in value]}
    if isinstance(value, list):
        return [_encode(item) for item in value]
    return value


def _decode(value):
    if set(value) == {"$bytes"}:
        return base64.b64decode(value["$bytes"], validate=True)
    if set(value) == {"$tuple"}:
        return tuple(value["$tuple"])
    if set(value) == {"$pairs"}:
        return dict(value["$pairs"])
    return value


class SceneCache:
    def __init__(self, rom, directory=None):
        key = hashlib.sha256(rom).hexdigest() + "-" + decoder_digest()
        self.directory = Path(directory or ROOT / "build/cache/scenes") / key
        self.directory.mkdir(parents=True, exist_ok=True)

    def load(self, sid):
        path = self.directory / f"{sid}.json.gz"
        if not path.exists():
            return None
        try:
            with gzip.open(path, "rt", encoding="utf-8") as stream:
                scene = json.load(stream, object_hook=_decode)
            if scene["id"] != sid:
                return None
            return scene
        except (OSError, ValueError, KeyError, TypeError, EOFError):
            return None

    def store(self, scene):
        path = self.directory / f"{scene['id']}.json.gz"
        temporary = path.with_suffix(".tmp")
        with gzip.open(temporary, "wt", encoding="utf-8") as stream:
            json.dump(_encode(scene), stream, separators=(",", ":"))
        temporary.replace(path)
