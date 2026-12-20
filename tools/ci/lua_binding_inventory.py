#!/usr/bin/env python3
"""Extract the production and test Lua registrations from C++ sources.

The dead-binding and binding-usage checks intentionally consume different
views of the same inventory. The dead-binding check covers callback-table
factories, while the usage check also accepts raw C API registrations and the
test harness surface.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import os
from pathlib import Path
import re


@dataclass(frozen=True)
class Registration:
    """One extracted Lua-facing registration."""

    name: str
    kind: str
    scope: str
    source: str
    via: str


CONST_RE = re.compile(
    r'constexpr\s+std::string_view\s+(k\w+)\s*=\s*"((?:[^"\\]|\\.)*)"'
)

FACTORY_CALL_RE = re.compile(
    r"LuaCallbackTable(Function|Field)::(\w+)\(\s*"
    r'(?:"((?:[^"\\]|\\.)*)"|std::string\(\s*(k\w+)\s*\)|(k\w+)\b)'
)

NAME_VECTOR_FACTORIES = {
    "ItemPackageLookupById",
    "RecordCallWithLeadingNumberReturnGeneratedActor",
}

SPAN_NAME_RE = re.compile(r'"((?:[^"\\]|\\.)*)"|std::string\(\s*(k\w+)\s*\)')

PUSH_BACK_RE = re.compile(
    r"globalCallFunctionNamesWithActorId\.push_back\(\s*"
    r'(?:"((?:[^"\\]|\\.)*)"|std::string\(\s*(k\w+)\s*\))'
)

# Handle-resolver tables install methods from a literal name list, either
# directly or through the shared `method(name)` closure.
RESOLVER_METHOD_LOOP_RE = re.compile(
    r"for\s*\(\s*std::string_view\s+name\s*:\s*\{(?P<names>[^}]*)\}\s*\)\s*"
    r"\{\s*(?:method\(name\)|fields\.emplace\(\s*std::string\(name\),\s*"
    r"LuaHandleValue::Method\(std::string\(name\)\)\s*\))\s*;"
)

# Handle-resolver tables also install single methods through the shared
# `method("name");` closure statement.
RESOLVER_METHOD_CALL_RE = re.compile(
    r'(?<![\w.])method\(\s*"([A-Za-z_][A-Za-z0-9_]*)"\s*\)\s*;'
)

# Handle-resolver tables seed data fields from a literal std::map init.
RESOLVER_FIELD_MAP_RE = re.compile(
    r"std::map<std::string,\s*LuaHandleValue>\s*\w*[Ff]ields\s*=\s*\{(?P<body>.*?)\n\s*\};",
    re.DOTALL,
)
RESOLVER_FIELD_ENTRY_RE = re.compile(r'\{\s*"([A-Za-z_][A-Za-z0-9_]*)"\s*,')

# Handle-resolver tables also add single data fields to that map by literal name.
RESOLVER_FIELD_EMPLACE_RE = re.compile(
    r'(?<![\w.])fields\.emplace\(\s*"([A-Za-z_][A-Za-z0-9_]*)"\s*,(?!\s*LuaHandleValue::Method\()'
)

# Nested resolver tables install methods directly in LuaHandleValue::Table
# initializers rather than through the top-level method-loop idiom.
RESOLVER_NESTED_METHOD_ENTRY_RE = re.compile(
    r'\{\s*"([A-Za-z_][A-Za-z0-9_]*)"\s*,\s*LuaHandleValue::Method\('
)

PRODUCTION_REGISTRATION_FILES = (
    Path("src/map/lua/lua_host_runtime.cpp"),
    Path("src/map/lua/lua_actor_bindings.cpp"),
    Path("src/map/lua/lua_battle_command.cpp"),
    Path("src/map/lua/lua_catalog_bindings.cpp"),
    Path("src/map/lua/lua_content_bindings.cpp"),
    Path("src/map/lua/lua_director_bindings.cpp"),
    Path("src/map/lua/lua_item_package_bindings.cpp"),
    Path("src/map/lua/lua_mob_battle_command.cpp"),
    Path("src/map/lua/lua_player_bindings.cpp"),
    Path("src/map/lua/lua_player_crafting_bindings.cpp"),
    Path("src/map/lua/lua_player_guildleve_bindings.cpp"),
    Path("src/map/lua/lua_player_retainer_bindings.cpp"),
    Path("src/map/lua/lua_quest_bindings.cpp"),
    Path("src/map/lua/lua_status_bindings.cpp"),
    Path("src/map/lua/lua_status_effect.cpp"),
    Path("src/map/lua/lua_world_bindings.cpp"),
    Path("src/map/lua/lua_zone_bindings.cpp"),
    Path("src/common/lua/lua_host.cpp"),
)

# Name constants used by more than one translation unit live in this header.
SHARED_NAME_HEADER = Path("src/map/lua/lua_binding_names.h")

RAW_REGISTRATION_NAME = re.compile(
    r'Set\w*Function\s*\(\s*state\s*,\s*"([A-Za-z_][A-Za-z0-9_]*)"'
)

RAW_CLOSURE_NAME = re.compile(
    r"lua_pushcclosure\s*\([^;]+;\s*lua_setfield\s*\([^;]+,\s*"
    r'(?:"([A-Za-z_][A-Za-z0-9_]*)"|(k\w+)\.data\(\))\s*\);'
)

# Recipe records are data tables built with the Lua C API, not callback tables.
RECIPE_ENTRY_START = re.compile(r"\bvoid\s+PushRecipeEntry\s*\([^)]*\)\s*\{")
RECIPE_ENTRY_FIELD = re.compile(
    r'lua_setfield\s*\(\s*state\s*,\s*tableIndex\s*,\s*"([A-Za-z_][A-Za-z0-9_]*)"\s*\)\s*;'
)

CONSTANT_DECLARATION = re.compile(
    r"constexpr\s+std::string_view\s+(k\w+)\s*=\s*\r?\n?\s*"
    r'"([A-Za-z_][A-Za-z0-9_]*)"'
)

TEST_REGISTRATION_RES = (
    re.compile(r'set_function\(\s*\r?\n?\s*"([A-Za-z_][A-Za-z0-9_]*)"'),
    re.compile(r'\[\s*"([A-Za-z_][A-Za-z0-9_]*)"\s*\]\s*='),
    re.compile(r'lua_setfield\s*\([^,]+,[^,]+,\s*"([A-Za-z_][A-Za-z0-9_]*)"'),
)

USERTYPE_MEMBER = re.compile(r'^\s*"([A-Za-z_][A-Za-z0-9_]*)",\s*$', re.MULTILINE)


def iter_source_files(root: str | os.PathLike[str]):
    """Yield C++ sources under root, excluding any test path component."""
    for dirpath, dirnames, filenames in os.walk(root):
        parts = os.path.normpath(dirpath).replace("\\", "/").split("/")
        if any(part == "test" for part in parts):
            dirnames[:] = []
            continue
        dirnames[:] = [dirname for dirname in dirnames if dirname != "test"]
        for name in sorted(filenames):
            if name.endswith((".cpp", ".h")):
                yield os.path.join(dirpath, name)


def balanced_call_span(source: str, open_paren: int) -> str:
    """Return the arguments ending at the matching close parenthesis."""
    depth = 0
    index = open_paren
    while index < len(source):
        character = source[index]
        if character == '"':
            index += 1
            while index < len(source) and source[index] != '"':
                if source[index] == "\\":
                    index += 1
                index += 1
        elif character == "(":
            depth += 1
        elif character == ")":
            depth -= 1
            if depth == 0:
                return source[open_paren + 1 : index]
        index += 1
    return source[open_paren + 1 :]


def balanced_brace_span(source: str, open_brace: int) -> str:
    """Return a function body ending at its matching closing brace."""
    depth = 0
    index = open_brace
    while index < len(source):
        character = source[index]
        if character == '"':
            index += 1
            while index < len(source) and source[index] != '"':
                if source[index] == "\\":
                    index += 1
                index += 1
        elif character == "{":
            depth += 1
        elif character == "}":
            depth -= 1
            if depth == 0:
                return source[open_brace + 1 : index]
        index += 1
    return ""


def load_shared_constants(repo_root: str | os.PathLike[str]) -> dict[str, str]:
    """Return the name constants declared in the shared name header."""
    path = Path(repo_root) / SHARED_NAME_HEADER
    return dict(CONST_RE.findall(path.read_text(encoding="utf-8", errors="replace")))


def extract_registrations(
    path: str | os.PathLike[str],
    include_resolver_tables: bool = False,
    shared_constants: dict[str, str] | None = None,
):
    """Return legacy (name, kind, via) callback-factory registrations.

    include_resolver_tables additionally recognizes the handle-resolver
    method-loop and field-map idioms (lua_handle_resolver.cpp). It defaults
    to off so the binding-rot tripwire (check_lua_bindings.py), calibrated
    against the narrower factory/vector surface, does not pick up every
    resolver-installed name and start flagging pre-existing unused ones.

    shared_constants supplies name constants declared in a shared header; a
    constant declared in the scanned file takes precedence.
    """
    source = Path(path).read_text(encoding="utf-8", errors="replace")
    constants = {**(shared_constants or {}), **dict(CONST_RE.findall(source))}

    def resolve(literal, *identifiers):
        if literal is not None:
            return literal, "literal"
        for identifier in identifiers:
            if identifier is not None:
                return constants.get(identifier), "constant"
        return None, None

    registrations = []

    def emit(name, kind, via):
        if name and not name.startswith("__"):
            registrations.append((name, kind, via))

    for match in FACTORY_CALL_RE.finditer(source):
        table_kind, factory, literal, wrapped, bare = match.groups()
        name, via = resolve(literal, wrapped, bare)
        emit(name, "function" if table_kind == "Function" else "field", via)
        if factory in NAME_VECTOR_FACTORIES:
            span = balanced_call_span(source, source.index("(", match.start()))
            for span_match in SPAN_NAME_RE.finditer(span):
                vector_name, vector_via = resolve(
                    span_match.group(1), span_match.group(2)
                )
                if vector_name != name:
                    emit(vector_name, "vector", vector_via)

    for match in PUSH_BACK_RE.finditer(source):
        name, via = resolve(match.group(1), match.group(2))
        emit(name, "vector", via)

    for match in RECIPE_ENTRY_START.finditer(source):
        body = balanced_brace_span(source, match.end() - 1)
        if "lua_newtable(state)" not in body:
            continue
        for name in RECIPE_ENTRY_FIELD.findall(body):
            if name != "getMaterials":
                emit(name, "field", "lua_setfield")

    if include_resolver_tables:
        for match in RESOLVER_METHOD_LOOP_RE.finditer(source):
            for name_match in SPAN_NAME_RE.finditer(match.group("names")):
                name, via = resolve(name_match.group(1), name_match.group(2))
                emit(name, "function", via)

        for name in RESOLVER_METHOD_CALL_RE.findall(source):
            emit(name, "function", "literal")

        for name in RESOLVER_NESTED_METHOD_ENTRY_RE.findall(source):
            emit(name, "function", "literal")

        for match in RESOLVER_FIELD_MAP_RE.finditer(source):
            for name in RESOLVER_FIELD_ENTRY_RE.findall(match.group("body")):
                emit(name, "field", "literal")

        for name in RESOLVER_FIELD_EMPLACE_RE.findall(source):
            emit(name, "field", "literal")

    return registrations


def iter_lua_files(
    root: str | os.PathLike[str], excluded_top_level: frozenset[str] = frozenset()
):
    """Yield Lua files, optionally pruning named direct children of root."""
    root_path = Path(root)
    for dirpath, dirnames, filenames in os.walk(root_path):
        relative = Path(dirpath).relative_to(root_path)
        if relative == Path("."):
            dirnames[:] = [
                dirname for dirname in dirnames if dirname not in excluded_top_level
            ]
        for name in sorted(filenames):
            if name.endswith(".lua"):
                yield os.path.join(dirpath, name)


def extract_raw_registration_names(path: str | os.PathLike[str]) -> set[str]:
    """Extract callable names registered through raw Lua C API helpers."""
    source = Path(path).read_text(encoding="utf-8", errors="replace")
    names = set(RAW_REGISTRATION_NAME.findall(source))
    constants = dict(CONSTANT_DECLARATION.findall(source))
    for literal, identifier in RAW_CLOSURE_NAME.findall(source):
        name = literal or constants.get(identifier)
        if name:
            names.add(name)
    return names


def extract_test_registration_names(path: str | os.PathLike[str]) -> set[str]:
    """Reproduce the test registration names accepted by the usage checker."""
    source = Path(path).read_text(encoding="utf-8", errors="replace")
    names = set()
    for pattern in TEST_REGISTRATION_RES:
        names.update(pattern.findall(source))
    if "new_usertype" in source:
        names.update(USERTYPE_MEMBER.findall(source))
    return names


def collect_callable_names(repo_root: str | os.PathLike[str]) -> set[str]:
    """Return production and test callable names accepted by usage checks."""
    root = Path(repo_root)
    names = set()
    shared = load_shared_constants(root)
    source_root = root / "src"
    if source_root.is_dir():
        for path in iter_source_files(source_root):
            for name, kind, _via in extract_registrations(
                path, include_resolver_tables=True, shared_constants=shared
            ):
                if kind in {"function", "vector"}:
                    names.add(name)
    for relative in PRODUCTION_REGISTRATION_FILES:
        path = root / relative
        if path.is_file():
            names.update(extract_raw_registration_names(path))
    test_root = root / "src" / "test"
    if test_root.is_dir():
        for path in sorted(test_root.rglob("*")):
            if path.suffix in {".cpp", ".h"}:
                names.update(extract_test_registration_names(path))
    return names


def collect_inventory(repo_root: str | os.PathLike[str]) -> list[Registration]:
    """Return source-aware production and test registrations for validation."""
    root = Path(repo_root).resolve()
    registrations = []
    shared = load_shared_constants(root)
    source_root = root / "src"
    if source_root.is_dir():
        for path_text in iter_source_files(source_root):
            path = Path(path_text)
            relative = path.relative_to(root).as_posix()
            for name, kind, via in extract_registrations(
                path, include_resolver_tables=True, shared_constants=shared
            ):
                registrations.append(
                    Registration(name, kind, "production", relative, via)
                )
    for relative in PRODUCTION_REGISTRATION_FILES:
        path = root / relative
        if path.is_file():
            for name in extract_raw_registration_names(path):
                registrations.append(
                    Registration(
                        name, "function", "production", relative.as_posix(), "raw"
                    )
                )
    test_root = root / "src" / "test"
    if test_root.is_dir():
        for path in sorted(test_root.rglob("*")):
            if path.suffix not in {".cpp", ".h"}:
                continue
            relative = path.relative_to(root).as_posix()
            for name in extract_test_registration_names(path):
                registrations.append(
                    Registration(name, "member", "test", relative, "test")
                )
    return registrations


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", default=".", help="repository root")
    parser.add_argument("--stats", action="store_true", help="print inventory counts")
    args = parser.parse_args(argv)

    inventory = collect_inventory(args.root)
    if args.stats:
        factory = []
        shared = load_shared_constants(args.root)
        for path in iter_source_files(Path(args.root) / "src"):
            factory.extend(extract_registrations(path, shared_constants=shared))
        kinds = {
            kind: {name for name, item_kind, _via in factory if item_kind == kind}
            for kind in ("function", "field", "vector")
        }
        factory_names = {name for name, _kind, _via in factory}
        production_names = {
            registration.name
            for registration in inventory
            if registration.scope == "production"
        }
        test_names = {
            registration.name
            for registration in inventory
            if registration.scope == "test"
        }
        print(
            f"factory: {len(factory_names)} unique "
            f"(functions {len(kinds['function'])}, fields {len(kinds['field'])}, "
            f"vector {len(kinds['vector'])})"
        )
        print(f"production union: {len(production_names)} unique")
        print(f"test: {len(test_names)} unique")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
