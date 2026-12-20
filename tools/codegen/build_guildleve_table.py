#!/usr/bin/env python3
"""Emit pinned Guildleve identities from the general and local SQL catalogs.

The local catalog's class-1 rows are inert. Every other row needs one
definition, listed by enum symbol in scripts/guildleves/local.lua.
Catalog and enum membership do not register content.
"""

from __future__ import annotations

import argparse
import pathlib
import re
import sys

from . import common
from .enum_pins import EnumPinError, load_pins


LUA_HEADER = """\
-----------------------------------
-- Guildleves
-- GENERATED from sql/guildleve.sql and sql/passive_guildleve_craft.sql; names pinned in data/enums/guildleve.yaml. Do not edit.
-----------------------------------

bahamut = bahamut or {}

---@enum bahamut.guildleve
bahamut.guildleve =
{
"""

_ROW_RE = re.compile(r"^INSERT INTO guildleve VALUES \((?P<id>\d+),")
_LOCAL_TABLE = "scripts/guildleves/local.lua"
_LONG_OPEN_RE = re.compile(r"\[(=*)\[")
_PIN_REF_RE = re.compile(r"bahamut\.guildleve\.([A-Z][A-Z0-9_]*)")
_TABLE_RE = re.compile(r"\blocal\s+definitions\s*=\s*\{([^{}]*)\}")


def strip_lua_noise(text: str) -> str:
    """Blank out Lua comments and string contents, keeping code and newlines."""
    out: list[str] = []
    i = 0
    n = len(text)
    while i < n:
        ch = text[i]
        if text.startswith("--", i):
            long = _LONG_OPEN_RE.match(text, i + 2)
            if long is not None:
                close = "]" + long.group(1) + "]"
                end = text.find(close, long.end())
                i = n if end < 0 else end + len(close)
            else:
                end = text.find(chr(10), i)
                i = n if end < 0 else end
        elif ch in "\"'":
            i += 1
            while i < n and text[i] != ch and text[i] != chr(10):
                i += 2 if text[i] == "\\" else 1
            i += 1
            out.append('""')
        elif ch == "[" and _LONG_OPEN_RE.match(text, i):
            long = _LONG_OPEN_RE.match(text, i)
            close = "]" + long.group(1) + "]"
            end = text.find(close, long.end())
            i = n if end < 0 else end + len(close)
            out.append('""')
        else:
            out.append(ch)
            i += 1
    return "".join(out)


def read_ids(path: pathlib.Path) -> set[int]:
    ids: set[int] = set()
    for line in path.read_text(encoding="utf-8").splitlines():
        match = _ROW_RE.match(line.strip())
        if match is None:
            continue
        guildleve_id = int(match.group("id"))
        if guildleve_id in ids:
            raise ValueError(f"{path.name}: duplicate id {guildleve_id}")
        ids.add(guildleve_id)
    if not ids:
        raise ValueError(f"{path.name}: no guildleve rows found")
    return ids


def read_local_catalog(sql_path: pathlib.Path) -> tuple[set[int], set[int]]:
    """Read the local source rows and return published and inert identities."""
    sql = sql_path.read_text(encoding="utf-8")
    ddl = re.search(
        r"CREATE TABLE IF NOT EXISTS `passive_guildleve_craft` \((.*?)\) ENGINE=",
        sql,
        re.DOTALL,
    )
    if ddl is None:
        raise ValueError(f"{sql_path.name}: missing passive_guildleve_craft DDL")
    columns = re.findall(r"^\s*`([^`]+)`", ddl.group(1), re.MULTILINE)
    id_column = columns.index("id")
    class_column = columns.index("recommended_class")
    published: set[int] = set()
    inert: set[int] = set()
    for values in re.findall(
        r"^INSERT INTO passive_guildleve_craft VALUES \(([^)]+)\);$", sql, re.MULTILINE
    ):
        row = [int(value) for value in values.split(",")]
        if len(row) != len(columns) or any(
            not 0 <= value <= 0xFFFFFFFF for value in row
        ):
            raise ValueError("local source row has missing or invalid variant fields")
        identity = row[id_column]
        if identity == 0 or identity in published or identity in inert:
            raise ValueError(f"duplicate local identity {identity}")
        (inert if row[class_column] == 1 else published).add(identity)
    if not published:
        raise ValueError(f"{sql_path.name}: no published local rows found")
    return published, inert


def scan_local_definitions(
    scripts_root: pathlib.Path, symbols: dict[str, int]
) -> list[int]:
    """List the identities registered by the local definition table.

    Every entry must be a `bahamut.guildleve.<SYMBOL>` pin from `symbols`.
    """
    path = scripts_root / "guildleves" / "local.lua"
    code = strip_lua_noise(path.read_text(encoding="utf-8"))
    table = _TABLE_RE.search(code)
    if table is None or "Guildleve:new(" not in code:
        raise ValueError(f"{_LOCAL_TABLE}: missing definition table or Guildleve:new")
    ids: list[int] = []
    for entry in (part.strip() for part in table.group(1).split(",")):
        if not entry:
            continue
        ref = _PIN_REF_RE.fullmatch(entry)
        if ref is None:
            raise ValueError(
                f"{_LOCAL_TABLE}: entry is not a Guildleve symbol: {entry}"
            )
        if ref.group(1) not in symbols:
            raise ValueError(f"{_LOCAL_TABLE}: unknown Guildleve symbol {ref.group(1)}")
        identity = symbols[ref.group(1)]
        if identity in ids:
            raise ValueError(f"duplicate local definition for id {identity}")
        ids.append(identity)
    return ids


def enum_members(
    sql_path: pathlib.Path,
    pins_path: pathlib.Path,
    local_sql_path: pathlib.Path | None = None,
    scripts_root: pathlib.Path | None = None,
) -> list[tuple[str, int]]:
    ids = read_ids(sql_path)
    published: set[int] = set()
    inert: set[int] = set()
    if (
        local_sql_path is None
        and (sql_path.parent / "passive_guildleve_craft.sql").exists()
    ):
        local_sql_path = sql_path.parent / "passive_guildleve_craft.sql"
        scripts_root = sql_path.parent.parent / "scripts"
    pins = load_pins(pins_path)
    if local_sql_path is not None:
        if scripts_root is None:
            raise ValueError("local catalog requires its scripts root")
        published, inert = read_local_catalog(local_sql_path)
        if ids & (published | inert):
            raise ValueError(
                "duplicate Guildleve identity across general and local catalogs"
            )
        ids |= published
        if not published.issubset({pin.value for pin in pins.values()}):
            raise EnumPinError(
                "local catalog requires a pin for every published commission"
            )
        symbols = {name: pin.value for name, pin in pins.items()}
        defined = scan_local_definitions(scripts_root, symbols)
        if inert & set(defined):
            raise ValueError("inert local Guildleve cannot have a definition")
        if set(defined) != published:
            raise ValueError("local definitions differ from the published commissions")
    members: list[tuple[str, int]] = []
    for name, pin in pins.items():
        if pin.value not in ids:
            raise EnumPinError(
                f"{pins_path.name}: {name} pins missing or inert guildleve id {pin.value}"
            )
        members.append((name, pin.value))
    if not members:
        raise EnumPinError(f"{pins_path.name}: no supported guildleve ids")
    return sorted(members, key=lambda member: member[1])


def emit_lua(members: list[tuple[str, int]]) -> str:
    width = max(len(name) for name, _value in members) + 1
    out = [LUA_HEADER]
    for name, value in members:
        out.append(f"    {name:<{width}}= {value},\n")
    out.append("}\n")
    return "".join(out)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build the Lua Guildleve enum")
    parser.add_argument("--root", default=".", help="repo root")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args(argv)

    root = pathlib.Path(args.root).resolve()
    sql_path = root / "sql" / "guildleve.sql"
    pins_path = root / "data" / "enums" / "guildleve.yaml"
    out_path = root / "scripts" / "enum" / "guildleve.lua"
    try:
        want = emit_lua(
            enum_members(
                sql_path,
                pins_path,
                root / "sql" / "passive_guildleve_craft.sql",
                root / "scripts",
            )
        )
    except (EnumPinError, ValueError, OSError, KeyError, TypeError) as exc:
        print(f"Guildleve enum validation failed: {exc}", file=sys.stderr)
        return 1

    return common.write_or_check(
        {out_path: want},
        args.check,
        root,
        "python -m tools.codegen.build_guildleve_table",
    )


if __name__ == "__main__":
    sys.exit(main())
