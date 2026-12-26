"""Build the DS movie decoder from the pinned Gericom/MobiclipDecoder sources."""

from __future__ import annotations

import hashlib
import json
import subprocess
from pathlib import Path

import host

ROOT = Path(__file__).resolve().parents[1]
CHECKOUT = ROOT / "build/tools/MobiclipDecoder"
REPOSITORY = "https://github.com/Gericom/MobiclipDecoder"
COMMIT = "c88b67d3cca93de03d286f67f01ee40da605f5ae"
FILES = [
    "Containers/Mods/ModsDemuxer.cs",
    "Codec/Mobiclip/MobiclipDecoder.cs",
    "Codec/Mobiclip/MobiConst.cs",
    "Utils/IOUtil.cs",
    "Utils/FrameUtil.cs",
    "Codec/Sx/SxDecoder.cs",
]
EXECUTABLE = ROOT / "build/tools/ModsExtract.exe"
WRAPPER = [ROOT / "tools/ModsExtract.cs", ROOT / "tools/DecodedPicture.cs"]


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def build_decoder():
    """Compile the decoder when its sources changed; return its path and identity."""
    if not CHECKOUT.exists():
        raise SystemExit(f"Missing movie decoder. {host.SETUP}")
    version = subprocess.check_output(
        ["git", "-C", str(CHECKOUT), "rev-parse", "HEAD"], text=True
    ).strip()
    if version != COMMIT:
        raise ValueError("Unexpected decoder revision")
    sources = WRAPPER + [CHECKOUT / "LibMobiclip" / name for name in FILES]
    identity = dict(
        repository=REPOSITORY,
        commit=version,
        sources={str(p.relative_to(ROOT)).replace("\\", "/"): sha(p) for p in sources},
    )
    stamp = EXECUTABLE.with_suffix(".json")
    if not (EXECUTABLE.exists() and stamp.exists() and json.loads(stamp.read_text()) == identity):
        host.compile_csharp(
            EXECUTABLE, "-noconfig", "-unsafe+", "-r:System.dll", "-r:System.Core.dll", *sources
        )
        stamp.write_text(json.dumps(identity, indent=2) + "\n")
    return EXECUTABLE, identity
