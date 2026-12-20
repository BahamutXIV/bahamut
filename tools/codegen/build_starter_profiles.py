#!/usr/bin/env python3
"""Emit starter-profile Lua data and native class loadouts from symbolic YAML."""

from __future__ import annotations

import argparse
import math
import pathlib
import sys
from collections.abc import Mapping
from typing import Any

import yaml

from . import common
from .enum_pins import EnumPinError, load_pins


class StarterProfileError(ValueError):
    """Raised when starter profile data is incomplete or inconsistent."""


STARTER_CLASSES = (
    "PUG",
    "GLA",
    "MRD",
    "ARC",
    "LNC",
    "THM",
    "CNJ",
    "CRP",
    "BSM",
    "ARM",
    "GSM",
    "LTW",
    "WVR",
    "ALC",
    "CUL",
    "MIN",
    "BTN",
    "FSH",
)
GUARDIAN_IDS = set(range(1, 13))
POSITION_FIELDS = ("x", "y", "z", "rotation")


def _require_mapping(value: Any, label: str) -> Mapping[str, Any]:
    if not isinstance(value, Mapping):
        raise StarterProfileError(f"{label} must be an object")
    return value


def _require_exact_keys(
    value: Mapping[Any, Any], expected: set[Any], label: str
) -> None:
    missing = sorted(expected - set(value))
    extra = sorted(set(value) - expected)
    if missing:
        raise StarterProfileError(
            f"{label} missing: {', '.join(str(key) for key in missing)}"
        )
    if extra:
        raise StarterProfileError(
            f"{label} has unknown keys: {', '.join(str(key) for key in extra)}"
        )


def _enum_names(root: pathlib.Path, family: str) -> set[str]:
    return set(load_pins(root / "data" / "enums" / f"{family}.yaml"))


def _equipment_slots(root: pathlib.Path) -> dict[str, int]:
    return {
        name: pin.value
        for name, pin in load_pins(root / "data" / "enums" / "equipment.yaml").items()
    }


def validate(data: Any, root: pathlib.Path) -> Mapping[str, Any]:
    catalog = _require_mapping(data, "starter profile catalog")
    _require_exact_keys(
        catalog,
        {"towns", "classLoadouts", "guardianLoadouts", "tribeLoadouts"},
        "catalog",
    )

    towns = _require_mapping(catalog["towns"], "towns")
    classes = _require_mapping(catalog["classLoadouts"], "classLoadouts")
    guardians = _require_mapping(catalog["guardianLoadouts"], "guardianLoadouts")
    tribes = _require_mapping(catalog["tribeLoadouts"], "tribeLoadouts")

    town_names = _enum_names(root, "initial_town")
    tribe_names = _enum_names(root, "tribe")
    class_names = _enum_names(root, "class_name")
    quest_names = _enum_names(root, "quest")
    homepoint_names = _enum_names(root, "aetheryte")
    zone_names = _enum_names(root, "zone")
    item_names = _enum_names(root, "item")
    equipment_slot_names = _equipment_slots(root)

    _require_exact_keys(towns, town_names, "towns")
    _require_exact_keys(classes, set(STARTER_CLASSES), "classLoadouts")
    _require_exact_keys(guardians, GUARDIAN_IDS, "guardianLoadouts")
    _require_exact_keys(tribes, tribe_names, "tribeLoadouts")
    if not set(STARTER_CLASSES) <= class_names:
        raise StarterProfileError(
            "starter class identity is missing from class_name pins"
        )

    seen_town_zones: dict[str, str] = {}
    for town_name, raw_profile in towns.items():
        profile = _require_mapping(raw_profile, f"towns.{town_name}")
        _require_exact_keys(
            profile,
            {"quest", "homepoint", "zone", "startImmediately", "position"},
            f"towns.{town_name}",
        )
        for field, allowed in (
            ("quest", quest_names),
            ("homepoint", homepoint_names),
            ("zone", zone_names),
        ):
            if profile[field] not in allowed:
                raise StarterProfileError(
                    f"towns.{town_name}.{field} has unknown identity {profile[field]!r}"
                )
        prior_town = seen_town_zones.get(profile["zone"])
        if prior_town is not None:
            raise StarterProfileError(
                f"towns.{town_name}.zone duplicates towns.{prior_town}.zone"
            )
        seen_town_zones[profile["zone"]] = town_name
        if type(profile["startImmediately"]) is not bool:
            raise StarterProfileError(
                f"towns.{town_name}.startImmediately must be a boolean"
            )
        position = _require_mapping(profile["position"], f"towns.{town_name}.position")
        _require_exact_keys(
            position, set(POSITION_FIELDS), f"towns.{town_name}.position"
        )
        for field in POSITION_FIELDS:
            value = position[field]
            if (
                isinstance(value, bool)
                or not isinstance(value, (int, float))
                or not math.isfinite(value)
            ):
                raise StarterProfileError(
                    f"towns.{town_name}.position.{field} must be finite"
                )

    for class_name, raw_entries in classes.items():
        if not isinstance(raw_entries, list) or not raw_entries:
            raise StarterProfileError(
                f"classLoadouts.{class_name} must contain at least one entry"
            )
        seen_slots: set[str] = set()
        for index, raw_entry in enumerate(raw_entries):
            entry = _require_mapping(raw_entry, f"classLoadouts.{class_name}[{index}]")
            _require_exact_keys(
                entry,
                {"item", "slot"} | ({"quantity"} if "quantity" in entry else set()),
                f"classLoadouts.{class_name}[{index}]",
            )
            if entry["item"] not in item_names:
                raise StarterProfileError(
                    f"classLoadouts.{class_name}[{index}] has unknown item {entry['item']!r}"
                )
            if entry["slot"] not in equipment_slot_names:
                raise StarterProfileError(
                    f"classLoadouts.{class_name}[{index}] has unknown slot {entry['slot']!r}"
                )
            if entry["slot"] in seen_slots:
                raise StarterProfileError(
                    f"classLoadouts.{class_name}[{index}] duplicates slot {entry['slot']!r}"
                )
            seen_slots.add(entry["slot"])
            quantity = entry.get("quantity", 1)
            if type(quantity) is not int or not 1 <= quantity <= 0xFFFFFFFF:
                raise StarterProfileError(
                    f"classLoadouts.{class_name}[{index}].quantity must be a positive uint32"
                )

    for tribe_name, raw_items in tribes.items():
        if not isinstance(raw_items, list) or len(raw_items) != 2:
            raise StarterProfileError(
                f"tribeLoadouts.{tribe_name} must contain exactly two items"
            )
        for index, item_name in enumerate(raw_items):
            if item_name not in item_names:
                raise StarterProfileError(
                    f"tribeLoadouts.{tribe_name}[{index}] has unknown item {item_name!r}"
                )

    for guardian_id, item_name in guardians.items():
        if item_name not in item_names:
            raise StarterProfileError(
                f"guardianLoadouts.{guardian_id} has unknown item {item_name!r}"
            )

    return catalog


def load_catalog(path: pathlib.Path, root: pathlib.Path) -> Mapping[str, Any]:
    try:
        data = yaml.safe_load(path.read_text(encoding="utf-8"))
        return validate(data, root)
    except (OSError, yaml.YAMLError, EnumPinError) as exc:
        raise StarterProfileError(str(exc)) from exc


def _sorted_names(
    names: Mapping[str, Any], root: pathlib.Path, family: str
) -> list[str]:
    pins = load_pins(root / "data" / "enums" / f"{family}.yaml")
    return sorted(names, key=lambda name: pins[name].value)


def render(catalog: Mapping[str, Any], root: pathlib.Path) -> str:
    lines = [
        "-----------------------------------\n",
        "-- Starter Profiles\n",
        "-- GENERATED from data/starter_profiles.yaml. Do not edit.\n",
        "-----------------------------------\n",
        "\nbahamut = bahamut or {}\n",
        "\nbahamut.starterProfile =\n",
        "{\n",
        "    towns =\n",
        "    {\n",
    ]
    for name in _sorted_names(catalog["towns"], root, "initial_town"):
        profile = catalog["towns"][name]
        position = profile["position"]
        immediate = "true" if profile["startImmediately"] else "false"
        lines.extend(
            [
                f"        [bahamut.initialTown.{name}] =\n",
                "        {\n",
                f"            questId = bahamut.quest.mainScenario.{profile['quest']},\n",
                f"            homepoint = bahamut.aetheryte.{profile['homepoint']},\n",
                f"            zoneId = bahamut.zone.{profile['zone']},\n",
                f"            startImmediately = {immediate},\n",
                "            position =\n",
                "            {\n",
                f"                x = {position['x']:.3f},\n",
                f"                y = {position['y']:.3f},\n",
                f"                z = {position['z']:.3f},\n",
                f"                rotation = {position['rotation']:.3f},\n",
                "            },\n",
                "        },\n",
            ]
        )
    lines.extend(["    },\n", "    townByZone =\n", "    {\n"])
    for name in _sorted_names(catalog["towns"], root, "initial_town"):
        profile = catalog["towns"][name]
        lines.append(
            f"        [bahamut.zone.{profile['zone']}] = bahamut.initialTown.{name},\n"
        )
    lines.extend(["    },\n", "    classLoadouts =\n", "    {\n"])
    for name in _sorted_names(catalog["classLoadouts"], root, "class_name"):
        entries = catalog["classLoadouts"][name]
        lines.extend(
            [
                f"        [bahamut.classId.{name}] =\n",
                "        {\n",
                "            items =\n",
                "            {\n",
            ]
        )
        for entry in entries:
            lines.append(f"                bahamut.item.{entry['item']},\n")
        lines.extend(
            ["            },\n", "            quantities =\n", "            {\n"]
        )
        for entry in entries:
            lines.append(f"                {entry.get('quantity', 1)},\n")
        lines.extend(
            ["            },\n", "            equipmentSlots =\n", "            {\n"]
        )
        for entry in entries:
            lines.append(f"                bahamut.equipmentSlot.{entry['slot']},\n")
        lines.extend(["            },\n", "        },\n"])
    lines.extend(["    },\n", "    guardianLoadouts =\n", "    {\n"])
    for guardian_id in sorted(catalog["guardianLoadouts"]):
        item = catalog["guardianLoadouts"][guardian_id]
        lines.append(f"        [{guardian_id}] = bahamut.item.{item},\n")
    lines.extend(["    },\n", "    tribeLoadouts =\n", "    {\n"])
    for name in _sorted_names(catalog["tribeLoadouts"], root, "tribe"):
        lines.extend([f"        [bahamut.tribe.{name}] =\n", "        {\n"])
        for item in catalog["tribeLoadouts"][name]:
            lines.append(f"            bahamut.item.{item},\n")
        lines.append("        },\n")
    lines.extend(["    },\n", "}\n"])
    return "".join(lines)


def render_header(catalog: Mapping[str, Any], root: pathlib.Path) -> str:
    items = load_pins(root / "data/enums/item.yaml")
    classes = load_pins(root / "data/enums/class_name.yaml")
    slots = _equipment_slots(root)
    lines = [
        "#pragma once\n\n",
        "// GENERATED from data/starter_profiles.yaml and identity pins. Do not edit.\n",
        "#include <array>\n#include <cstdint>\n#include <span>\n\n",
        "namespace bahamut::data\n{\n\n",
        "struct StarterLoadoutItem\n{\n",
        "    std::uint32_t itemId    = 0;\n",
        "    std::uint16_t equipSlot = 0;\n",
        "    std::uint32_t quantity  = 1;\n};\n\n",
        "[[nodiscard]] inline std::span<const StarterLoadoutItem> StarterClassLoadout(\n",
        "    std::uint16_t classId)\n{\n",
    ]
    names = _sorted_names(catalog["classLoadouts"], root, "class_name")
    for name in names:
        entries = catalog["classLoadouts"][name]
        lines.append(
            f"    static constexpr std::array<StarterLoadoutItem, {len(entries)}> k{name} = {{ {{\n"
        )
        for entry in entries:
            lines.append(
                f"        {{ {items[entry['item']].value}, {slots[entry['slot']]}, {entry.get('quantity', 1)} }},\n"
            )
        lines.append("    } };\n")
    lines.append("\n    switch (classId)\n    {\n")
    for name in names:
        lines.append(
            f"        case {classes[name].value}:\n            return k{name};\n"
        )
    lines.extend(
        [
            "        default:\n            return {};\n    }\n}\n\n} // namespace bahamut::data\n"
        ]
    )
    return "".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build starter-profile data")
    parser.add_argument("--root", default=".", help="repo root")
    parser.add_argument("--build-dir", help="CMake build directory for native data")
    parser.add_argument("--cpp-only", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args(argv)
    if args.cpp_only and args.build_dir is None:
        parser.error("--cpp-only requires --build-dir")

    root = pathlib.Path(args.root).resolve()
    source = root / "data" / "starter_profiles.yaml"
    try:
        catalog = load_catalog(source, root)
        if args.cpp_only:
            build_dir = pathlib.Path(args.build_dir).resolve()
            return common.write_or_check(
                {
                    build_dir / "generated/data/starter_profiles.h": render_header(
                        catalog, root
                    )
                },
                args.check,
                build_dir,
                "python -m tools.codegen.build_starter_profiles --cpp-only --build-dir build",
            )
        output = render(catalog, root)
    except StarterProfileError as exc:
        print(f"starter profile generation failed: {exc}", file=sys.stderr)
        return 1

    return common.write_or_check(
        {root / "scripts" / "data" / "starter_profiles.lua": output},
        args.check,
        root,
        "python -m tools.codegen.build_starter_profiles",
    )


if __name__ == "__main__":
    sys.exit(main())
