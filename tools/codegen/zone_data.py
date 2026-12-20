"""Shared loader for the per-zone data directories under data/zones/.

Each directory holds a `zone.yaml` whose `id` is the zone identity; the
directory name is free-form. Builders for zone record files use
`zone_directories` to map ids to directories and `load_zone_files` to read one
record type across all zones.
"""

from __future__ import annotations

from pathlib import Path
from typing import Any

import yaml

ZONES_DIR = Path("data") / "zones"
ZONE_FILE = "zone.yaml"


class ZoneDataError(ValueError):
    """Raised when the zone directories are inconsistent."""


class _UniqueKeyLoader(yaml.SafeLoader):
    """Safe loader that rejects duplicate mapping keys."""

    def construct_mapping(self, node, deep=False):
        seen = set()
        for key_node, _ in node.value:
            key = self.construct_object(key_node, deep=deep)
            if key in seen:
                raise ZoneDataError(f"duplicate key {key!r} {node.start_mark}")
            seen.add(key)
        return super().construct_mapping(node, deep=deep)


def load_yaml(path: Path) -> Any:
    """Parse one YAML file, rejecting duplicate keys."""

    try:
        return yaml.load(path.read_text(encoding="utf-8"), Loader=_UniqueKeyLoader)
    except yaml.YAMLError as error:
        raise ZoneDataError(f"{path}: {error}") from error


def _subdirectories(root: Path) -> list[Path]:
    zones = root / ZONES_DIR
    return sorted(p for p in zones.iterdir() if p.is_dir()) if zones.is_dir() else []


def zone_directories(root: Path) -> dict[int, Path]:
    """Map every zone id to its directory by reading each `zone.yaml` id."""

    found: dict[int, Path] = {}
    for directory in _subdirectories(root):
        zone_file = directory / ZONE_FILE
        if not zone_file.is_file():
            continue
        document = load_yaml(zone_file)
        zone_id = document.get("id") if isinstance(document, dict) else None
        if not isinstance(zone_id, int) or isinstance(zone_id, bool) or zone_id < 0:
            raise ZoneDataError(f"{zone_file}: id must be a non-negative integer")
        if zone_id in found:
            raise ZoneDataError(
                f"{zone_file}: duplicate zone id {zone_id} (also {found[zone_id].name})"
            )
        found[zone_id] = directory
    return found


def load_zone_files(root: Path, filename: str) -> list[tuple[int, Path, Any]]:
    """Parse `filename` in every zone directory that has it, sorted by zone id.

    A directory holding `filename` without a `zone.yaml` is an error.
    """

    directories = zone_directories(root)
    owned = set(directories.values())
    for directory in _subdirectories(root):
        if (directory / filename).is_file() and directory not in owned:
            raise ZoneDataError(f"{directory / filename}: directory has no {ZONE_FILE}")
    loaded = []
    for zone_id, directory in sorted(directories.items()):
        path = directory / filename
        if path.is_file():
            loaded.append((zone_id, path, load_yaml(path)))
    return loaded
