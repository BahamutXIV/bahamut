#!/usr/bin/env python3
"""Emit the crafting facility provider C++ header from data/crafting_facility.yaml.

Run from repo root:

    python -m tools.codegen.build_crafting_facility
    python -m tools.codegen.build_crafting_facility --build-dir build --cpp-only
"""

from __future__ import annotations

import argparse
import pathlib
import sys

import yaml

from . import cpp_enum
from .build_bnpc_class_table import read_actorclass_ids
from .enum_pins import EnumPinError, load_pins

PRICE_TIERS = 3


class CraftingFacilityError(ValueError):
    """Raised when data/crafting_facility.yaml is malformed."""


def load_facility(
    source: pathlib.Path, class_names: pathlib.Path, actor_class_sql: pathlib.Path
) -> tuple[list[tuple[int, int]], list[int]]:
    data = yaml.safe_load(source.read_text(encoding="utf-8"))
    if not isinstance(data, dict):
        raise CraftingFacilityError("crafting_facility.yaml: expected a mapping")
    prices = data.get("tier_prices")
    if (
        not isinstance(prices, list)
        or len(prices) != PRICE_TIERS
        or any(type(p) is not int for p in prices)
    ):
        raise CraftingFacilityError(f"tier_prices: expected {PRICE_TIERS} integers")
    pins = load_pins(class_names)
    known_actors = read_actorclass_ids(actor_class_sql)
    providers: list[tuple[int, int]] = []
    seen: set[int] = set()
    for entry in data.get("providers") or []:
        actor = entry.get("actor_class")
        if type(actor) is not int or actor not in known_actors:
            raise CraftingFacilityError(
                f"provider {actor!r}: not in sql/actor_class.sql"
            )
        if actor in seen:
            raise CraftingFacilityError(f"provider {actor}: duplicate")
        seen.add(actor)
        key = entry.get("class")
        if key == "any":
            supported = 0
        elif key in pins:
            supported = pins[key].value
        else:
            raise CraftingFacilityError(f"provider {actor}: unknown class {key!r}")
        providers.append((actor, supported))
    return providers, prices


def emit_cpp(providers: list[tuple[int, int]], prices: list[int]) -> str:
    lines = [
        "#pragma once\n\n",
        "// GENERATED from data/crafting_facility.yaml. Do not edit.\n",
        "#include <array>\n#include <cstdint>\n\n",
        "namespace bahamut::map::crafting\n{\n\n",
        "struct CraftingFacilityProvider\n{\n",
        "    std::uint32_t actorClassId;\n    int           supportedClass;\n};\n\n",
        f"inline constexpr std::array<CraftingFacilityProvider, {len(providers)}> kCraftingFacilityProviders = {{ {{\n",
    ]
    lines += [f"    {{ {actor}U, {supported} }},\n" for actor, supported in providers]
    lines.append("} };\n\n")
    lines.append(
        f"inline constexpr std::array<int, {len(prices)}> kCraftingFacilityTierPrices = "
        f"{{ {', '.join(map(str, prices))} }};\n\n"
    )
    lines.append("} // namespace bahamut::map::crafting\n")
    return "".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build the crafting facility header")
    parser.add_argument("--root", default=".", help="repo root")
    parser.add_argument("--build-dir", default=None)
    parser.add_argument("--cpp-only", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args(argv)

    root = pathlib.Path(args.root).resolve()
    source = root / "data" / "crafting_facility.yaml"
    class_names = root / "data" / "enums" / "class_name.yaml"
    actor_sql = root / "sql" / "actor_class.sql"
    if args.cpp_only and not args.build_dir:
        parser.error("--cpp-only requires --build-dir")
    try:
        content = emit_cpp(*load_facility(source, class_names, actor_sql))
    except (CraftingFacilityError, EnumPinError) as exc:
        print(f"crafting_facility validation failed: {exc}", file=sys.stderr)
        return 1
    if not args.cpp_only:
        return 0
    codegen = root / "tools" / "codegen"
    return cpp_enum.write_or_check(
        root=root,
        build_dir=pathlib.Path(args.build_dir),
        family="crafting_facility",
        header="crafting_facility.h",
        content=content,
        inputs=(
            pathlib.Path(__file__),
            pathlib.Path(cpp_enum.__file__),
            codegen / "build_bnpc_class_table.py",
            codegen / "enum_pins.py",
            source,
            class_names,
            actor_sql,
        ),
        check=args.check,
        regen_hint="python -m tools.codegen.build_crafting_facility --cpp-only",
    )


if __name__ == "__main__":
    sys.exit(main())
