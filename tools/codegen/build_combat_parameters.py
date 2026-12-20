#!/usr/bin/env python3
"""Build the C++ combat parameters header from authored YAML data."""

from __future__ import annotations

import argparse
import hashlib
import math
import pathlib
import sys
from typing import Any

import yaml


_UINT16_MAX = 0xFFFF
_UINT32_MAX = 0xFFFFFFFF


def _mapping(value: Any, path: str) -> dict[str, Any]:
    if not isinstance(value, dict):
        raise ValueError(f"{path}: expected a mapping")
    return value


def _keys(value: dict[str, Any], expected: set[str], path: str) -> None:
    actual = set(value)
    unknown = sorted(actual - expected)
    missing = sorted(expected - actual)
    if unknown:
        raise ValueError(f"{path}: unsupported fields: {', '.join(unknown)}")
    if missing:
        raise ValueError(f"{path}: missing fields: {', '.join(missing)}")


def _integer(
    value: Any, path: str, minimum: int = 0, maximum: int = _UINT32_MAX
) -> int:
    if isinstance(value, bool) or not isinstance(value, int):
        raise ValueError(f"{path}: expected an integer")
    if value < minimum or value > maximum:
        raise ValueError(f"{path}: expected {minimum}..{maximum}")
    return value


def _number(value: Any, path: str, minimum: float = 0.0) -> float:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise ValueError(f"{path}: expected a number")
    result = float(value)
    if not math.isfinite(result) or result < minimum:
        raise ValueError(f"{path}: expected a finite number >= {minimum}")
    return result


def _validate_document(document: Any, path: pathlib.Path) -> dict[str, Any]:
    root = _mapping(document, str(path))
    _keys(
        root,
        {"schemaVersion", "description", "source", "autoAttack", "spellMp"},
        str(path),
    )
    if root["schemaVersion"] != 1:
        raise ValueError(f"{path}: expected schemaVersion 1")
    if not isinstance(root["description"], str) or not root["description"]:
        raise ValueError(f"{path}: description must be a non-empty string")
    source = _mapping(root["source"], f"{path}: source")
    _keys(source, {"authority"}, f"{path}: source")
    if source["authority"] != "owner-selected Bahamut calibration":
        raise ValueError(
            f"{path}: source.authority must name owner-selected Bahamut calibration"
        )

    auto_attack = _mapping(root["autoAttack"], f"{path}: autoAttack")
    _keys(auto_attack, {"heightLimit", "reach"}, f"{path}: autoAttack")
    _number(auto_attack["heightLimit"], f"{path}: autoAttack.heightLimit")

    reach = _mapping(auto_attack["reach"], f"{path}: autoAttack.reach")
    _keys(reach, {"default", "farshot", "categories"}, f"{path}: autoAttack.reach")
    _number(reach["default"], f"{path}: autoAttack.reach.default")
    _number(reach["farshot"], f"{path}: autoAttack.reach.farshot")
    categories = reach["categories"]
    if not isinstance(categories, list) or not categories:
        raise ValueError(
            f"{path}: autoAttack.reach.categories must be a non-empty list"
        )
    names: set[str] = set()
    intervals: list[tuple[int, int, str]] = []
    for index, raw_category in enumerate(categories):
        category_path = f"{path}: autoAttack.reach.categories[{index}]"
        category = _mapping(raw_category, category_path)
        _keys(
            category,
            {"name", "rangeStart", "rangeWidth", "reach", "ranged"},
            category_path,
        )
        name = category["name"]
        if not isinstance(name, str) or not name:
            raise ValueError(f"{category_path}.name: expected a non-empty string")
        if name in names:
            raise ValueError(f"{category_path}.name: duplicate category {name}")
        names.add(name)
        range_start = _integer(
            category["rangeStart"], f"{category_path}.rangeStart", 0, _UINT32_MAX
        )
        range_width = _integer(
            category["rangeWidth"], f"{category_path}.rangeWidth", 1, _UINT32_MAX
        )
        range_end = range_start + range_width
        if range_end > _UINT32_MAX + 1:
            raise ValueError(f"{category_path}: range exceeds uint32 item ids")
        _number(category["reach"], f"{category_path}.reach")
        if not isinstance(category["ranged"], bool):
            raise ValueError(f"{category_path}.ranged: expected a boolean")
        intervals.append((range_start, range_end, name))
    intervals_sorted = sorted(intervals)
    for index, (start, end, name) in enumerate(intervals_sorted):
        if index and start < intervals_sorted[index - 1][1]:
            previous = intervals_sorted[index - 1][2]
            raise ValueError(f"{path}: reach ranges {previous} and {name} overlap")

    normal = _mapping(root["spellMp"], f"{path}: spellMp")
    _keys(normal, {"bands"}, f"{path}: spellMp")
    bands = normal["bands"]
    if not isinstance(bands, list) or len(bands) != 5:
        raise ValueError(f"{path}: spellMp.bands must contain exactly 5 bands")
    expected_minimum = 0
    for index, raw_band in enumerate(bands):
        band_path = f"{path}: spellMp.bands[{index}]"
        band = _mapping(raw_band, band_path)
        _keys(
            band,
            {"maxLevel", "basePool", "levelSlope", "levelOffset"},
            band_path,
        )
        maximum = _integer(band["maxLevel"], f"{band_path}.maxLevel", 0, _UINT16_MAX)
        if maximum < expected_minimum:
            raise ValueError(f"{band_path}: bands must be contiguous and ordered")
        base_pool = _integer(band["basePool"], f"{band_path}.basePool")
        level_slope = _integer(band["levelSlope"], f"{band_path}.levelSlope")
        level_offset = _integer(band["levelOffset"], f"{band_path}.levelOffset")
        if level_offset > expected_minimum:
            raise ValueError(f"{band_path}.levelOffset: cannot exceed first level")
        if base_pool + level_slope * (maximum - level_offset) > _UINT32_MAX:
            raise ValueError(f"{band_path}: pool arithmetic exceeds uint32")
        expected_minimum = maximum + 1
    if expected_minimum != _UINT16_MAX + 1:
        raise ValueError(f"{path}: spellMp.bands must cover every uint16 level")

    return root


def load_catalog(path: pathlib.Path) -> dict[str, Any]:
    return _validate_document(yaml.safe_load(path.read_text(encoding="utf-8")), path)


def _cpp_double(value: float) -> str:
    return repr(float(value))


def render_header(document: dict[str, Any]) -> str:
    auto_attack = document["autoAttack"]
    reach = auto_attack["reach"]
    normal = document["spellMp"]
    categories = reach["categories"]
    bands = normal["bands"]

    lines = [
        "#pragma once\n",
        "// GENERATED from data/combat_parameters.yaml. Do not edit.\n",
        "// Source authority: owner-selected Bahamut calibration.\n\n",
        "#include <array>\n",
        "#include <cstdint>\n",
        "\n",
        "namespace bahamut::map::battle\n",
        "{\n\n",
        f"inline constexpr double kAutoAttackHeightLimit = {_cpp_double(float(auto_attack['heightLimit']))};\n",
        "\n",
        "struct AutoAttackReachCategory\n",
        "{\n",
        "    std::uint32_t rangeStart = 0U;\n",
        "    std::uint32_t rangeWidth = 0U;\n",
        "    double        reach = 0.0;\n",
        "    bool          ranged = false;\n",
        "};\n\n",
        f"inline constexpr double kAutoAttackDefaultReach = {_cpp_double(float(reach['default']))};\n",
        f"inline constexpr double kAutoAttackFarshotReach = {_cpp_double(float(reach['farshot']))};\n",
        f"inline constexpr std::array<AutoAttackReachCategory, {len(categories)}> kAutoAttackReachCategories = {{{{\n",
    ]
    for category in categories:
        lines.append(
            "    { "
            f"{int(category['rangeStart'])}U, {int(category['rangeWidth'])}U, "
            f"{_cpp_double(float(category['reach']))}, "
            f"{'true' if category['ranged'] else 'false'} "
            "},\n"
        )
    lines.extend(
        [
            "}};\n\n",
            "} // namespace bahamut::map::battle\n\n",
            "namespace bahamut::map\n",
            "{\n\n",
            "struct SpellMpBand\n",
            "{\n",
            "    std::uint16_t maxLevel = 0U;\n",
            "    std::uint32_t basePool = 0U;\n",
            "    std::uint32_t levelSlope = 0U;\n",
            "    std::uint32_t levelOffset = 0U;\n",
            "};\n\n",
            f"inline constexpr std::array<SpellMpBand, {len(bands)}> kSpellMpBands = {{{{\n",
        ]
    )
    for band in bands:
        lines.append(
            "    { "
            f"{int(band['maxLevel'])}U, {int(band['basePool'])}U, "
            f"{int(band['levelSlope'])}U, {int(band['levelOffset'])}U "
            "},\n"
        )
    lines.extend(
        [
            "}};\n\n",
            "} // namespace bahamut::map\n",
        ]
    )
    return "".join(lines)


def _fingerprint(root: pathlib.Path, source: pathlib.Path) -> str:
    digest = hashlib.sha256()
    for path in (pathlib.Path(__file__).resolve(), source):
        digest.update(str(path.relative_to(root)).encode("utf-8"))
        digest.update(b"\0")
        digest.update(path.read_bytes())
        digest.update(b"\0")
    return digest.hexdigest()


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Build the combat parameters C++ header"
    )
    parser.add_argument("--root", default=".")
    parser.add_argument("--build-dir", required=True)
    parser.add_argument("--cpp-only", action="store_true")
    parser.add_argument(
        "--check", action="store_true", help="verify generated output without writing"
    )
    args = parser.parse_args(argv)
    if not args.cpp_only:
        parser.error("--cpp-only is required")

    root = pathlib.Path(args.root).resolve()
    build_dir = pathlib.Path(args.build_dir).resolve()
    source = root / "data" / "combat_parameters.yaml"
    output = build_dir / "generated" / "data" / "combat_parameters.h"
    stamp = build_dir / "generated" / ".combat_parameters_codegen.stamp"
    document = load_catalog(source)
    fingerprint = _fingerprint(root, source)
    expected_header = render_header(document)
    output_is_current = (
        output.exists() and output.read_bytes() == expected_header.encode("utf-8")
    )
    stamp_is_current = (
        stamp.exists() and stamp.read_text(encoding="utf-8").strip() == fingerprint
    )
    if output_is_current and stamp_is_current:
        return 0
    if args.check:
        print(f"stale generated combat parameters output: {output}", file=sys.stderr)
        return 1

    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(
        expected_header,
        encoding="utf-8",
        newline="\n",
    )
    stamp.write_text(fingerprint + "\n", encoding="utf-8", newline="\n")
    print(f"Wrote {output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
