#!/usr/bin/env python3
"""Build nested quest constants and the ``_byName`` lookup index.

Quest rows are the source of ids and taxonomy.  ``data/enums/quest.yaml``
is the append-only naming contract keyed by emitted name; a missing pin, changed
source key, id, taxonomy path, stale pin, or duplicate name is an error. The generated Lua exposes
category-specific constants plus ``bahamut.quest._byName`` for callers that
only have a pinned quest name, and emits no flat compatibility aliases.

Every quest row that carries canonical level_req/eligibility data also gets an entry in
``bahamut.quest._levelReqById``, the id-keyed table the quest framework
reads at level-gate time so it never re-parses the YAML at runtime. Class
quest entries also carry the ``classId`` that must be active.
"""

from __future__ import annotations

import argparse
import pathlib
import sys
from typing import Any, Mapping

from . import common
from .enum_pins import (
    EnumPinError,
    load_pin_section,
    load_pins,
    resolve_pinned_enum,
    spell_key,
)


def _camel(value: str) -> str:
    parts = value.split("_")
    return parts[0].lower() + "".join(part.title() for part in parts[1:])


def category_path(kind: str) -> str:
    """Map a manifest kind to its nested Lua table path."""
    pieces = kind.split("_")
    if pieces[0] in {"class", "job"} and len(pieces) >= 2:
        return f"{pieces[0]}.{_camel(kind[len(pieces[0]) + 1 :])}"
    if pieces[0] == "grand" and pieces[:2] == ["grand", "company"] and len(pieces) >= 3:
        return f"grandCompany.{_camel(kind[len('grand_company_') :])}"
    if pieces[0] == "seasonal" and len(pieces) >= 2:
        return f"seasonal.{_camel(kind[len('seasonal_') :])}"
    roots = {
        "main_scenario": "mainScenario",
        "side": "side",
        "trial": "trial",
        "dev_debris": "devDebris",
        "unknown": "unknown",
    }
    try:
        return roots[kind]
    except KeyError as exc:
        raise EnumPinError(f"unsupported quest kind {kind!r}") from exc


def _emitted_rows(quests: dict[str, dict[str, Any]]) -> list[dict[str, Any]]:
    rows = []
    for quest in sorted(quests.values(), key=lambda item: item["id"]):
        if quest.get("is_placeholder") or not quest.get("display_name"):
            continue
        if quest["id"] <= 0:
            continue
        rows.append(
            {
                "actor_name": quest["actor_name"],
                "id": int(quest["id"]),
                "display_name": quest["display_name"],
                "kind": quest["kind"],
                "category": category_path(quest["kind"]),
            }
        )
    return rows


def validate(quests: dict[str, Any]) -> list[str]:
    errors: list[str] = []
    seen_ids: dict[int, str] = {}
    for key, quest in quests.items():
        if not isinstance(quest, dict):
            errors.append(f"{key}: entry is not an object")
            continue
        quest_id = quest.get("id")
        if not isinstance(quest_id, int):
            errors.append(f"{key}: id is not an integer")
            continue
        if str(quest_id) != key:
            errors.append(f"{key}: id does not match its key")
        actor_name = quest.get("actor_name")
        if not isinstance(actor_name, str) or not actor_name:
            errors.append(f"{key}: actor_name is missing or empty")
        if quest_id == 0:
            continue
        prior = seen_ids.get(quest_id)
        if prior is not None:
            errors.append(f"{key}: duplicate id {quest_id} (also {prior})")
        else:
            seen_ids[quest_id] = key
    return errors


def _pin_data(path: pathlib.Path) -> tuple[dict[str, Any], Mapping[Any, Any]]:
    return load_pins(path), load_pin_section(path, "categories")


def _resolve(
    rows: list[dict[str, Any]],
    pins: dict[str, Any],
    categories: Mapping[Any, Any],
) -> list[dict[str, Any]]:
    resolved = resolve_pinned_enum(
        rows,
        pins,
        source_id=lambda row: row["id"],
        derive_name=lambda row: spell_key(row["display_name"]),
        derive_value=lambda row: row["id"],
    )
    resolved_by_id = {value: name for name, value in resolved}
    output = []
    for row in rows:
        try:
            name = resolved_by_id[row["id"]]
        except KeyError as exc:
            raise EnumPinError(
                f"{row['actor_name']}: no resolved pin for id {row['id']}"
            ) from exc
        pinned_category = categories.get(name)
        if pinned_category != row["category"]:
            raise EnumPinError(
                f"{row['actor_name']}: pinned category {pinned_category!r} does not "
                f"match source {row['category']!r}"
            )
        output.append({**row, "name": name})
    stale_categories = sorted(set(categories) - {entry["name"] for entry in output})
    if stale_categories:
        raise EnumPinError(
            "pinned category name(s) missing from current source: "
            + ", ".join(stale_categories)
        )
    return output


def resolved_quests(root: pathlib.Path) -> list[dict[str, Any]]:
    """Resolve every emitted quest row through the append-only pins."""
    quests = common.load_yaml(root / "data" / "quests.yaml")["quests"]
    pins, categories = _pin_data(root / "data" / "enums" / "quest.yaml")
    return _resolve(_emitted_rows(quests), pins, categories)


def _render_eligibility(eligibility: dict[str, Any]) -> str:
    """Render one quest's eligibility literal. raw_text can carry non-ASCII
    text (data/quests.yaml keeps the full provenance); this generated file
    stays ASCII-only, so raw_text is never rendered below."""
    kind = eligibility["type"]
    if kind == "all":
        return "{ type = 'all' }"
    if kind == "discipline":
        excluding = eligibility.get("excluding_class_ids")
        if excluding:
            ids = ", ".join(str(v) for v in excluding)
            return (
                f"{{ type = 'discipline', discipline = {eligibility['discipline']!r}, "
                f"excludingClassIds = {{ {ids} }} }}"
            )
        return f"{{ type = 'discipline', discipline = {eligibility['discipline']!r} }}"
    if kind == "class":
        # secondaryClassId is the named form's trailing class. Without a
        # secondary_level the runtime gate fails closed on the row.
        level = eligibility.get("secondary_level")
        secondary_level = "" if level is None else f", secondaryLevel = {level}"
        return (
            f"{{ type = 'class', classId = {eligibility['class_id']}, "
            f"secondaryClassId = {eligibility['secondary_class_id']}{secondary_level} }}"
        )
    # "unclassified": the source label did not match a known form, so the
    # framework refuses to gate on it.
    return "{ type = 'unclassified' }"


def class_ids_by_kind(class_pin_path: pathlib.Path) -> dict[str, int]:
    """Map each ``class_<name>`` quest kind to the class that must be active."""
    values = load_pin_section(class_pin_path, "values")
    full_names = load_pin_section(class_pin_path, "fullNames")
    jobs = load_pin_section(class_pin_path, "jobs")
    return {
        "class_" + spell_key(full_names[code]).lower(): int(values[code])
        for code in full_names
        if code not in jobs
    }


def _level_req_entries(
    quests: dict[str, dict[str, Any]], class_ids: Mapping[str, int]
) -> list[tuple[int, str, int | None, str]]:
    """Every quest row's promoted level_req/eligibility pair, rendered to Lua."""
    entries = []
    for id_str in sorted(quests, key=int):
        quest = quests[id_str]
        if "level_req" not in quest:
            continue
        kind = quest.get("kind", "")
        class_id = None
        # Placeholder rows such as the Arcanist set name no playable class.
        if kind.startswith("class_") and not quest.get("is_placeholder"):
            if kind not in class_ids:
                raise EnumPinError(
                    f"quest {quest['id']} kind {kind!r} names no pinned class"
                )
            class_id = class_ids[kind]
        eligibility_lua = _render_eligibility(quest["eligibility"])
        entries.append((quest["id"], quest["level_req"], class_id, eligibility_lua))
    return entries


def render_lua(
    entries: list[dict[str, Any]],
    quests: dict[str, dict[str, Any]],
    class_ids: Mapping[str, int],
) -> str:
    # bahamut.quest also carries the runtime quest namespace, so the table
    # itself is merged into; everything below it belongs to this file alone
    # and is written as one literal per top-level group.
    lines = [
        "-----------------------------------\n",
        "-- Quest Ids\n",
        "-- GENERATED from data/quests.yaml; names pinned in data/enums/quest.yaml. Do not edit.\n",
        "-----------------------------------\n",
        "\nbahamut = bahamut or {}\n",
        "bahamut.quest = bahamut.quest or {}\n",
    ]
    groups: dict[str, dict[str | None, list[dict[str, Any]]]] = {}
    for entry in entries:
        group, _, nested = entry["category"].partition(".")
        groups.setdefault(group, {}).setdefault(nested or None, []).append(entry)

    def members(rows: list[dict[str, Any]], indent: str) -> None:
        for entry in sorted(rows, key=lambda item: item["name"]):
            lines.append(
                f"{indent}{entry['name']} = {entry['id']},"
                f" -- actor_name={entry['actor_name']}\n"
            )

    for group in sorted(groups):
        lines.append("\n")
        lines.append(f"bahamut.quest.{group} =\n")
        lines.append("{\n")
        nested_rows = groups[group]
        flat = nested_rows.pop(None, None)
        if flat is not None:
            members(flat, "    ")
        for index, nested in enumerate(sorted(nested_rows)):
            if index > 0 or flat is not None:
                lines.append("\n")
            lines.append(f"    {nested} =\n")
            lines.append("    {\n")
            members(nested_rows[nested], "        ")
            lines.append("    },\n")
        lines.append("}\n")

    lines.append("\n")
    lines.append("bahamut.quest._byName =\n")
    lines.append("{\n")
    for entry in sorted(entries, key=lambda item: item["name"]):
        lines.append(
            f"    [{entry['name']!r}] = bahamut.quest.{entry['category']}.{entry['name']},\n"
        )
    lines.append("}\n")

    lines.append("\n")
    lines.append("bahamut.quest._levelReqById =\n")
    lines.append("{\n")
    for quest_id, level, class_id, eligibility_lua in _level_req_entries(
        quests, class_ids
    ):
        class_field = "" if class_id is None else f" classId = {class_id},"
        lines.append(
            f"    [{quest_id}] = {{ level = {level},{class_field} eligibility = {eligibility_lua} }},\n"
        )
    lines.append("}\n")
    return "".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build nested quest enum")
    parser.add_argument("--root", default=".")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args(argv)
    root = pathlib.Path(args.root).resolve()
    manifest_path = root / "data" / "quests.yaml"
    out_path = root / "scripts" / "enum" / "quest.lua"
    pin_path = root / "data" / "enums" / "quest.yaml"
    data = common.load_yaml(manifest_path)
    quests = data["quests"]
    errors = validate(quests)
    if errors:
        print("Quest manifest validation failed:", file=sys.stderr)
        print("\n".join(f"  {error}" for error in errors), file=sys.stderr)
        return 1
    try:
        pins, categories = _pin_data(pin_path)
        entries = _resolve(_emitted_rows(quests), pins, categories)
        class_ids = class_ids_by_kind(root / "data" / "enums" / "class_name.yaml")
        rendered = render_lua(entries, quests, class_ids)
    except EnumPinError as exc:
        print(f"Quest pin validation failed: {exc}", file=sys.stderr)
        return 1
    return common.write_or_check(
        {out_path: rendered},
        args.check,
        root,
        "python -m tools.codegen.build_constant_tables",
    )


if __name__ == "__main__":
    sys.exit(main())
