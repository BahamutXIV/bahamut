#!/usr/bin/env python3
"""Build the source-driven item Lua enums and their key-item view.

Item names come from sql/item.sql.
"""

from __future__ import annotations

import pathlib
import re
from dataclasses import dataclass
from typing import Any

from .enum_pins import load_pins, resolve_pinned_enum, spell_key


@dataclass(frozen=True)
class Item:
    item_id: int
    display_name: str
    category: str


_INSERT_RE = re.compile(r"INSERT INTO item VALUES \((\d+), '((?:''|[^'])*)', '([^']*)'")


def enum_name(value: str, fallback: str) -> str:
    # The SQL uses [en] and marker-only labels for untranslated placeholders.
    if not value or re.fullmatch(r"\s*(?:\[en\]|\[@[^\]]+\])\s*", value, re.IGNORECASE):
        return fallback
    return spell_key(value) or fallback


def read_items(sql_path: pathlib.Path) -> list[Item]:
    items = []
    for line in sql_path.read_text(encoding="utf-8").splitlines():
        match = _INSERT_RE.search(line)
        if match:
            items.append(
                Item(
                    int(match.group(1)),
                    match.group(2).replace("''", "'"),
                    match.group(3),
                )
            )
    if len(items) != 8403:
        raise ValueError(f"item source has {len(items)} rows; expected 8403")
    return items


def _pin_data(root: pathlib.Path, family: str) -> dict[int, Any]:
    return load_pins(root / "data" / "enums" / f"{family}.yaml")


# Views of the item catalog: enum -> (title, category prefix in sql/item.sql).
ITEM_VIEWS = {
    "keyItem": ("Key Items", "Important/"),
}


def _enum_block(name: str, members: list[tuple[str, int]]) -> str:
    width = max((len(key) for key, _ in members), default=1) + 1
    lines = [
        f"---@enum bahamut.{name}\n",
        f"bahamut.{name} =\n",
        "{\n",
    ]
    lines.extend(f"    {key:<{width}}= {value},\n" for key, value in members)
    lines.append("}\n")
    return "".join(lines)


def _title_box(title: str, authority: str, pins: str) -> str:
    return (
        "-----------------------------------\n"
        f"-- {title}\n"
        f"-- GENERATED from {authority}; names pinned in {pins}. Do not edit.\n"
        "-----------------------------------\n"
        "\nbahamut = bahamut or {}\n\n"
    )


def _emit_enum(name: str, members: list[tuple[str, int]], title: str) -> str:
    return _title_box(title, "sql/item.sql", "data/enums/item.yaml") + _enum_block(
        name, members
    )


def item_members(root: pathlib.Path) -> list[tuple[str, int]]:
    rows = read_items(root / "sql" / "item.sql")
    pins = _pin_data(root, "item")
    return resolve_pinned_enum(
        rows,
        pins,
        source_id=lambda row: row.item_id,
        derive_name=lambda row: enum_name(row.display_name, f"ITEM_{row.item_id}"),
    )


def item_view_members(root: pathlib.Path, view: str) -> list[tuple[str, int]]:
    """Pinned bahamut.item members whose catalog category has the view's prefix."""
    prefix = ITEM_VIEWS[view][1]
    in_view = {
        row.item_id
        for row in read_items(root / "sql" / "item.sql")
        if row.category.startswith(prefix)
    }
    return [member for member in item_members(root) if member[1] in in_view]


def emit_item_view(view: str, members: list[tuple[str, int]]) -> str:
    return _emit_enum(view, members, ITEM_VIEWS[view][0])


def build_items(root: pathlib.Path) -> str:
    return emit_items(item_members(root))


def emit_items(members: list[tuple[str, int]]) -> str:
    return _emit_enum("item", members, "Items")
