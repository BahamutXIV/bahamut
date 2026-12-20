#!/usr/bin/env python3
"""Emit the pinned scripts/enum/zone.lua from zones display names.

The per-zone data files own zone ids and player-facing place names. The
append-only pin manifest owns emitted identifiers and rejects new collisions.

Run from repo root:

    python -m tools.codegen.build_zone_table
    python -m tools.codegen.build_zone_table --check
"""

from __future__ import annotations

import argparse
import pathlib
import sys

from . import common
from .engine import load_seed_family
from .enum_pins import derive_identifier, load_pins, resolve_pinned_enum


LUA_HEADER = """\
-----------------------------------
-- Zones
-- GENERATED from data/zones/*/zone.yaml; names pinned in data/enums/zone.yaml. Do not edit.
-----------------------------------

bahamut = bahamut or {}

---@enum bahamut.zone
bahamut.zone =
{
"""


def enum_base(display_name: str, internal_name: str | None = None) -> str:
    """Convert one SQL display name to an upper-snake Lua identifier.

    Placeholder display strings (for example, a marker-only ``[@1F]`` row)
    fall back to the server's internal zone name.
    """

    return derive_identifier(display_name, internal_name)


def enum_members(root: pathlib.Path) -> list[tuple[str, int]]:
    """Return pinned enum names and values in zone id order."""

    rows = [row.raw for row in load_seed_family(root, "zones").rows]
    pins = load_pins(root / "data" / "enums" / "zone.yaml")
    return resolve_pinned_enum(
        rows,
        pins,
        source_id=lambda row: row["id"],
        derive_name=lambda row: enum_base(row["place_name"], row["zone_name"]),
    )


def emit_lua(members: list[tuple[str, int]]) -> str:
    width = max(len(name) for name, _ in members) + 1
    out = [LUA_HEADER]
    for name, zone_id in members:
        out.append(f"    {name:<{width}}= {zone_id},\n")
    out.append("}\n")
    return "".join(out)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build the Lua zone enum")
    parser.add_argument("--root", default=".", help="repo root")
    parser.add_argument(
        "--check",
        action="store_true",
        help="verify the committed Lua matches the zone files; do not write",
    )
    args = parser.parse_args(argv)

    root = pathlib.Path(args.root).resolve()
    out_path = root / "scripts" / "enum" / "zone.lua"
    want = emit_lua(enum_members(root))

    return common.write_or_check(
        {out_path: want},
        args.check,
        root,
        "python -m tools.codegen.build_zone_table",
    )


if __name__ == "__main__":
    sys.exit(main())
