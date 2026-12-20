#!/usr/bin/env python3
"""Build the actor-class graphic id enum from sql/actor_class_graphic.sql."""

from __future__ import annotations

import argparse
import pathlib
import re
import sys

from . import common
from .enum_pins import load_pins, resolve_pinned_enum


ROW_RE = re.compile(r"^INSERT INTO actor_class_graphic VALUES \(([^)]+)\);$")
EXPECTED_COLUMN_COUNT = 40


def read_rows(path: pathlib.Path) -> list[tuple[int, ...]]:
    rows: list[tuple[int, ...]] = []
    for line in path.read_text(encoding="utf-8").splitlines():
        match = ROW_RE.match(line)
        if match is None:
            continue
        row = tuple(int(value) for value in match.group(1).split(", "))
        if len(row) != EXPECTED_COLUMN_COUNT:
            raise ValueError(
                f"actor_class_graphic row {row[0]} has {len(row)} columns; "
                f"expected {EXPECTED_COLUMN_COUNT}"
            )
        rows.append(row)

    ids = [row[0] for row in rows]
    if len(ids) != len(set(ids)):
        raise ValueError("actor_class_graphic source contains duplicate ids")
    return rows


def render(root: pathlib.Path) -> str:
    rows = read_rows(root / "sql" / "actor_class_graphic.sql")
    values = [row[0] for row in rows]
    members = resolve_pinned_enum(
        values,
        load_pins(root / "data" / "enums" / "actor_class_graphic.yaml"),
        source_id=lambda value: value,
        derive_name=lambda value: f"ID_{value}",
    )
    width = max(len(name) for name, _value in members) + 1
    lines = [
        "-----------------------------------\n",
        "-- Actor Class Graphics\n",
        "-- GENERATED from sql/actor_class_graphic.sql; names pinned in data/enums/actor_class_graphic.yaml. Do not edit.\n",
        "-----------------------------------\n",
        "\nbahamut = bahamut or {}\n\n",
        "---@enum bahamut.actorClassGraphic\n",
        "bahamut.actorClassGraphic =\n",
        "{\n",
    ]
    lines.extend(f"    {name:<{width}}= {value},\n" for name, value in members)
    lines.append("}\n")
    return "".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Build the actor-class graphic Lua enum"
    )
    parser.add_argument("--root", default=".")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args(argv)
    root = pathlib.Path(args.root).resolve()
    return common.write_or_check(
        {root / "scripts" / "enum" / "actor_class_graphic.lua": render(root)},
        args.check,
        root,
        "python -m tools.codegen.build_actor_class_graphic_table",
    )


if __name__ == "__main__":
    sys.exit(main())
