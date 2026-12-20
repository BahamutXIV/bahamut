#!/usr/bin/env python3
"""Validate script binding usage against the registered C++ surface.

Two passes enforce usage and casing:

1. Usage: every colon-call `obj:name(...)` in a production-reachable script
   root must resolve to a name the C++ host registers or a function scripts
   themselves define. `--all` extends the diagnostic scan to scripts and
   src/test, applying only exact path-scoped fixture exclusions.
   An unresolved name is a call that fails only at runtime - for the event
   closer specifically it leaves the client's event open and crashes it on
   the next zone-in.
2. Casing: the Lua binding surface is lowerCamelCase; a quoted
   PascalCase name at a C++ registration site forks the surface into
   mixed casing.

Registered names come from tools.ci.lua_binding_inventory (constants
resolved, wrapped literals, name vectors, raw registrations, and the test
surface handled). Lua-side definitions are collected from every
function-definition shape so pure-Lua methods (QuestBase, spec
frameworks, module helpers) do not need enumerating.

Exit code 0 when clean, 1 when any offender is found.
"""

import os
import re
import sys
from dataclasses import dataclass
from fnmatch import fnmatchcase

sys.path.insert(
    0,
    os.path.dirname(
        os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    ),
)

from tools.ci.lua_binding_inventory import (  # noqa: E402
    collect_inventory,
    collect_callable_names,
    iter_lua_files,
)

# Standard-library methods allowed as colon calls.
LUA_STDLIB = {
    "format",
    "gsub",
    "sub",
    "byte",
    "char",
    "find",
    "match",
    "gmatch",
    "rep",
    "len",
    "lower",
    "upper",
    "reverse",
    "insert",
    "remove",
    "concat",
    "sort",
    "unpack",
    "yield",
    "resume",
    "status",
    "wrap",
}


@dataclass(frozen=True)
class LuaBindingExclusion:
    """One unresolved call that is confined to a non-production fixture."""

    name: str
    path_glob: str
    reason: str


# Side quests are startup-loaded, and their offers are routed through the
# production populace actor template.
PRODUCTION_REACHABLE_GLOBS = (
    "scripts/quests/side/**",
    "scripts/actor_templates/object/ObjectBed.lua",
    "scripts/actor_templates/populace/PopulaceChocoboLender.lua",
    "scripts/zones/Gridania/npcs/Vkorolon.lua",
    "scripts/zones/Limsa_Lominsa/npcs/Mytesyn.lua",
    "scripts/zones/Uldah/npcs/Kopuru_Fupuru.lua",
)
PRODUCTION_DEFINITION_GLOBS = (
    "scripts/globals/interaction/**",
    "scripts/quests/side/**",
)
NON_PRODUCTION_EXCLUSIONS = (
    LuaBindingExclusion(
        "Recordable",
        "src/test/tests/fixtures/lua/callbacks/callbacks.lua",
        "This callback fixture is loaded only by unit tests, never the production host.",
    ),
)

DEFINITION_RES = [
    # function foo.bar.baz(...) / function foo:bar(...)
    re.compile(r"function\s+[A-Za-z_][A-Za-z0-9_.:]*[.:]([A-Za-z_][A-Za-z0-9_]*)\s*\("),
    # function foo(...)
    re.compile(r"function\s+([A-Za-z_][A-Za-z0-9_]*)\s*\("),
    # foo = function / ["foo"] = function / foo = coroutine.wrap(
    re.compile(r"([A-Za-z_][A-Za-z0-9_]*)\s*=\s*(?:function\b|coroutine\.wrap\b)"),
    re.compile(r"\[\s*[\"']([A-Za-z_][A-Za-z0-9_]*)[\"']\s*\]\s*=\s*function\b"),
]

COLON_CALL = re.compile(r":([A-Za-z_][A-Za-z0-9_]*)\s*\(")
LONG_LUA_COMMENT = re.compile(r"--\[\[.*?\]\]", re.DOTALL)

# Files that register Lua bindings.
REGISTRATION_FILES = [
    os.path.join("src", "map", "lua", "lua_host_runtime.cpp"),
    os.path.join("src", "map", "lua", "lua_actor_bindings.cpp"),
    os.path.join("src", "map", "lua", "lua_battle_command.cpp"),
    os.path.join("src", "map", "lua", "lua_binding_names.h"),
    os.path.join("src", "map", "lua", "lua_catalog_bindings.cpp"),
    os.path.join("src", "map", "lua", "lua_content_bindings.cpp"),
    os.path.join("src", "map", "lua", "lua_director_bindings.cpp"),
    os.path.join("src", "map", "lua", "lua_item_package_bindings.cpp"),
    os.path.join("src", "map", "lua", "lua_mob_battle_command.cpp"),
    os.path.join("src", "map", "lua", "lua_player_bindings.cpp"),
    os.path.join("src", "map", "lua", "lua_player_crafting_bindings.cpp"),
    os.path.join("src", "map", "lua", "lua_player_guildleve_bindings.cpp"),
    os.path.join("src", "map", "lua", "lua_player_retainer_bindings.cpp"),
    os.path.join("src", "map", "lua", "lua_quest_bindings.cpp"),
    os.path.join("src", "map", "lua", "lua_status_bindings.cpp"),
    os.path.join("src", "map", "lua", "lua_status_effect.cpp"),
    os.path.join("src", "map", "lua", "lua_world_bindings.cpp"),
    os.path.join("src", "map", "lua", "lua_zone_bindings.cpp"),
    os.path.join("src", "common", "lua", "lua_host.cpp"),
]

REGISTRATION_CONTEXT = re.compile(
    r"RecordCall|RecordGlobalCall|Number\(|Boolean\(|String\(|Table\(|"
    r"Nil\(|NumberFor|BooleanFor|LookupBy|lua_setfield|lua_pushstring|"
    r"SetNumberFunction|SetNilFunction|SetBooleanForBitFlagFunction|"
    r"SetNumberMapFunction|set_function"
)

QUOTED_PASCAL = re.compile(r"\"([A-Z][A-Za-z0-9]*)\"")


def StripLuaNoise(line: str) -> str:
    """Drop comment tails so commented-out calls do not count as usage."""
    index = line.find("--")
    return line if index < 0 else line[:index]


def StripLuaComments(source: str) -> str:
    """Drop long and line comments before collecting Lua definitions."""
    withoutLongComments = LONG_LUA_COMMENT.sub("", source)
    return "\n".join(StripLuaNoise(line) for line in withoutLongComments.splitlines())


def NormalizePath(path: str) -> str:
    """Normalize a repository-relative path for portable glob matching."""
    normalized = path.replace("\\", "/")
    while normalized.startswith("./"):
        normalized = normalized[2:]
    return normalized


def _GlobPrefix(pathGlob: str) -> str:
    """Return the literal prefix before the first wildcard segment."""
    wildcard = re.search(r"[*?\[]", pathGlob)
    prefix = pathGlob if wildcard is None else pathGlob[: wildcard.start()]
    return prefix.rstrip("/")


def _GlobsOverlap(left: str, right: str) -> bool:
    """Conservatively detect an overlap between normalized repository globs."""
    leftPrefix = _GlobPrefix(left)
    rightPrefix = _GlobPrefix(right)
    if not leftPrefix or not rightPrefix:
        return True
    return (
        leftPrefix == rightPrefix
        or leftPrefix.startswith(rightPrefix + "/")
        or rightPrefix.startswith(leftPrefix + "/")
    )


def ValidateExclusions(
    exclusions=NON_PRODUCTION_EXCLUSIONS,
    productionGlobs=PRODUCTION_REACHABLE_GLOBS,
) -> None:
    """Reject malformed, duplicate, or production-overlapping exclusions."""
    seen = set()
    normalizedProduction = tuple(NormalizePath(glob) for glob in productionGlobs)
    for exclusion in exclusions:
        name = exclusion.name.strip()
        pathValue = exclusion.path_glob
        pathGlob = NormalizePath(pathValue.strip())
        reason = exclusion.reason.strip()
        if not name or not pathGlob or not reason:
            raise ValueError(
                "Lua binding exclusions require a non-empty name, path glob, and reason"
            )
        if pathGlob != pathValue:
            raise ValueError(
                f"Lua binding exclusion path must use normalized separators: {pathValue}"
            )
        if pathGlob.startswith("/") or ".." in pathGlob.split("/"):
            raise ValueError(
                f"Lua binding exclusion path must be repository-relative: {pathGlob}"
            )
        key = (name, pathGlob)
        if key in seen:
            raise ValueError(f"duplicate Lua binding exclusion: {name} at {pathGlob}")
        seen.add(key)
        if any(
            _GlobsOverlap(pathGlob, production) for production in normalizedProduction
        ):
            raise ValueError(
                f"Lua binding exclusion overlaps production path: {name} at {pathGlob}"
            )


def _PathMatches(path: str, globs: tuple[str, ...]) -> bool:
    normalized = NormalizePath(path)
    return any(fnmatchcase(normalized, glob) for glob in globs)


def _ProductionCallableNames(repoRoot: str, allMode: bool) -> set:
    if allMode:
        return collect_callable_names(repoRoot)
    return {
        registration.name
        for registration in collect_inventory(repoRoot)
        if registration.scope == "production"
        and registration.kind in {"function", "vector"}
    }


def CollectKnownNames(
    repoRoot: str,
    luaRoots: list,
    allMode: bool = False,
) -> set:
    known = set(LUA_STDLIB) | _ProductionCallableNames(repoRoot, allMode)
    for luaRoot in luaRoots:
        for path in iter_lua_files(luaRoot):
            relative = NormalizePath(os.path.relpath(path, repoRoot))
            if not allMode and not _PathMatches(relative, PRODUCTION_DEFINITION_GLOBS):
                continue
            with open(path, "r", encoding="utf-8", errors="replace") as f:
                source = StripLuaComments(f.read())
            for pattern in DEFINITION_RES:
                known.update(pattern.findall(source))
    return known


def UsageOffenders(
    repoRoot: str,
    allMode: bool = False,
) -> list:
    """Return unresolved calls in production paths, or every diagnostic path."""
    ValidateExclusions()
    scriptsRoot = os.path.join(repoRoot, "scripts")
    testRoot = os.path.join(repoRoot, "src", "test")
    luaRoots = [scriptsRoot, testRoot] if allMode else [scriptsRoot]
    known = CollectKnownNames(repoRoot, luaRoots, allMode)
    exclusions = NON_PRODUCTION_EXCLUSIONS if allMode else ()
    offenders = []
    for luaRoot in luaRoots:
        for path in iter_lua_files(luaRoot):
            relative = NormalizePath(os.path.relpath(path, repoRoot))
            if not allMode and not _PathMatches(relative, PRODUCTION_REACHABLE_GLOBS):
                continue
            with open(path, "r", encoding="utf-8", errors="replace") as f:
                for lineNumber, line in enumerate(f, start=1):
                    for match in COLON_CALL.finditer(StripLuaNoise(line)):
                        name = match.group(1)
                        if name in known:
                            continue
                        if any(
                            exclusion.name == name
                            and _PathMatches(relative, (exclusion.path_glob,))
                            for exclusion in exclusions
                        ):
                            continue
                        offenders.append(
                            f"{path}:{lineNumber}: unresolved binding "
                            f"call ':{name}(': {line.strip()}"
                        )
    return offenders


# Binding constants use k*Function or k*Field and lowerCamelCase values.
PASCAL_CONSTANT = re.compile(
    r"constexpr\s+std::string_view\s+k\w+(?:Function|Field)\s*=\s*\r?\n?\s*"
    r"\"([A-Z][A-Za-z0-9]*)\""
)


def CasingOffenders(repoRoot: str) -> list:
    offenders = []
    for relative in REGISTRATION_FILES:
        path = os.path.join(repoRoot, relative)
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            content = f.read()
        for match in PASCAL_CONSTANT.finditer(content):
            lineNumber = content.count("\n", 0, match.start()) + 1
            offenders.append(
                f"{relative}:{lineNumber}: PascalCase binding constant "
                f"value '{match.group(1)}'"
            )
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            previous = ""
            for lineNumber, line in enumerate(f, start=1):
                # Wrapped registrations may put the name on the next line.
                inContext = REGISTRATION_CONTEXT.search(
                    line
                ) or REGISTRATION_CONTEXT.search(previous)
                previous = line
                if not inContext:
                    continue
                for match in QUOTED_PASCAL.finditer(line):
                    offenders.append(
                        f"{relative}:{lineNumber}: PascalCase binding "
                        f"registration '{match.group(1)}': {line.strip()}"
                    )
    return offenders


def main() -> int:
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("repoRoot", nargs="?", default=".")
    parser.add_argument(
        "--all",
        dest="allMode",
        action="store_true",
        help="diagnose scripts and src/test, honoring path-scoped fixture exclusions",
    )
    args = parser.parse_args()
    try:
        ValidateExclusions()
    except ValueError as error:
        print(f"invalid Lua binding exclusion metadata: {error}", file=sys.stderr)
        return 1
    offenders = UsageOffenders(args.repoRoot, allMode=args.allMode) + CasingOffenders(
        args.repoRoot
    )
    if offenders:
        for offender in offenders:
            print(offender)
        print(f"{len(offenders)} binding-usage offender(s) found")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
