#!/usr/bin/env python3
"""Emit scripts/data/consumables.lua from data/consumable_effects.yaml.

The catalog carries every food/medicine profile with runtime-ready effect
rows: client text-parameter ids are resolved to bahamut.modifier names using
the position-aligned eLeMeN table evidence (each attribute_bonus entry lines
up with the matching segment of the source effect_en string).

The catalog is checked against sql/item.sql and data/status_effects.yaml
before it is emitted: item names, durations, recasts and raise success chances
must agree, and every status effect must exist.

The catalog's rules, attribute_medicine_families and the per-item use_family
rows also emit a build-only C++ header, so the native medicine paths carry no
item id literals.

Run from repo root:

    python -m tools.codegen.build_consumable_lua_table
    python -m tools.codegen.build_consumable_lua_table --check
    python -m tools.codegen.build_consumable_lua_table --build-dir build --cpp-only
"""

from __future__ import annotations

import argparse
import pathlib
import re
import sys

from . import common
from . import cpp_enum

ROOT = pathlib.Path(__file__).resolve().parents[2]
SOURCE = ROOT / "data" / "consumable_effects.yaml"
TARGET = ROOT / "scripts" / "data" / "consumables.lua"
ITEM_ROW = re.compile(r"^INSERT INTO item VALUES \((.*)\);$")
EFFECT_KINDS = {
    "apply_status",
    "attribute_bonus",
    "enmity_adjustment",
    "experience_bonus",
    "raise",
    "remove_status",
    "resource_recovery",
}

POISON_STATUS_ID = 223011

USE_FAMILIES = {
    "resource": "resource_recovery",
    "attribute": "attribute_bonus",
    "tonic": "raise",
    "harmful": "apply_status",
    "cleanse": "remove_status",
    "protect": "apply_status",
    "enmity": "apply_status",
}

# client_parameter_id -> bahamut.modifier name, from the position-aligned
# effect tables cited by data/consumable_effects.yaml. 16001/16002 are the
# resource_recovery channels (max HP / max MP).
CLIENT_PARAM_TO_MODIFIER = {
    15001: "HP",
    15002: "MP",
    15004: "STRENGTH",
    15005: "VITALITY",
    15006: "DEXTERITY",
    15007: "INTELLIGENCE",
    15008: "MIND",
    15009: "PIETY",
    15016: "ACCURACY",
    15017: "EVASION",
    15018: "ATTACK",
    15019: "DEFENSE",
    15020: "CRITICAL_HIT_RATING",
    15022: "CRITICAL_HIT_ATTACK_POWER",
    15024: "ATTACK_MAGIC_POTENCY",
    15025: "HEALING_MAGIC_POTENCY",
    15028: "MAGIC_ACCURACY",
    15029: "MAGIC_EVASION",
    15030: "CRAFTSMANSHIP",
    15031: "MAGIC_CRAFTSMANSHIP",
    15032: "CONTROL",
    15033: "GATHERING",
    15034: "OUTPUT",
    15035: "PERCEPTION",
    15038: "MAGIC_CRITICAL_HIT_POTENCY",
    15052: "ENMITY",
    16001: "HP",
    16002: "MP",
}


LUA_HEADER = (
    "-----------------------------------\n"
    "-- Consumable Catalog\n"
    "-- GENERATED from data/consumable_effects.yaml by\n"
    "-- tools/codegen/build_consumable_lua_table.py. Do not edit.\n"
    "-----------------------------------\n"
    "\nbahamut = bahamut or {}\n"
    "\n"
)


def split_values(text: str) -> list[str]:
    values: list[str] = []
    current: list[str] = []
    quoted = False
    index = 0
    while index < len(text):
        char = text[index]
        if char == "'":
            if quoted and index + 1 < len(text) and text[index + 1] == "'":
                current.extend((char, char))
                index += 2
                continue
            quoted = not quoted
        if char == "," and not quoted:
            values.append("".join(current).strip())
            current = []
        else:
            current.append(char)
        index += 1
    values.append("".join(current).strip())
    return values


def item_catalog(path: pathlib.Path) -> dict[int, tuple[str, int, int, float]]:
    items: dict[int, tuple[str, int, int, float]] = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        if match := ITEM_ROW.match(line):
            values = split_values(match.group(1))
            if len(values) != 29:
                raise ValueError(f"item {values[0]} has {len(values)} columns")
            item_id = int(values[0])
            name = values[1][1:-1].replace("''", "'")
            items[item_id] = (
                name,
                int(float(values[20])),
                int(float(values[21])),
                float(values[17]),
            )
    return items


def validate(
    document: dict[str, object],
    items: dict[int, tuple[str, int, int, float]],
    status_ids: set[int],
    modifiers: dict[str, int],
) -> None:
    profiles = document["items"]
    assert isinstance(profiles, list) and profiles, "items must be a non-empty list"
    ids: set[int] = set()
    for profile in profiles:
        item_id = profile["item_id"]
        assert isinstance(item_id, int) and item_id not in ids, (
            f"duplicate item {item_id}"
        )
        ids.add(item_id)
        assert item_id in items, f"item {item_id} is absent from sql/item.sql"
        name, duration, recast, magnitude = items[item_id]
        assert profile["name"] == name, f"item {item_id}: name differs from item.sql"
        assert profile["duration_seconds"] == duration, (
            f"item {item_id}: duration differs from item.sql"
        )
        assert profile["recast_seconds"] == recast, (
            f"item {item_id}: recast differs from item.sql"
        )
        effects = profile["effects"]
        assert isinstance(effects, list) and effects, f"item {item_id}: no effects"
        for effect in effects:
            assert effect["kind"] in EFFECT_KINDS, (
                f"item {item_id}: unknown effect kind {effect['kind']}"
            )
            assert (
                effect.get("client_parameter_id")
                or effect.get("status_effect_id")
                or (effect["kind"] in {"experience_bonus", "raise"})
            ), f"item {item_id}: effect has no target"
            chance = effect.get("success_chance")
            if effect["kind"] == "raise" and effect.get("qualifier") == "chance_based":
                assert isinstance(chance, float) and 0 < chance < 1, (
                    f"item {item_id}: chance_based raise needs a success_chance"
                )
                assert chance == magnitude, (
                    f"item {item_id}: success_chance differs from item.sql"
                )
            else:
                assert chance is None, (
                    f"item {item_id}: success_chance on another effect"
                )
            if status_id := effect.get("status_effect_id"):
                assert status_id in status_ids, (
                    f"item {item_id}: unknown status effect {status_id}"
                )
            if parameter_id := effect.get("client_parameter_id"):
                assert 0 < parameter_id <= 65535, (
                    f"item {item_id}: invalid client parameter {parameter_id}"
                )

    marker = document["rules"]["medicated_marker_seconds"]
    assert isinstance(marker, int) and not isinstance(marker, bool) and marker > 0, (
        "rules.medicated_marker_seconds must be a positive integer"
    )
    medicine_rules(document, modifiers)
    hq_rules(document)

    summary = document["summary"]
    assert summary["item_profiles"] == len(profiles), "profile summary is stale"
    assert summary["effects"] == sum(len(profile["effects"]) for profile in profiles), (
        "effect summary is stale"
    )


MEDICINE_ROW_KEYS = {
    "item_id",
    "name",
    "family",
    "recast_seconds",
    "duration_seconds",
    "use_family",
    "attribute_family_status_id",
    "hq_effect_multiplier_percent",
    "effects",
}

HQ_RULE_KEYS = ("hq_effect_multiplier_percent", "hq_duration_multiplier_percent")


def hq_rules(document: dict[str, object]) -> list[tuple[int, int]]:
    """Return the items whose HQ effect multiplier differs from the default."""
    rules = document["rules"]
    for key in HQ_RULE_KEYS:
        value = rules[key]
        assert (
            isinstance(value, int) and not isinstance(value, bool) and value >= 100
        ), f"rules.{key} must be an integer of at least 100"
    default = rules["hq_effect_multiplier_percent"]
    overrides = []
    for profile in sorted(document["items"], key=lambda entry: entry["item_id"]):
        value = profile.get("hq_effect_multiplier_percent")
        if value is None:
            continue
        assert (
            isinstance(value, int)
            and not isinstance(value, bool)
            and value >= 100
            and value != default
        ), f"item {profile['item_id']}: invalid HQ effect multiplier override"
        overrides.append((profile["item_id"], value))
    return overrides


def medicine_rules(
    document: dict[str, object], modifiers: dict[str, int]
) -> list[dict[str, int | str]]:
    """Return one native use rule per medicine row that names a use_family.

    Every medicine row states its use_family; "none" marks a medicine that no
    native path handles. The effect rows must agree with the family, so the Lua
    catalog and the C++ rule table cannot drift apart.
    """
    attribute_families = {
        family["status_effect_id"]: family
        for family in document["attribute_medicine_families"]
    }
    rules: list[dict[str, int | str]] = []
    for profile in sorted(document["items"], key=lambda entry: entry["item_id"]):
        item_id = profile["item_id"]
        use = profile.get("use_family")
        family_status = profile.get("attribute_family_status_id")
        if profile["family"] != "medicine":
            assert use is None and family_status is None, (
                f"item {item_id}: use_family on a non-medicine row"
            )
            continue
        unknown = set(profile) - MEDICINE_ROW_KEYS
        assert not unknown, f"item {item_id}: unknown keys {sorted(unknown)}"
        assert use is not None, f"item {item_id}: medicine row has no use_family"
        if use == "none":
            assert family_status is None, (
                f"item {item_id}: attribute_family_status_id on a none row"
            )
            continue
        assert use in USE_FAMILIES, f"item {item_id}: unknown use_family {use}"
        assert use == "attribute" or family_status is None, (
            f"item {item_id}: attribute_family_status_id on a {use} row"
        )
        effects = profile["effects"]
        duration = profile["duration_seconds"]
        recast = profile["recast_seconds"]
        assert recast > 0, f"item {item_id}: medicine needs a recast"
        assert all(effect["kind"] == USE_FAMILIES[use] for effect in effects), (
            f"item {item_id}: effects do not match use_family {use}"
        )
        status = secondary = magnitude = 0
        if use == "attribute":
            assert family_status in attribute_families, (
                f"item {item_id}: unknown attribute family {family_status}"
            )
            family = attribute_families[family_status]
            assert duration == family["duration_seconds"], (
                f"item {item_id}: duration differs from its attribute family"
            )
            expected = 1 if family["secondary_modifier"] is None else 2
            assert len(effects) == expected, (
                f"item {item_id}: attribute effect count differs from its family"
            )
            status = family_status
            for index, effect in enumerate(effects):
                name = CLIENT_PARAM_TO_MODIFIER.get(effect.get("client_parameter_id"))
                expected_modifier = (
                    family["primary_modifier"]
                    if index == 0
                    else family["secondary_modifier"]
                )
                maximum_cap = (
                    family["primary_cap"] if index == 0 else family["secondary_cap"]
                )
                assert name is not None and modifiers.get(name) == expected_modifier, (
                    f"item {item_id}: effect {index + 1} modifier differs from "
                    f"attribute family {family_status}"
                )
                assert (
                    effect.get("magnitude_flat") is None
                    and 0 < (effect.get("magnitude_percent") or 0) <= 100
                    and 0 < (effect.get("cap_amount") or 0) <= maximum_cap
                ), f"item {item_id}: effect {index + 1} violates its family limits"
        if use in {"harmful", "cleanse"}:
            ids = [int(effect["status_effect_id"]) for effect in effects]
            assert len(ids) in {1, 2} and len(set(ids)) == len(ids), (
                f"item {item_id}: {use} needs one or two distinct statuses"
            )
            status = ids[0]
            secondary = ids[1] if len(ids) == 2 else 0
            for effect in effects if use == "harmful" else ():
                flat = effect.get("magnitude_flat")
                assert (
                    effect["status_effect_id"] != POISON_STATUS_ID
                    or isinstance(flat, int)
                    and not isinstance(flat, bool)
                    and flat > 0
                ), f"item {item_id}: Poison needs a whole positive magnitude"
        if use in {"protect", "enmity"}:
            assert len(effects) == 1, f"item {item_id}: {use} needs one effect"
            status = int(effects[0]["status_effect_id"])
        if use in {"harmful", "protect", "enmity"}:
            assert all(effect["duration_seconds"] == duration for effect in effects), (
                f"item {item_id}: status duration differs from the row"
            )
        if use in {"protect", "enmity"}:
            flat = effects[0].get("magnitude_flat")
            assert isinstance(flat, int) and not isinstance(flat, bool) and flat != 0, (
                f"item {item_id}: {use} needs a whole flat magnitude"
            )
            magnitude = abs(int(effects[0]["magnitude_flat"]))
        if use in {"resource", "cleanse", "tonic"}:
            assert duration == 0, f"item {item_id}: {use} has no duration"
        if use == "tonic":
            assert len(effects) == 1 and effects[0].get("qualifier") == "standard", (
                f"item {item_id}: tonic needs one standard raise"
            )
        rules.append(
            {
                "item_id": item_id,
                "family": use,
                "status": status,
                "secondary": secondary,
                "duration": duration,
                "recast": recast,
                "magnitude": magnitude,
            }
        )
    return rules


def lua_string(value: str) -> str:
    return "'" + value.replace("\\", "\\\\").replace("'", "\\'") + "'"


def emit_effect(effect: dict, harmful: bool = False) -> str:
    kind = effect.get("kind")
    if kind == "apply_status":
        magnitude = ""
        if harmful and effect.get("magnitude_flat") is not None:
            magnitude = ", magnitude = " + str(int(effect["magnitude_flat"]))
        return (
            "{ kind = 'status', status = "
            + str(int(effect["status_effect_id"]))
            + ", duration = "
            + str(int(effect.get("duration_seconds") or 0))
            + magnitude
            + " }"
        )
    if kind == "experience_bonus":
        return (
            "{ kind = 'exp', percent = " + str(int(effect["magnitude_percent"])) + " }"
        )
    if kind == "attribute_bonus":
        modifier = CLIENT_PARAM_TO_MODIFIER.get(effect.get("client_parameter_id"))
        if modifier is None:
            raise ValueError(
                "unmapped client parameter %r" % (effect.get("client_parameter_id"),)
            )
        parts = ["kind = 'mod', modifier = '" + modifier + "'"]
        if effect.get("magnitude_percent") is not None:
            parts.append("percent = " + str(int(effect["magnitude_percent"])))
        if effect.get("magnitude_flat") is not None:
            parts.append("flat = " + str(int(effect["magnitude_flat"])))
        if effect.get("cap_amount") is not None:
            parts.append("cap = " + str(int(effect["cap_amount"])))
        return "{ " + ", ".join(parts) + " }"
    if kind == "resource_recovery":
        modifier = CLIENT_PARAM_TO_MODIFIER.get(effect.get("client_parameter_id"))
        if modifier not in ("HP", "MP"):
            raise ValueError(
                "resource recovery on unexpected channel %r"
                % (effect.get("client_parameter_id"),)
            )
        parts = ["kind = 'recover', resource = '" + modifier + "'"]
        if effect.get("magnitude_percent") is not None:
            parts.append("percent = " + str(int(effect["magnitude_percent"])))
        if effect.get("magnitude_flat") is not None:
            parts.append("flat = " + str(int(effect["magnitude_flat"])))
        if effect.get("cap_amount") is not None:
            parts.append("cap = " + str(int(effect["cap_amount"])))
        return "{ " + ", ".join(parts) + " }"
    if kind == "remove_status":
        return (
            "{ kind = 'cleanse', status = "
            + str(int(effect["status_effect_id"]))
            + " }"
        )
    if kind == "enmity_adjustment":
        parts = ["kind = 'enmity'"]
        if effect.get("magnitude_percent") is not None:
            parts.append("percent = " + str(int(effect["magnitude_percent"])))
        if effect.get("magnitude_flat") is not None:
            parts.append("flat = " + str(int(effect["magnitude_flat"])))
        return "{ " + ", ".join(parts) + " }"
    if kind == "raise":
        chance = ""
        if effect.get("success_chance") is not None:
            chance = ", chance = " + repr(float(effect["success_chance"]))
        return (
            "{ kind = 'raise', qualifier = "
            + lua_string(str(effect.get("qualifier")))
            + chance
            + " }"
        )
    raise ValueError("unknown effect kind %r" % (kind,))


def emit_lua(catalog: dict[str, object]) -> str:
    out = [LUA_HEADER]
    out.append(
        "--- seconds the Medicated marker lasts.\n"
        "bahamut.medicatedMarkerSeconds = %d\n\n"
        % catalog["rules"]["medicated_marker_seconds"]
    )
    out.append(
        "--- family: 'food' or 'medicine'. use: a medicine's native use family.\n"
        "--- durations and recasts are seconds.\n"
    )
    out.append("bahamut.consumableCatalog =\n{\n")
    for item in sorted(catalog["items"], key=lambda entry: entry["item_id"]):
        use = item.get("use_family")
        use_field = "" if use is None else ", use = " + lua_string(str(use))
        out.append(
            "    [%d] = { family = %s%s, recast = %d, duration = %d, effects =\n"
            % (
                int(item["item_id"]),
                lua_string(str(item["family"])),
                use_field,
                int(item.get("recast_seconds") or 0),
                int(item.get("duration_seconds") or 0),
            )
        )
        out.append("    {\n")
        for effect in item.get("effects", []):
            out.append("        " + emit_effect(effect, use == "harmful") + ",\n")
        out.append("    } },\n")
    out.append("}\n")
    return "".join(out)


def emit_cpp(catalog: dict[str, object], modifiers: dict[str, int]) -> str:
    families = catalog["attribute_medicine_families"]
    rules = medicine_rules(catalog, modifiers)
    hq_overrides = hq_rules(catalog)
    out = [
        "#pragma once\n\n",
        "// GENERATED from data/consumable_effects.yaml. Do not edit.\n\n",
        "#include <array>\n#include <cstdint>\n#include <optional>\n\n",
        "namespace bahamut::map\n{\n\n",
        "inline constexpr std::uint32_t kFoodExperiencePercent = "
        f"{catalog['rules']['food_experience_bonus_percent']}U;\n",
        "inline constexpr std::uint32_t kMedicatedMarkerSeconds = "
        f"{catalog['rules']['medicated_marker_seconds']}U;\n\n",
        "struct AttributeMedicineFamily\n{\n",
        "    std::uint32_t                statusId;\n",
        "    std::uint32_t                durationSeconds;\n",
        "    std::uint32_t                primaryModifier;\n",
        "    std::optional<std::uint32_t> secondaryModifier;\n",
        "    std::uint32_t                primaryCap;\n",
        "    std::uint32_t                secondaryCap;\n};\n\n",
        "enum class MedicineUseFamily : std::uint8_t\n{\n",
        "    Resource,\n    Attribute,\n    Tonic,\n    Harmful,\n    Cleanse,\n",
        "    Protect,\n    Enmity,\n};\n\n",
        "// statusId: attribute family, applied status, or first cleansed status;\n",
        "// secondaryStatusId: second harmful or cleansed status;\n",
        "// magnitude: enmity or Protect/Shell.\n",
        "struct MedicineItemRule\n{\n",
        "    std::uint32_t     itemId;\n",
        "    MedicineUseFamily family;\n",
        "    std::uint32_t     statusId;\n",
        "    std::uint32_t     secondaryStatusId;\n",
        "    std::uint32_t     durationSeconds;\n",
        "    std::uint32_t     recastSeconds;\n",
        "    std::uint32_t     magnitude;\n};\n\n",
        "// These retained internal identities never become client status IDs.\n",
        "inline constexpr std::array<AttributeMedicineFamily, "
        f"{len(families)}> kAttributeMedicineFamilies = {{{{\n",
    ]
    for family in families:
        secondary = family["secondary_modifier"]
        out.append(
            f"    {{ {family['status_effect_id']}U, {family['duration_seconds']}U, "
            f"{family['primary_modifier']}U, "
            + ("std::nullopt" if secondary is None else f"{secondary}U")
            + f", {family['primary_cap']}U, {family['secondary_cap']}U }},\n"
        )
    out.append("}};\n\n")
    out.append(
        "inline constexpr std::uint32_t kHqConsumableDurationPercent = "
        f"{catalog['rules']['hq_duration_multiplier_percent']}U;\n"
        "inline constexpr std::uint32_t kHqConsumableEffectPercent = "
        f"{catalog['rules']['hq_effect_multiplier_percent']}U;\n\n"
        "struct HqConsumableEffectOverride\n{\n"
        "    std::uint32_t itemId;\n"
        "    std::uint32_t percent;\n};\n\n"
        "inline constexpr std::array<HqConsumableEffectOverride, "
        f"{len(hq_overrides)}> kHqConsumableEffectOverrides = {{{{\n"
    )
    for item_id, percent in hq_overrides:
        out.append(f"    {{ {item_id}U, {percent}U }},\n")
    out.append("}};\n\n")
    out.append(
        f"inline constexpr std::array<MedicineItemRule, {len(rules)}> "
        "kMedicineItemRules = {{\n"
    )
    for rule in rules:
        out.append(
            f"    {{ {rule['item_id']}U, "
            f"MedicineUseFamily::{str(rule['family']).capitalize()}, "
            f"{rule['status']}U, {rule['secondary']}U, {rule['duration']}U, "
            f"{rule['recast']}U, {rule['magnitude']}U }},\n"
        )
    out.append("}};\n\n")
    out.append(
        "[[nodiscard]] constexpr const MedicineItemRule* FindMedicineItemRule(\n"
        "    const std::uint32_t itemId) noexcept\n{\n"
        "    for (const auto& rule : kMedicineItemRules)\n    {\n"
        "        if (rule.itemId == itemId)\n        {\n"
        "            return &rule;\n        }\n    }\n"
        "    return nullptr;\n}\n\n"
        "// True when any cleanse medicine removes the status.\n"
        "[[nodiscard]] constexpr bool IsCleanseMedicineStatus(\n"
        "    const std::uint32_t statusId) noexcept\n{\n"
        "    for (const auto& rule : kMedicineItemRules)\n    {\n"
        "        if (rule.family == MedicineUseFamily::Cleanse && statusId != 0U &&\n"
        "            (rule.statusId == statusId || rule.secondaryStatusId == statusId))\n"
        "        {\n            return true;\n        }\n    }\n"
        "    return false;\n}\n\n"
        "} // namespace bahamut::map\n"
    )
    return "".join(out)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build the Lua consumable catalog")
    parser.add_argument("--root", default=".", help="repo root")
    parser.add_argument("--build-dir", default=None)
    parser.add_argument("--cpp-only", action="store_true")
    parser.add_argument(
        "--check", action="store_true", help="verify generated output is current"
    )
    args = parser.parse_args(argv)
    root = pathlib.Path(args.root).resolve()
    try:
        catalog = common.load_yaml(root / "data" / "consumable_effects.yaml")
        status_ids = {
            int(value)
            for value in re.findall(
                r"\bvalue:\s*(\d+)",
                (root / "data" / "status_effects.yaml").read_text(encoding="utf-8"),
            )
        }
        modifiers = common.load_yaml(root / "data" / "enums" / "modifier.yaml")[
            "values"
        ]
        validate(
            catalog, item_catalog(root / "sql" / "item.sql"), status_ids, modifiers
        )
    except (AssertionError, KeyError, ValueError) as error:
        print(f"consumable effect catalog: {error}", file=sys.stderr)
        return 1
    if args.cpp_only:
        if not args.build_dir:
            parser.error("--cpp-only requires --build-dir")
        return cpp_enum.write_or_check(
            root=root,
            build_dir=pathlib.Path(args.build_dir),
            family="consumable_rules",
            header="consumable_rules.h",
            content=emit_cpp(catalog, modifiers),
            inputs=(
                pathlib.Path(__file__),
                pathlib.Path(cpp_enum.__file__),
                root / "data" / "consumable_effects.yaml",
                root / "sql" / "item.sql",
                root / "data" / "status_effects.yaml",
                root / "data" / "enums" / "modifier.yaml",
            ),
            check=args.check,
            regen_hint="python -m tools.codegen.build_consumable_lua_table --cpp-only",
        )
    return common.write_or_check(
        {root / "scripts" / "data" / "consumables.lua": emit_lua(catalog)},
        args.check,
        root,
        "python -m tools.codegen.build_consumable_lua_table",
    )


if __name__ == "__main__":
    sys.exit(main())
