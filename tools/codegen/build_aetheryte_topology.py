#!/usr/bin/env python3
"""Emit the aetheryte link Lua and C++ region table from data/aetheryte_topology.yaml.

Run from repo root:

    python -m tools.codegen.build_aetheryte_topology
    python -m tools.codegen.build_aetheryte_topology --build-dir build --cpp-only
"""

from __future__ import annotations

import argparse
import pathlib
import sys
from dataclasses import dataclass

from . import common, cpp_enum

SLOTS = 5
SOURCE = "data/aetheryte_topology.yaml"


class AetheryteTopologyError(ValueError):
    """Raised when data/aetheryte_topology.yaml is malformed."""


@dataclass(frozen=True)
class Region:
    id: int
    first: int
    last: int
    zones: tuple[int, ...]
    city: int | None
    parents: tuple[tuple[int, tuple[int, ...]], ...]


def _is_int(value: object) -> bool:
    return type(value) is int and value > 0


def _parse_region(entry: object) -> Region:
    if not isinstance(entry, dict):
        raise AetheryteTopologyError("region: expected a mapping")
    extra = set(entry) - {"id", "aetherytes", "zones", "city", "parents"}
    if extra:
        raise AetheryteTopologyError(f"region: unknown keys {sorted(extra)}")
    rid = entry.get("id")
    if not _is_int(rid):
        raise AetheryteTopologyError(f"region id {rid!r}: expected a positive int")
    span = entry.get("aetherytes")
    if not isinstance(span, dict):
        raise AetheryteTopologyError(f"region {rid}: aetherytes needs first and last")
    first, last = span.get("first"), span.get("last")
    if not _is_int(first) or not _is_int(last) or first > last:
        raise AetheryteTopologyError(f"region {rid}: bad aetheryte range")
    zones = entry.get("zones")
    if not isinstance(zones, list) or not all(_is_int(z) for z in zones):
        raise AetheryteTopologyError(f"region {rid}: zones must be a list of ints")
    city = entry.get("city")
    if city is not None and (not _is_int(city) or not first <= city <= last):
        raise AetheryteTopologyError(f"region {rid}: city outside its range")
    raw_parents = entry.get("parents")
    if not isinstance(raw_parents, dict):
        raise AetheryteTopologyError(f"region {rid}: parents must be a mapping")
    parents: list[tuple[int, tuple[int, ...]]] = []
    for parent, children in raw_parents.items():
        if not _is_int(parent) or not first <= parent <= last:
            raise AetheryteTopologyError(
                f"region {rid}: parent {parent!r} out of range"
            )
        if (
            not isinstance(children, list)
            or not children
            or len(children) > SLOTS
            or not all(_is_int(c) and first <= c <= last for c in children)
        ):
            raise AetheryteTopologyError(
                f"parent {parent}: expected 1..{SLOTS} children inside region {rid}"
            )
        parents.append((parent, tuple(children)))
    return Region(rid, first, last, tuple(zones), city, tuple(parents))


def parse_topology(data: object) -> list[Region]:
    """Validate the loaded YAML and return the regions sorted by id."""
    if not isinstance(data, dict) or not isinstance(data.get("regions"), list):
        raise AetheryteTopologyError("expected a mapping with a regions list")
    regions = sorted((_parse_region(e) for e in data["regions"]), key=lambda r: r.id)
    ids = [r.id for r in regions]
    if len(set(ids)) != len(ids):
        raise AetheryteTopologyError("region ids: duplicate")
    by_range = sorted(regions, key=lambda r: r.first)
    for left, right in zip(by_range, by_range[1:]):
        if left.last >= right.first:
            raise AetheryteTopologyError(
                f"regions {left.id} and {right.id}: aetheryte ranges overlap"
            )
    zone_owner: dict[int, int] = {}
    child_owner: dict[int, int] = {}
    for region in regions:
        for zone in region.zones:
            if zone in zone_owner:
                raise AetheryteTopologyError(f"zone {zone}: in more than one region")
            zone_owner[zone] = region.id
        for parent, children in region.parents:
            for child in children:
                if child in child_owner:
                    raise AetheryteTopologyError(f"child {child}: under two parents")
                child_owner[child] = parent
    parents = {parent for region in regions for parent, _ in region.parents}
    both = sorted(parents & set(child_owner))
    if both:
        raise AetheryteTopologyError(f"aetherytes {both}: both parent and child")
    return regions


def load_topology(source: pathlib.Path) -> list[Region]:
    return parse_topology(common.load_yaml(source))


def emit_lua(regions: list[Region]) -> str:
    parents = sorted(p for r in regions for p in r.parents)
    children = sorted((c, p) for p, kids in parents for c in kids)
    lines = [
        "-----------------------------------\n",
        "-- Aetheryte Link Catalog\n",
        f"-- GENERATED from {SOURCE}. Do not edit.\n",
        "-----------------------------------\n\n",
        "bahamut = bahamut or {}\n",
        "bahamut.aetheryte = bahamut.aetheryte or {}\n\n",
        "bahamut.aetheryte.parentLinks =\n{\n",
    ]
    for parent, kids in parents:
        slots = [*kids, *([0] * (SLOTS - len(kids)))]
        lines.append(f"    [{parent}] = {{ {', '.join(map(str, slots))} }},\n")
    lines.append("}\n\nbahamut.aetheryte.childLinks =\n{\n")
    lines += [f"    [{child}] = {parent},\n" for child, parent in children]
    lines.append("}\n")
    return "".join(lines)


def emit_cpp(regions: list[Region]) -> str:
    pairs = [(p, c) for r in regions for p, kids in r.parents for c in kids]
    cities = [r.city for r in regions if r.city is not None]
    zones = [(r.id, z) for r in regions for z in r.zones]
    lines = [
        "#pragma once\n\n",
        f"// GENERATED from {SOURCE}. Do not edit.\n",
        "#include <array>\n#include <cstdint>\n#include <utility>\n\n",
        "namespace bahamut::map\n{\n\n",
        "struct AetheryteRegionRange\n{\n",
        "    std::uint8_t  region;\n    std::uint32_t first;\n    std::uint32_t last;\n};\n\n",
        "struct AetheryteRegionZone\n{\n",
        "    std::uint8_t  region;\n    std::uint32_t zone;\n};\n\n",
        f"inline constexpr std::array<AetheryteRegionRange, {len(regions)}> kAetheryteRegionRanges = {{ {{\n",
    ]
    lines += [f"    {{ {r.id}U, {r.first}U, {r.last}U }},\n" for r in regions]
    lines.append("} };\n\n")
    lines.append(
        f"inline constexpr std::array<AetheryteRegionZone, {len(zones)}> kAetheryteRegionZones = {{ {{\n"
    )
    lines += [f"    {{ {region}U, {zone}U }},\n" for region, zone in zones]
    lines.append("} };\n\n")
    lines.append(
        f"inline constexpr std::array<std::pair<std::uint32_t, std::uint32_t>, {len(pairs)}> kAetheryteGatePairs = {{ {{\n"
    )
    lines += [f"    {{ {parent}U, {child}U }},\n" for parent, child in pairs]
    lines.append("} };\n\n")
    lines.append(
        f"inline constexpr std::array<std::uint32_t, {len(cities)}> kAetheryteCities = {{ {{\n"
    )
    lines += [f"    {city}U,\n" for city in cities]
    lines.append("} };\n\n")
    lines.append("} // namespace bahamut::map\n")
    return "".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build the aetheryte topology outputs")
    parser.add_argument("--root", default=".", help="repo root")
    parser.add_argument("--build-dir", default=None)
    parser.add_argument("--cpp-only", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args(argv)

    root = pathlib.Path(args.root).resolve()
    source = root / "data" / "aetheryte_topology.yaml"
    if args.cpp_only and not args.build_dir:
        parser.error("--cpp-only requires --build-dir")
    try:
        regions = load_topology(source)
    except AetheryteTopologyError as exc:
        print(f"aetheryte_topology validation failed: {exc}", file=sys.stderr)
        return 1
    if not args.cpp_only:
        return common.write_or_check(
            {root / "scripts" / "data" / "aetheryte.lua": emit_lua(regions)},
            args.check,
            root,
            "python -m tools.codegen.build_aetheryte_topology",
        )
    return cpp_enum.write_or_check(
        root=root,
        build_dir=pathlib.Path(args.build_dir),
        family="aetheryte_topology",
        header="aetheryte_topology.h",
        content=emit_cpp(regions),
        inputs=(
            pathlib.Path(__file__),
            pathlib.Path(cpp_enum.__file__),
            pathlib.Path(common.__file__),
            source,
        ),
        check=args.check,
        regen_hint="python -m tools.codegen.build_aetheryte_topology --cpp-only",
    )


if __name__ == "__main__":
    sys.exit(main())
