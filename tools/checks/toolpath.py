"""Let the checks import the asset tools one folder up."""

from pathlib import Path
import sys

sys.path.insert(1, str(Path(__file__).resolve().parents[1]))
