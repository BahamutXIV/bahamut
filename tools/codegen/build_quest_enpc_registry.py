#!/usr/bin/env python3
"""Emit the generated starter quest-ENpc registry data from its YAML table.

``data/quest_enpc_conditions.yaml`` is the tracked, bahamut-authored record of
per-actor quest-ENpc event conditions (one record per ``QuestEnpcRegistry``
entry). This generator expands each record into a literal
``QuestEnpcRegistryEntry`` and writes them, in file order, as a generated C++
``.inc`` included by ``src/map/actor/quest_enpc_registry.cpp``. Runtime
behavior (including the ``QuestEnpcRegistry::Register`` shared-class merge for
duplicate actor class ids) is unchanged; only the per-actor data moved.

Run from repo root:

    python -m tools.codegen.build_quest_enpc_registry
    python -m tools.codegen.build_quest_enpc_registry --check
"""

from __future__ import annotations

import argparse
import pathlib
import sys
from typing import Any

from . import common

HEADER = """\
// GENERATED from data/quest_enpc_conditions.yaml. Do not edit.
// Included directly inside namespace bahamut::map by quest_enpc_registry.cpp.
namespace detail
{

[[nodiscard]] inline std::vector<QuestEnpcRegistryEntry> MakeStarterQuestEnpcRegistryEntries()
{
    std::vector<QuestEnpcRegistryEntry> entries;
    entries.reserve(%(count)d);

"""

FOOTER = """\
    return entries;
}

} // namespace detail
"""

_FLAG_GRAPHIC_ENUM = {"None", "Map", "Plate", "Hide"}


def _cpp_string(value: str) -> str:
    escaped = value.replace("\\", "\\\\").replace('"', '\\"')
    return f'"{escaped}"'


def _actor_class_id_expr(value: Any) -> str:
    if isinstance(value, str):
        return value
    return str(int(value))


def _actor_id_expr(value: Any) -> str:
    if isinstance(value, str):
        return value
    return str(int(value))


def _float_literal(value: float) -> str:
    return f"{float(value)}F"


def _bool_literal(value: bool) -> str:
    return "true" if value else "false"


def render_entry(entry: dict[str, Any], index: int) -> str:
    lines: list[str] = []
    lines.append("    {")
    lines.append("        QuestEnpcRegistryEntry entry;")
    lines.append(
        f"        entry.actorClassId = {_actor_class_id_expr(entry['actorClassId'])};"
    )
    actor_id = entry.get("actorId")
    if actor_id is not None:
        lines.append(f"        entry.actorId = {_actor_id_expr(actor_id)};")
    unique_id = entry.get("uniqueId")
    if unique_id:
        lines.append(f"        entry.uniqueId = {_cpp_string(unique_id)};")
    for alt in entry.get("altUniqueIds", []):
        lines.append(f"        entry.altUniqueIds.push_back({_cpp_string(alt)});")
    flag_graphic = entry.get("flagGraphic", "None")
    if flag_graphic not in _FLAG_GRAPHIC_ENUM:
        raise ValueError(f"entry {index}: unknown flagGraphic {flag_graphic!r}")
    if flag_graphic != "None":
        lines.append(f"        entry.flagGraphic = QuestFlagGraphic::{flag_graphic};")
    if entry.get("pushEnabledByDefault", False):
        lines.append("        entry.pushEnabledByDefault = true;")
    for talk in entry.get("talkEventConditions", []):
        lines.append(
            "        entry.conditions.talkEventConditions.push_back({ "
            f"{int(talk.get('unknown1', 4))}, {int(talk.get('unknown2', 0))}, "
            f"{_cpp_string(talk['conditionName'])} }});"
        )
    for notice in entry.get("noticeEventConditions", []):
        lines.append(
            "        entry.conditions.noticeEventConditions.push_back({ "
            f"{int(notice.get('unknown1', 0))}, {int(notice.get('unknown2', 0))}, "
            f"{_cpp_string(notice['conditionName'])} }});"
        )
    for emote in entry.get("emoteEventConditions", []):
        lines.append(
            "        entry.conditions.emoteEventConditions.push_back({ "
            f"{int(emote.get('unknown1', 4))}, {int(emote.get('unknown2', 0))}, "
            f"{int(emote['emoteId'])}, {_cpp_string(emote['conditionName'])} }});"
        )
    for push in entry.get("pushWithCircleEventConditions", []):
        height = f", {_float_literal(push['height'])}" if "height" in push else ""
        lines.append(
            "        entry.conditions.pushWithCircleEventConditions.push_back({ "
            f"{_cpp_string(push['conditionName'])}, {_float_literal(push.get('radius', 30.0))}, "
            f"{_bool_literal(push.get('outwards', False))}, {_bool_literal(push.get('silent', True))}, "
            f"{_bool_literal(push.get('isEnabled', True))}{height} }});"
        )
    lines.append("        entries.push_back(std::move(entry));")
    lines.append("    }")
    return "\n".join(lines)


def load_entries(path: pathlib.Path) -> list[dict[str, Any]]:
    data = common.load_yaml(path)
    entries = data["entries"]
    if not entries:
        raise ValueError(f"{path.name}: no entries found")
    seen: set[str] = set()
    for index, entry in enumerate(entries):
        class_id = entry["actorClassId"]
        key = str(class_id)
        if key in seen:
            # Shared actor classes may legitimately repeat (the registry merges
            # them on Register()); the source data should already carry the
            # merged form, so a repeat here signals a stray duplicate record.
            raise ValueError(
                f"{path.name}: duplicate actorClassId {class_id!r} at entry {index}"
            )
        seen.add(key)
    return entries


def render(entries: list[dict[str, Any]]) -> str:
    out = [HEADER % {"count": len(entries)}]
    out.append(
        "\n\n".join(render_entry(entry, index) for index, entry in enumerate(entries))
    )
    out.append("\n\n")
    out.append(FOOTER)
    return "".join(out)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Build the generated quest-ENpc registry data"
    )
    parser.add_argument("--root", default=".", help="repo root")
    parser.add_argument(
        "--check",
        action="store_true",
        help="verify the committed .inc matches data/quest_enpc_conditions.yaml; do not write",
    )
    args = parser.parse_args(argv)

    root = pathlib.Path(args.root).resolve()
    data_path = root / "data" / "quest_enpc_conditions.yaml"
    out_path = root / "src" / "map" / "actor" / "quest_enpc_registry_data.inc"
    entries = load_entries(data_path)
    want = render(entries)

    return common.write_or_check(
        {out_path: want},
        args.check,
        root,
        "python -m tools.codegen.build_quest_enpc_registry",
    )


if __name__ == "__main__":
    sys.exit(main())
