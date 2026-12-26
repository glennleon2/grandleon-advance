"""Run one build tool and record which project files it used.

The record is what lets tools/asset_build.py skip the tool next time: it lists
the files the tool read, the local modules it imported and the files it wrote.
Files read by programs the tool starts itself are not seen.
"""

from __future__ import annotations

import json
import os
import runpy
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
IGNORED = ("build/previews/", "build/rom-hashes.json", "build/file-digests.json", "build/logs/")


def project_name(path):
    """The path relative to the project with forward slashes, or None outside it."""
    try:
        name = Path(os.path.abspath(os.fsdecode(path))).relative_to(ROOT).as_posix()
    except (TypeError, ValueError):
        return None
    return None if "__pycache__" in name or name.startswith(IGNORED) else name


class FileUse:
    """Project files opened so far, split by what was first done with them."""

    def __init__(self):
        self.inputs, self.outputs = set(), set()

    def audit(self, event, arguments):
        if event != "open" or isinstance(arguments[0], int):
            return
        path, mode, flags = arguments
        name = project_name(path)
        if name is None or os.path.isdir(ROOT / name):
            return
        writes = any(letter in (mode or "") for letter in "wax+") if mode else flags & 3
        if writes:
            self.outputs.add(name)
        elif name not in self.outputs:
            self.inputs.add(name)

    def imported(self):
        names = (
            project_name(getattr(module, "__file__", None)) for module in [*sys.modules.values()]
        )
        return {name for name in names if name}


def main():
    record, script, *arguments = sys.argv[1:]
    sys.argv = [script, *arguments]
    sys.path[0] = str(ROOT / "tools")
    use = FileUse()
    sys.addaudithook(use.audit)
    status = 0
    try:
        runpy.run_path(str(ROOT / script), run_name="__main__")
    except SystemExit as stop:
        status = stop.code
    if status:
        raise SystemExit(status)
    outputs = {name for name in use.outputs if (ROOT / name).exists()}
    inputs = {name for name in use.inputs | use.imported() if (ROOT / name).exists()}
    Path(record).write_text(
        json.dumps(dict(inputs=sorted(inputs | {script}), outputs=sorted(outputs))),
        encoding="utf-8",
    )


if __name__ == "__main__":
    main()
