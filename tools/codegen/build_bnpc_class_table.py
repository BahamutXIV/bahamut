#!/usr/bin/env python3
"""Emit battle-NPC class names and membership from bnpc_class.yaml.

Several source mob profiles share one actor class. The pin manifest owns
the stable Lua/C++ names, and actor_class.sql verifies every pinned ID still exists.

Run from repo root:

    python -m tools.codegen.build_bnpc_class_table
    python -m tools.codegen.build_bnpc_class_table --check
"""

from __future__ import annotations

import argparse
import hashlib
import pathlib
import re
import sys

from . import common
from .enum_pins import EnumPinError, load_pins


LUA_HEADER = """\
-----------------------------------
-- Battle Npc Classes
-- GENERATED from data/enums/bnpc_class.yaml; names pinned in data/enums/bnpc_class.yaml. Do not edit.
-- sql/actor_class.sql validates ID existence only.
-----------------------------------

bahamut = bahamut or {}

---@enum bahamut.bnpcClass
bahamut.bnpcClass =
{
"""

_ACTORCLASS_ROW_RE = re.compile(
    r"^INSERT INTO actor_class VALUES \((?P<actor_class_id>\d+),"
)


def read_actorclass_ids(path: pathlib.Path) -> set[int]:
    """Return every actor class id present in actor_class.sql."""

    ids: set[int] = set()
    for line in path.read_text(encoding="utf-8").splitlines():
        match = _ACTORCLASS_ROW_RE.match(line.strip())
        if match is not None:
            ids.add(int(match.group("actor_class_id")))
    if not ids:
        raise ValueError(f"{path.name}: no actor_class rows found")
    return ids


def enum_members(
    actorclass_sql_path: pathlib.Path,
    pins_path: pathlib.Path,
) -> list[tuple[str, int]]:
    """Return pinned names after checking their actor-class IDs."""

    actorclass_ids = read_actorclass_ids(actorclass_sql_path)
    pins = load_pins(pins_path)
    result: list[tuple[str, int]] = []
    seen_values: set[int] = set()
    seen_cpp_names: set[str] = set()
    for name, pin in pins.items():
        if not re.fullmatch(r"[A-Z][A-Z0-9_]*", name):
            raise EnumPinError(f"invalid battle-NPC class pin {name!r}")
        if pin.value not in actorclass_ids:
            raise EnumPinError(
                f"battle-NPC class pin {name} has missing ID {pin.value}"
            )
        if pin.value in seen_values:
            raise EnumPinError(f"actor class ID {pin.value} is pinned more than once")
        cpp_name = _cpp_name(name)
        if cpp_name in seen_cpp_names:
            raise EnumPinError(f"duplicate C++ battle-NPC class name {cpp_name}")
        seen_cpp_names.add(cpp_name)
        seen_values.add(pin.value)
        result.append((name, pin.value))
    return sorted(result, key=lambda entry: entry[1])


def emit_lua(members: list[tuple[str, int]]) -> str:
    width = max(len(name) for name, _value in members) + 1
    out = [LUA_HEADER]
    for name, value in members:
        out.append(f"    {name:<{width}}= {value},\n")
    out.append("}\n")
    return "".join(out)


def _cpp_name(name: str) -> str:
    return "kBnpcClass" + "".join(part.title() for part in name.split("_"))


def emit_cpp(members: list[tuple[str, int]]) -> str:
    lines = [
        "#pragma once\n\n",
        "// Generated from data/enums/bnpc_class.yaml; SQL validates ID existence.\n",
        "#include <cstdint>\n\n",
        "namespace bahamut::data\n{\n\n",
    ]
    for name, value in members:
        lines.append(f"inline constexpr std::uint32_t {_cpp_name(name)} = {value}U;\n")
    lines.append("\n} // namespace bahamut::data\n")
    return "".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Build BNPC class Lua and build-only C++ enums"
    )
    parser.add_argument("--root", default=".", help="repo root")
    parser.add_argument("--build-dir", default=None)
    parser.add_argument("--cpp-only", action="store_true")
    parser.add_argument(
        "--check",
        action="store_true",
        help="verify the committed Lua matches pinned actor-class IDs; do not write",
    )
    args = parser.parse_args(argv)

    root = pathlib.Path(args.root).resolve()
    actorclass_sql_path = root / "sql" / "actor_class.sql"
    pins_path = root / "data" / "enums" / "bnpc_class.yaml"
    out_path = root / "scripts" / "enum" / "bnpc_class.lua"
    members = enum_members(actorclass_sql_path, pins_path)
    if args.cpp_only:
        if not args.build_dir:
            parser.error("--cpp-only requires --build-dir")
        generated = pathlib.Path(args.build_dir).resolve() / "generated"
        header = generated / "data" / "enums" / "bnpc_class.h"
        stamp = generated / ".bnpc_class_codegen.stamp"
        want = emit_cpp(members).encode("utf-8")
        if args.check:
            return 0 if header.exists() and header.read_bytes() == want else 1
        fingerprint = hashlib.sha256()
        for path in (
            pathlib.Path(__file__),
            pathlib.Path(__file__).with_name("enum_pins.py"),
            actorclass_sql_path,
            pins_path,
        ):
            fingerprint.update(path.read_bytes())
            fingerprint.update(b"\0")
        header.parent.mkdir(parents=True, exist_ok=True)
        if not header.exists() or header.read_bytes() != want:
            header.write_bytes(want)
        receipt = fingerprint.hexdigest() + "\n"
        if not stamp.exists() or stamp.read_text(encoding="utf-8") != receipt:
            stamp.write_text(receipt, encoding="utf-8", newline="\n")
        return 0
    want = emit_lua(members)

    return common.write_or_check(
        {out_path: want},
        args.check,
        root,
        "python -m tools.codegen.build_bnpc_class_table",
    )


if __name__ == "__main__":
    sys.exit(main())
