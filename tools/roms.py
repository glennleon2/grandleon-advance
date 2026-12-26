"""Find the player's own ROM dumps by content, whatever the files are called."""

from __future__ import annotations

import functools
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FOLDERS = (ROOT, ROOT / "roms")
CACHE = ROOT / "build/rom-hashes.json"
COPIER_HEADER_BYTES = 512
SNES_ROM_BYTES = 4194304
SHA256 = {
    ".sfc": "06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9",
    ".nds": "46df8e729e5f0d67ad382ff208d803efd88154a16b39e820d318bb1a1e7549d5",
}


class MissingRom(FileNotFoundError):
    """No file in the ROM folders has the expected contents."""


def file_sha256(path):
    """Hash a ROM, leaving out the copier header some .sfc dumps start with."""
    digest = hashlib.sha256()
    with open(path, "rb") as source:
        if path.stat().st_size == SNES_ROM_BYTES + COPIER_HEADER_BYTES:
            source.seek(COPIER_HEADER_BYTES)
        while block := source.read(1 << 20):
            digest.update(block)
    return digest.hexdigest()


def cached_sha256(path, cache):
    """Reuse a recorded hash while the file's size and time are unchanged."""
    stat = path.stat()
    key = [stat.st_size, stat.st_mtime_ns]
    record = cache.get(str(path))
    if not record or record[:2] != key:
        record = [*key, file_sha256(path)]
        cache[str(path)] = record
        CACHE.parent.mkdir(parents=True, exist_ok=True)
        CACHE.write_text(json.dumps(cache, indent=2) + "\n", encoding="utf-8")
    return record[2]


@functools.lru_cache(maxsize=None)
def find_rom(extension):
    """Return the ROM with this extension whose SHA-256 is the supported one."""
    try:
        cache = json.loads(CACHE.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        cache = {}
    candidates = [path for folder in FOLDERS for path in sorted(folder.glob("*" + extension))]
    for path in candidates:
        if cached_sha256(path, cache) == SHA256[extension]:
            return path
    found = ", ".join(path.name for path in candidates) or "none"
    raise MissingRom(
        f"Put your {extension} dump in {ROOT} or {ROOT / 'roms'}.\n"
        f"Expected SHA-256: {SHA256[extension]}\n"
        f"{extension} files checked: {found}"
    )


def snes_rom():
    """Path of the verified .sfc dump."""
    return find_rom(".sfc")


def nds_rom():
    """Path of the verified .nds dump."""
    return find_rom(".nds")


def have_rom(extension):
    """Whether a verified dump is present, for tests that need one."""
    try:
        find_rom(extension)
    except MissingRom:
        return False
    return True
