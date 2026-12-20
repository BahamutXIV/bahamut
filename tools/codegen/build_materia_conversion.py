#!/usr/bin/env python3
"""Emit the materia conversion catalog C++ header from data/materia_conversion.yaml.

Run from repo root:

    python -m tools.codegen.build_materia_conversion
    python -m tools.codegen.build_materia_conversion --build-dir build --cpp-only
"""

from __future__ import annotations

import argparse
import pathlib
import sys

import yaml

from . import cpp_enum

TIERS = 4


class MateriaConversionError(ValueError):
    """Raised when data/materia_conversion.yaml is malformed."""


def _int(value: object, what: str) -> int:
    if type(value) is not int:
        raise MateriaConversionError(f"{what}: expected an integer, got {value!r}")
    return value


def load_rows(path: pathlib.Path) -> list[tuple[int, int, list[int], int]]:
    data = yaml.safe_load(path.read_text(encoding="utf-8"))
    if not isinstance(data, dict) or not isinstance(data.get("host_flags"), dict):
        raise MateriaConversionError(
            "materia_conversion.yaml: host_flags map is required"
        )
    bits = {}
    for name, position in data["host_flags"].items():
        bits[name] = 1 << (_int(position, f"host_flags.{name}") - 1)
    if len(set(bits.values())) != len(bits):
        raise MateriaConversionError(
            "materia_conversion.yaml: duplicate host flag position"
        )
    rows = []
    seen = set()
    for entry in data.get("rows") or []:
        row = _int(entry.get("row"), "row")
        if row in seen:
            raise MateriaConversionError(f"row {row}: duplicate")
        seen.add(row)
        tiers = entry.get("tier_items")
        if not isinstance(tiers, list) or len(tiers) != TIERS:
            raise MateriaConversionError(f"row {row}: tier_items needs {TIERS} ids")
        tiers = [_int(t, f"row {row} tier_items") for t in tiers]
        flags = 0
        for host in entry.get("hosts") or []:
            if host not in bits:
                raise MateriaConversionError(f"row {row}: unknown host flag {host!r}")
            flags |= bits[host]
        rows.append(
            (
                row,
                _int(entry.get("item_materia_row"), f"row {row} item_materia_row"),
                tiers,
                flags,
            )
        )
    return rows


def emit_cpp(rows: list[tuple[int, int, list[int], int]]) -> str:
    lines = [
        "#pragma once\n\n",
        "// GENERATED from data/materia_conversion.yaml. Do not edit.\n",
        "#include <array>\n#include <cstdint>\n\n",
        "namespace bahamut::map\n{\n\n",
        "struct MateriaConversionCatalogRow\n{\n",
        "    std::uint16_t                rowId;\n",
        "    std::uint16_t                itemMateriaRowId;\n",
        "    std::array<std::uint32_t, 4> tierItemIds;\n",
        "    std::uint64_t                hostFlags;\n};\n\n",
        f"inline constexpr std::array<MateriaConversionCatalogRow, {len(rows)}> kMateriaConversionCatalog = {{ {{\n",
    ]
    for row, materia_row, tiers, flags in rows:
        ids = ", ".join(f"{t}U" for t in tiers)
        lines.append(
            f"    {{ {row}U, {materia_row}U, {{ {ids} }}, 0x{flags:010x}ULL }},\n"
        )
    lines.append("} };\n\n} // namespace bahamut::map\n")
    return "".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Build the materia conversion catalog header"
    )
    parser.add_argument("--root", default=".", help="repo root")
    parser.add_argument("--build-dir", default=None)
    parser.add_argument("--cpp-only", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args(argv)

    root = pathlib.Path(args.root).resolve()
    source = root / "data" / "materia_conversion.yaml"
    if args.cpp_only and not args.build_dir:
        parser.error("--cpp-only requires --build-dir")
    try:
        content = emit_cpp(load_rows(source))
    except MateriaConversionError as exc:
        print(f"materia_conversion validation failed: {exc}", file=sys.stderr)
        return 1
    if not args.cpp_only:
        return 0
    return cpp_enum.write_or_check(
        root=root,
        build_dir=pathlib.Path(args.build_dir),
        family="materia_conversion",
        header="materia_conversion.h",
        content=content,
        inputs=(pathlib.Path(__file__), pathlib.Path(cpp_enum.__file__), source),
        check=args.check,
        regen_hint="python -m tools.codegen.build_materia_conversion --cpp-only",
    )


if __name__ == "__main__":
    sys.exit(main())
