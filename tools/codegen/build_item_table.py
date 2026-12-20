from __future__ import annotations

import argparse
import pathlib
import sys

from .build_enum_catalog import (
    emit_item_view,
    emit_items,
    item_members,
    item_view_members,
)
from . import common, cpp_enum


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Build item Lua (with the key item view) and build-only C++ identities"
    )
    parser.add_argument("--root", default=".")
    parser.add_argument("--build-dir", default=None)
    parser.add_argument("--cpp-only", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args(argv)
    root = pathlib.Path(args.root).resolve()
    members = item_members(root)
    if args.cpp_only:
        if not args.build_dir:
            parser.error("--cpp-only requires --build-dir")
        return cpp_enum.write_or_check(
            root=root,
            build_dir=pathlib.Path(args.build_dir),
            family="item",
            header="item.h",
            content=cpp_enum.emit_header(
                source_comment="sql/item.sql; names pinned in data/enums/item.yaml.",
                class_name="Item",
                members=members,
            ),
            inputs=(
                pathlib.Path(__file__),
                pathlib.Path(cpp_enum.__file__),
                root / "tools" / "codegen" / "common.py",
                root / "tools" / "codegen" / "build_enum_catalog.py",
                root / "tools" / "codegen" / "enum_pins.py",
                root / "sql" / "item.sql",
                root / "data" / "enums" / "item.yaml",
            ),
            check=args.check,
            regen_hint="python -m tools.codegen.build_item_table --cpp-only",
        )
    enum_dir = root / "scripts" / "enum"
    return common.write_or_check(
        {
            enum_dir / "item.lua": emit_items(members),
            enum_dir / "key_item.lua": emit_item_view(
                "keyItem", item_view_members(root, "keyItem")
            ),
        },
        args.check,
        root,
        "python -m tools.codegen.build_item_table",
    )


if __name__ == "__main__":
    sys.exit(main())
