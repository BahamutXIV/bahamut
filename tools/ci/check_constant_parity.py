#!/usr/bin/env python3
"""Drift guard: assert hand-maintained Lua and C++ constants agree by value.

Message types, actor states, quest flag graphics and the other Lua enums that
name a C++ header are generated from that header, class ids reach both languages
from data/enums/class_name.yaml, and the minimum HP lock modifier id is
generated into C++, so none of them can drift. This check covers the constants
that remain hand-maintained on both sides.

Covered (Lua key <-> C++ named constant/enum member, by value):
  ENpc class ids (2) enpc_class.lua vs quest_enpc_registry.h
                    kQuestEnpc{Yda,Papalymo}ActorClassId (the other 44
                         town enpc ids are spec-driven, not named in C++)

Only constants with a NAMED C++ counterpart are guardable here; enums whose
values C++ uses as raw literals or data-driven specs have nothing to drift
against.

Read-only: never writes. The public sanity-check entry point runs it.

Run from repo root: python -m tools.ci.check_constant_parity
"""

from __future__ import annotations

import argparse
import pathlib
import re
import sys

# Lua quest_enpc key -> C++ kQuestEnpc*ActorClassId constant (named subset).
QUEST_ENPC_NAMES = [
    ("YDA", "kQuestEnpcYdaActorClassId"),
    ("PAPALYMO", "kQuestEnpcPapalymoActorClassId"),
]


def lua_enum_values(text: str) -> dict[str, int]:
    return {
        m.group(1): int(m.group(2))
        for m in re.finditer(r"^\s*([A-Z][A-Z0-9_]*)\s*=\s*(\d+),", text, re.M)
    }


def cpp_constant(text: str, name: str) -> int | None:
    m = re.search(rf"\b{re.escape(name)}\s*=\s*(\d+)[uU]?\b", text)
    return int(m.group(1)) if m else None


def main() -> int:
    parser = argparse.ArgumentParser(description="Check Lua<->C++ constant parity")
    parser.add_argument("--root", default=".", help="repo root")
    args = parser.parse_args()
    root = pathlib.Path(args.root).resolve()

    def read(rel: str) -> str:
        return (root / rel).read_text(encoding="utf-8")

    errors: list[str] = []

    def expect(
        lua_vals: dict[str, int],
        lua_key: str,
        cpp_val: int | None,
        cpp_label: str,
        lua_file: str,
    ) -> None:
        lua_val = lua_vals.get(lua_key)
        if lua_val is None:
            errors.append(f"{lua_file}: {lua_key} not found")
        elif cpp_val is None:
            errors.append(f"{cpp_label}: not found (Lua {lua_key}={lua_val})")
        elif lua_val != cpp_val:
            errors.append(f"{cpp_label}={cpp_val} != {lua_file} {lua_key}={lua_val}")

    # Quest enpc ids: only the two named in C++ are checked; the rest are spec-driven.
    enpc_lua = lua_enum_values(read("scripts/enum/enpc_class.lua"))
    enpc_h = read("src/map/actor/quest_enpc_registry.h")
    for lua_key, cpp_name in QUEST_ENPC_NAMES:
        expect(
            enpc_lua,
            lua_key,
            cpp_constant(enpc_h, cpp_name),
            cpp_name,
            "scripts/enum/enpc_class.lua",
        )

    if errors:
        print("CONSTANT PARITY DRIFT:", file=sys.stderr)
        for err in errors:
            print(f"  {err}", file=sys.stderr)
        return 1

    print("Constant parity OK: 2 quest-enpc ids.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
