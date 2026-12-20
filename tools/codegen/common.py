"""Shared check-or-write helper for the tools.codegen generators."""

from __future__ import annotations

import sys
from pathlib import Path
from typing import Any

import yaml

# The C parser keeps the large catalogs cheap to load.
_YAML_LOADER = getattr(yaml, "CSafeLoader", yaml.SafeLoader)


def load_yaml(path: Path) -> Any:
    """Parse one YAML data file."""
    return yaml.load(path.read_text(encoding="utf-8"), Loader=_YAML_LOADER)


def write_or_check(
    targets: dict[Path, str], check: bool, root: Path, regen_hint: str
) -> int:
    """Write each generated file, or verify it byte-for-byte in check mode.

    ``targets`` maps an output path to its wanted content. In check mode any
    file that differs from its wanted content is reported and the function
    returns 1; otherwise every target is written and it returns 0. Files are
    written with ``newline=""`` so the committed output stays LF and the gate
    can treat regeneration as a byte-identical diff.
    """
    if check:
        stale = [
            path.relative_to(root)
            for path, want in targets.items()
            if (path.read_bytes() if path.exists() else None) != want.encode("utf-8")
        ]
        if stale:
            print(f"STALE (regenerate with {regen_hint}):", file=sys.stderr)
            for path in stale:
                print(f"  {path}", file=sys.stderr)
            return 1
        return 0

    for path, want in targets.items():
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(want, encoding="utf-8", newline="")
        print(f"Wrote {path.relative_to(root)}")
    return 0
