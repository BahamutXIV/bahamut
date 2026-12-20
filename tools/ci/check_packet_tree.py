#!/usr/bin/env python3
"""Drift guard: game packet tree vs the vendored opcode catalog.

Checks src/common/protocol/game/{c2s,s2c}: every 0x-prefixed .h or
.cpp file names an opcode id that exists in the catalog on
the matching side (c2s against the World/Map Serverbound lists, s2c against
the World/Map Clientbound lists; lobby lists stay out - the game tree is the
World+Map dialect only). Files without a parsing 0x prefix are not checked.

Read-only, never writes. Ids come from the vendored manifest
data/opcodes.json and nowhere else, so the check is unconditional,
in-repo, and reads no sibling checkout. A missing, narrowed, or retyped
manifest is a hard failure. Refresh the manifest by hand with
tools/codegen/build_opcodes.py when the research catalog moves.

  python -m tools.ci.check_packet_tree             # check the real tree
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

from tools.codegen import build_opcodes

DIRECTIONS = ("c2s", "s2c")

OPCODE_PREFIX_RE = re.compile(r"^0[xX]([0-9a-fA-F]+)")


def find_repo_root() -> Path:
    return Path(__file__).resolve().parents[2]  # ci -> tools -> bahamut


def find_manifest_path(repo_root: Path) -> Path:
    return repo_root / "data" / "opcodes.json"


def manifest_schema_errors(manifest: dict) -> list[str]:
    """The manifest is the whole evidence base when no source catalog is
    reachable, so a narrowed or retyped one must fail rather than quietly
    accept less. Requires exactly the expected lists, plain integer ids, and
    a provenance entry count that matches what the lists actually hold."""
    lists = manifest.get("lists")
    if not isinstance(lists, dict):
        return ["vendored opcode manifest has no 'lists' object"]

    errors: list[str] = []
    expected = set(build_opcodes.LIST_NAMES)
    if set(lists) != expected:
        missing = sorted(expected - set(lists))
        extra = sorted(set(lists) - expected)
        if missing:
            errors.append(f"vendored opcode manifest is missing list(s): {missing}")
        if extra:
            errors.append(f"vendored opcode manifest has unknown list(s): {extra}")

    for name, ids in lists.items():
        if not isinstance(ids, list) or any(
            not isinstance(i, int) or isinstance(i, bool) for i in ids
        ):
            errors.append(f"vendored opcode manifest list {name} is not a list of ids")

    declared = manifest.get("_provenance", {}).get("entry_count")
    if declared is not None:
        actual = sum(len(ids) for ids in lists.values() if isinstance(ids, list))
        if declared != actual:
            errors.append(
                f"vendored opcode manifest declares {declared} ids but holds {actual}"
            )

    return errors


def load_manifest(manifest: dict) -> tuple[set[int], set[int]]:
    """Return (serverbound ids, clientbound ids) from the vendored manifest.

    The game/ tree holds the World+Map client dialect only, so lobby lists
    stay out and a lobby-only id cannot satisfy a game-tree file.
    """
    lists = manifest["lists"]
    serverbound = set(lists.get("WorldServerbound", [])) | set(
        lists.get("MapServerbound", [])
    )
    clientbound = set(lists.get("WorldClientbound", [])) | set(
        lists.get("MapClientbound", [])
    )
    return serverbound, clientbound


def catalog_ok(
    direction: str, opcode_id: int, serverbound: set[int], clientbound: set[int]
) -> bool:
    return opcode_id in (serverbound if direction == "c2s" else clientbound)


def iter_direction_files(root: Path, direction: str) -> list[Path]:
    d = root / "src" / "common" / "protocol" / "game" / direction
    if not d.is_dir():
        return []
    out = []
    for p in sorted(d.rglob("*")):
        if not p.is_file() or p.suffix not in (".h", ".cpp"):
            continue
        out.append(p)
    return out


def rel(root: Path, p: Path) -> str:
    return p.resolve().relative_to(root.resolve()).as_posix()


def check_tree(
    repo_root: Path, serverbound: set[int], clientbound: set[int]
) -> list[str]:
    errors: list[str] = []
    for direction in DIRECTIONS:
        for path in iter_direction_files(repo_root, direction):
            m = OPCODE_PREFIX_RE.match(path.name)
            if m is None:
                continue
            opcode_id = int(m.group(1), 16)
            if not catalog_ok(direction, opcode_id, serverbound, clientbound):
                errors.append(
                    f"{rel(repo_root, path)}: opcode 0x{opcode_id:04x} not found "
                    f"in a {direction}-compatible opcode manifest bucket"
                )
    return errors


def run(repo_root: Path, manifest_path: Path) -> list[str]:
    if not manifest_path.is_file():
        return [
            f"vendored opcode manifest not found at {manifest_path}; generate it "
            "with python -m tools.codegen.build_opcodes --source <research "
            "opcodes.json>"
        ]

    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    schema_errors = manifest_schema_errors(manifest)
    if schema_errors:
        return schema_errors

    serverbound, clientbound = load_manifest(manifest)
    return check_tree(repo_root, serverbound, clientbound)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.parse_args()

    repo_root = find_repo_root()
    errors = run(repo_root, find_manifest_path(repo_root))

    if errors:
        print("PACKET TREE DRIFT:", file=sys.stderr)
        for error in errors:
            print(f"  {error}", file=sys.stderr)
        return 1

    print("Packet tree OK: game/{c2s,s2c} matches data/opcodes.json")
    return 0


if __name__ == "__main__":
    sys.exit(main())
