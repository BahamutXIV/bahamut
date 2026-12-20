#!/usr/bin/env python3
"""Build the journal marker enum grouped by the quest whose journal shows it.

``data/journal_markers.yaml`` owns the client-locked ids and their owning
quest actor; ``data/enums/journal_marker.yaml`` is the append-only naming
contract. A pin is keyed by the emitted path (``<quest>.<NAME>``) because the
same landmark appears under more than one quest, so only the path is unique.
The quest segment is the pinned quest-enum name in lower camel, which keeps
the two enums from ever naming the same quest differently.
"""

from __future__ import annotations

import argparse
import pathlib
import sys
from typing import Any

from . import build_constant_tables, common
from .enum_pins import EnumPinError, load_pins, resolve_pinned_enum


def quest_segment(name: str) -> str:
    parts = name.split("_")
    return parts[0].lower() + "".join(part.title() for part in parts[1:])


def quest_names(root: pathlib.Path) -> dict[str, str]:
    """Map a quest actor name to its pinned quest-enum name."""

    return {
        entry["actor_name"]: entry["name"]
        for entry in build_constant_tables.resolved_quests(root)
    }


def read_markers(root: pathlib.Path) -> list[dict[str, Any]]:
    data = common.load_yaml(root / "data" / "journal_markers.yaml")
    quests = quest_names(root)
    rows = []
    for marker in data["markers"]:
        actor_name = marker["quest_actor_name"]
        try:
            quest = quests[actor_name]
        except KeyError as exc:
            raise EnumPinError(
                f"marker {marker['id']}: no quest named {actor_name!r}"
            ) from exc
        rows.append(
            {
                "id": int(marker["id"]),
                "quest": quest_segment(quest),
                "name": marker["name"],
                "note": marker["note"],
            }
        )
    return rows


def render_lua(rows: list[dict[str, Any]], resolved: list[tuple[str, int]]) -> str:
    # One landmark recurs under several quests with a different id each time,
    # so a note belongs to the quest that shows it, not to the id alone.
    notes = {(row["quest"], row["id"]): row["note"] for row in rows}
    groups: dict[str, list[tuple[str, int]]] = {}
    for path, value in resolved:
        quest, _, name = path.partition(".")
        groups.setdefault(quest, []).append((name, value))

    lines = [
        "-----------------------------------\n",
        "-- Journal Markers\n",
        "-- GENERATED from data/journal_markers.yaml; names pinned in data/enums/journal_marker.yaml. Do not edit.\n",
        "-----------------------------------\n",
        "\nbahamut = bahamut or {}\n",
        "\n",
        "bahamut.journalMarker =\n",
        "{\n",
    ]
    for index, quest in enumerate(sorted(groups)):
        if index > 0:
            lines.append("\n")
        lines.append(f"    {quest} =\n")
        lines.append("    {\n")
        for name, value in sorted(groups[quest]):
            lines.append(f"        {name} = {value}, -- {notes[quest, value]}\n")
        lines.append("    },\n")
    lines.append("}\n")
    return "".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build the journal marker enum")
    parser.add_argument("--root", default=".")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args(argv)
    root = pathlib.Path(args.root).resolve()
    out_path = root / "scripts" / "enum" / "journal_marker.lua"
    pin_path = root / "data" / "enums" / "journal_marker.yaml"

    try:
        rows = read_markers(root)
        resolved = resolve_pinned_enum(
            rows,
            load_pins(pin_path),
            source_id=lambda row: row["id"],
            derive_name=lambda row: f"{row['quest']}.{row['name']}",
            derive_value=lambda row: row["id"],
        )
    except EnumPinError as exc:
        print(f"Journal marker pin validation failed: {exc}", file=sys.stderr)
        return 1

    return common.write_or_check(
        {out_path: render_lua(rows, resolved)},
        args.check,
        root,
        "python -m tools.codegen.build_journal_marker_table",
    )


if __name__ == "__main__":
    sys.exit(main())
