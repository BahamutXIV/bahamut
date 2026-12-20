#!/usr/bin/env python3
"""Emit the curated action enum from pinned action SQL rows.

``sql/actions.sql`` contains the imported action definitions. The enum pin
manifest selects which IDs receive stable Lua and C++ identifiers; the remaining
catalog rows remain available to the runtime without requiring Lua enum names.
Catalog names are not unique across classes or repeated variants.

Run from repo root:

    python -m tools.codegen.build_action_table
    python -m tools.codegen.build_action_table --check
    python -m tools.codegen.build_action_table --build-dir build --cpp-only
"""

from __future__ import annotations

import argparse
import pathlib
import sys
from dataclasses import dataclass

from . import common
from . import cpp_enum
from . import engine
from .build_action_definitions import read_rows as read_definition_rows
from .enum_pins import load_pins, resolve_pinned_enum, spell_key


LUA_HEADER = """\
-----------------------------------
-- Actions
-- GENERATED from sql/actions.sql; names pinned in data/enums/action.yaml. Do not edit.
-----------------------------------

bahamut = bahamut or {}

---@enum bahamut.action
bahamut.action =
{
"""


@dataclass(frozen=True)
class ActionRow:
    id: int
    name: str


def read_rows(path: pathlib.Path) -> list[ActionRow]:
    return [
        ActionRow(id=int(row["id"]), name=row["name"][1:-1].replace("''", "'"))
        for records in read_definition_rows(
            path if path.is_dir() else path.parent
        ).values()
        for row in records
    ]


def enum_members(
    sql_path: pathlib.Path, pins_path: pathlib.Path
) -> list[tuple[str, int]]:
    """Resolve only rows selected by the enum's explicit source-ID pins."""

    rows = read_rows(sql_path)
    pins = load_pins(pins_path)
    pinned_source_ids = {
        pin.source_id if pin.source_id is not None else str(pin.value)
        for pin in pins.values()
    }
    pinned_rows = [row for row in rows if str(row.id) in pinned_source_ids]
    return resolve_pinned_enum(
        pinned_rows,
        pins,
        source_id=lambda row: row.id,
        derive_name=lambda row: spell_key(row.name),
        derive_value=lambda row: row.id,
    )


def emit_lua(members: list[tuple[str, int]], extra_tables: str) -> str:
    width = max(len(name) for name, _value in members) + 1
    out = [LUA_HEADER]
    for name, value in members:
        out.append(f"    {name:<{width}}= {value},\n")
    out.append("}\n")
    out.append(extra_tables)
    return "".join(out)


def emit_cpp(members: list[tuple[str, int]]) -> str:
    return cpp_enum.emit_header(
        source_comment="sql/actions.sql; names pinned in data/enums/action.yaml.",
        class_name="Action",
        members=members,
    )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Build action Lua and build-only C++ identities"
    )
    parser.add_argument("--root", default=".", help="repo root")
    parser.add_argument("--build-dir", default=None)
    parser.add_argument("--cpp-only", action="store_true")
    parser.add_argument(
        "--check",
        action="store_true",
        help="verify the committed Lua matches sql/actions.sql; do not write",
    )
    args = parser.parse_args(argv)

    root = pathlib.Path(args.root).resolve()
    sql_path = root / "sql"
    pins_path = root / "data" / "enums" / "action.yaml"
    out_path = root / "scripts" / "enum" / "action.lua"
    members = enum_members(sql_path, pins_path)
    if args.cpp_only:
        if not args.build_dir:
            parser.error("--cpp-only requires --build-dir")
        return cpp_enum.write_or_check(
            root=root,
            build_dir=pathlib.Path(args.build_dir),
            family="action",
            header="action.h",
            content=emit_cpp(members),
            inputs=(
                pathlib.Path(__file__),
                pathlib.Path(cpp_enum.__file__),
                root / "tools" / "codegen" / "common.py",
                root / "tools" / "codegen" / "build_action_definitions.py",
                root / "tools" / "codegen" / "enum_pins.py",
                root / "sql" / "actions.sql",
                pins_path,
            ),
            check=args.check,
            regen_hint="python -m tools.codegen.build_action_table --cpp-only",
        )
    try:
        want = emit_lua(members, engine.render_extra_tables(root, pins_path))
    except engine.CodegenError as exc:
        print(f"codegen failed: {exc}", file=sys.stderr)
        return 1

    return common.write_or_check(
        {out_path: want},
        args.check,
        root,
        "python -m tools.codegen.build_action_table",
    )


if __name__ == "__main__":
    sys.exit(main())
