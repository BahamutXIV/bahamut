#!/usr/bin/env python3
"""Report tracked scripts/ Lua files that have no source-backed load path.

Run on demand with ``python -m tools.ci.check_script_reachability``. It lists
each tracked ``scripts/**/*.lua`` file outside ``scripts/specs/`` that no load
path reaches, prints a summary line, and exits 0; it fails only when git
cannot enumerate the tracked scripts. It never edits the working tree.

The load paths are: direct and recursive startup roots from the Lua host; the
five recursive actor-template roots plus dynamic base and director roots;
optional root ``global.lua``; mapped zone ``Zone.lua`` and
``DefaultActions.lua`` files plus recursive zone NPC files; the direct GM
command scan; recursive executable test files; exact command and action names
from static actors and battle registries/fallbacks; the exact effect-id
mapping; exact instance lookup values and the zone-relative fallback;
actor-child mob paths derived from current group and spawn tables; literal
``require`` closure using the runtime's ``package.path`` semantics; and
literal ``dofile``/``loadfile`` closure from executable entries.
"""

from __future__ import annotations

import argparse
import csv
import json
from pathlib import Path
import re
import yaml
import subprocess
import sys


STARTUP_DIRECT_ROOTS = (
    "enum",
    "utils",
    "data",
    "combat/basic",
    "combat",
)
STARTUP_RECURSIVE_ROOTS = ("globals", "quests", "guildleves")
ACTOR_TEMPLATE_ROOTS = ("populace", "object", "mapobj", "retainer", "mob")


def _normal(path: str | Path) -> str:
    return str(path).replace("\\", "/").lstrip("./")


def _lua_path(path: str) -> str:
    path = _normal(path)
    return path if path.endswith(".lua") else path + ".lua"


def _read(path: Path) -> str:
    try:
        return path.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return ""


def _source(repo_root: Path, relative: str) -> str:
    return _read(repo_root / relative)


def _tracked_scripts(repo_root: Path) -> list[str]:
    try:
        result = subprocess.run(
            ["git", "-C", str(repo_root), "ls-files", "-z", "--", "scripts"],
            check=True,
            capture_output=True,
        )
        paths = [item.decode("utf-8") for item in result.stdout.split(b"\0") if item]
    except (OSError, subprocess.CalledProcessError) as error:
        raise RuntimeError(
            "cannot enumerate tracked scripts with git ls-files"
        ) from error
    return sorted(set(paths))


class Reachability:
    def __init__(self, tracked: list[str]) -> None:
        self.tracked = set(tracked)
        self.reachable: set[str] = set()

    def mark(self, path: str | Path) -> None:
        path = _normal(path)
        if not path.startswith("scripts/"):
            path = "scripts/" + path
        if path in self.tracked:
            self.reachable.add(path)

    @property
    def orphans(self) -> list[str]:
        return sorted(
            path
            for path in self.tracked - self.reachable
            if path.endswith(".lua") and not path.startswith("scripts/specs/")
        )


def _mark_files_under(
    result: Reachability,
    scripts_root: Path,
    relative: str,
    recursive: bool,
) -> None:
    root = scripts_root / relative
    if not root.is_dir():
        return
    iterator = root.rglob("*") if recursive else root.glob("*")
    for path in iterator:
        if path.is_file() and path.suffix == ".lua":
            result.mark(path.relative_to(scripts_root))


def _extract_zone_layouts(repo_root: Path) -> dict[str, str]:
    text = _source(repo_root, "src/map/lua/lua_host_runtime.cpp")
    return {
        zone: layout
        for zone, layout in re.findall(r'"([^"]+)"\s*,\s*"(zones/[^"]+)"', text)
    }


def _extract_paths(text: str, prefix: str) -> set[str]:
    return {
        _lua_path(match)
        for match in re.findall(r'"(' + re.escape(prefix) + r'[^"\r\n]*)"', text)
    }


def _extract_static_class_paths(repo_root: Path) -> list[str]:
    try:
        data = json.loads(_source(repo_root, "data/staticactor_class_paths.json"))
    except (json.JSONDecodeError, TypeError):
        return []
    return [str(record.get("classPath", "")) for record in data.get("records", [])]


def _command_paths(repo_root: Path) -> set[str]:
    paths: set[str] = set()
    for class_path in _extract_static_class_paths(repo_root):
        if "/Command/" in class_path or class_path.startswith("/Command/"):
            name = class_path.rsplit("/", 1)[-1]
            if name:
                paths.add(_lua_path("commands/client/" + name))
    return paths


def _effect_paths(repo_root: Path) -> set[str]:
    text = _source(repo_root, "data/status_effects.yaml")
    names = re.findall(
        r'\{\s*name:\s*"([A-Z0-9_]+)",\s*value:\s*\d+,\s*script:\s*(?:leaf|modifier)',
        text,
    )
    return {_lua_path("effects/" + name.lower()) for name in names}


def _battle_action_paths(repo_root: Path) -> set[str]:
    paths: set[str] = set()
    for relative in (
        "src/map/lua/lua_battle_command.cpp",
        "src/map/lua/lua_mob_battle_command.cpp",
        "src/map/battle/battle_command_registry.cpp",
        "src/map/gathering/gathering_actions.generated.inc",
        "src/map/ability.generated.inc",
        "src/map/mobskill.generated.inc",
        "src/map/spell.generated.inc",
        "src/map/weapon_skill.generated.inc",
    ):
        paths.update(_extract_paths(_source(repo_root, relative), "actions/"))
    register_pattern = re.compile(
        r"registerBattleCommand\s*\(.*?['\"](actions/[^'\"]+)['\"]\s*\)",
        re.DOTALL,
    )
    tests_root = repo_root / "scripts/tests"
    if tests_root.is_dir():
        for path in tests_root.rglob("*.lua"):
            paths.update(
                _lua_path(match) for match in register_pattern.findall(_read(path))
            )
    return paths


def _sql_variables(text: str) -> dict[str, str]:
    return {
        "@" + name.upper(): value
        for name, value in re.findall(
            r"^SET\s+@([A-Za-z][A-Za-z0-9_]*)\s*=\s*(-?\d+)\s*;$",
            text,
            re.IGNORECASE | re.MULTILINE,
        )
    }


def _sql_values(line: str, variables: dict[str, str] | None = None) -> list[str]:
    marker = re.search(r"\bVALUES\s*\((.*)\)\s*;", line, re.IGNORECASE)
    if not marker:
        return []
    try:
        values = next(csv.reader([marker.group(1)], quotechar="'", doublequote=True))
        cleaned = [value.strip().strip("'").strip('"') for value in values]
        if variables:
            return [variables.get(value.upper(), value) for value in cleaned]
        return cleaned
    except (csv.Error, StopIteration):
        return []


def _sql_column_positions(text: str, table: str) -> dict[str, int]:
    match = re.search(
        rf"CREATE TABLE(?: IF NOT EXISTS)?\s+`?{re.escape(table)}`?\s*\((.*?)\)\s*ENGINE",
        text,
        re.IGNORECASE | re.DOTALL,
    )
    if not match:
        return {}
    columns = re.findall(r"^\s*`([^`]+)`\s+", match.group(1), re.MULTILINE)
    return {name: index for index, name in enumerate(columns)}


def _zone_ids(repo_root: Path) -> dict[int, str]:
    zones: dict[int, str] = {}
    text = _source(repo_root, "sql/zones.sql")
    columns = _sql_column_positions(text, "zones")
    id_index = columns.get("id")
    name_index = columns.get("zone_name")
    if id_index is None or name_index is None:
        return zones
    variables = _sql_variables(text)
    for line in text.splitlines():
        if not re.search(r"INSERT\s+INTO\s+zones\s+VALUES", line, re.IGNORECASE):
            continue
        values = _sql_values(line, variables)
        if (
            len(values) > max(id_index, name_index)
            and values[id_index].isdigit()
            and values[name_index].strip()
        ):
            zones[int(values[id_index])] = values[name_index].strip()
    return zones


def _add_mob_actor_paths(
    paths: set[str],
    layout: str,
    actor_name: str,
    private_area: str,
    private_level: str,
) -> None:
    actor_name = actor_name.replace("-", "_")
    paths.add(_lua_path(layout + "/mobs/" + actor_name))
    if not private_area or not re.fullmatch(r"-?\d+", private_level):
        return
    private_area = private_area.removeprefix("PrivateArea")
    paths.add(
        _lua_path(
            layout + "/mobs/" + actor_name + "_" + private_area + "_" + private_level
        )
    )


def _mob_paths(repo_root: Path, layouts: dict[str, str]) -> set[str]:
    paths: set[str] = set()
    zone_ids = _zone_ids(repo_root)
    for file in sorted((repo_root / "data/zones").glob("*/mobs.yaml")):
        document = yaml.safe_load(file.read_text(encoding="utf-8"))
        for spawn_id, spawn in document["spawns"].items():
            template = document["templates"][spawn["template"]]
            attributes = template["attributes"]
            layout = layouts.get(zone_ids.get(int(spawn_id) // 1000, ""))
            if layout:
                _add_mob_actor_paths(
                    paths,
                    layout,
                    spawn["unique_id"],
                    attributes.get("private_area_name", ""),
                    str(attributes.get("private_area_level", 0)),
                )

    class_text = _source(repo_root, "sql/actor_class.sql")
    mob_class_ids = {
        int(actor_class_id)
        for actor_class_id, class_path in re.findall(
            r"INSERT\s+INTO\s+actor_class\s+VALUES\s*\(\s*(\d+)\s*,\s*'([^']+)'",
            class_text,
            re.IGNORECASE,
        )
        if class_path.casefold().startswith("/chara/npc/monster/")
    }
    static_text = _source(repo_root, "sql/actor_spawn_locations.sql")
    static_columns = _sql_column_positions(static_text, "actor_spawn_locations")
    actor_class_index = static_columns.get("actor_class_id")
    static_unique_index = static_columns.get("unique_id")
    static_zone_index = static_columns.get("zone_id")
    static_private_area_index = static_columns.get("private_area_name")
    static_private_level_index = static_columns.get("private_area_level")
    if (
        actor_class_index is not None
        and static_unique_index is not None
        and static_zone_index is not None
        and static_private_area_index is not None
        and static_private_level_index is not None
    ):
        for line in static_text.splitlines():
            if not re.search(
                r"INSERT\s+INTO\s+`?actor_spawn_locations`?\s+VALUES",
                line,
                re.IGNORECASE,
            ):
                continue
            values = _sql_values(line)
            if len(values) <= max(
                actor_class_index,
                static_unique_index,
                static_zone_index,
                static_private_area_index,
                static_private_level_index,
            ):
                continue
            actor_class_id = values[actor_class_index].strip()
            zone_id = values[static_zone_index].strip()
            unique_id = values[static_unique_index].strip()
            if (
                not actor_class_id.isdigit()
                or int(actor_class_id) not in mob_class_ids
                or not zone_id.isdigit()
                or not unique_id
            ):
                continue
            layout = layouts.get(zone_ids.get(int(zone_id), ""))
            if layout:
                _add_mob_actor_paths(
                    paths,
                    layout,
                    unique_id,
                    values[static_private_area_index].strip(),
                    values[static_private_level_index].strip(),
                )
    return paths


def _instance_paths(scripts_root: Path, layouts: dict[str, str]) -> set[str]:
    paths = {"data/instance_routes.lua"}
    lookup = scripts_root / "data/instance_routes.lua"
    text = _read(lookup).partition("bahamut.instance.lookup =")[2].partition("}")[0]
    # Content lookup values are literal script names, not a directory-wide
    # lazy root.  Accept both quoted values and table entries with a path.
    for value in re.findall(r"=\s*['\"]([^'\"]+)['\"]", text):
        if value and not value.startswith("/"):
            paths.add(_lua_path("instances/quests/" + value))
    for layout in layouts.values():
        zone_path = layout.removeprefix("zones/")
        root = scripts_root / "instances/quests" / zone_path
        if not root.is_dir():
            continue
        for path in root.rglob("*.lua"):
            paths.add(_normal(path.relative_to(scripts_root)))
    return paths


def _require_modules(scripts_root: Path, result: Reachability) -> None:
    pending = list(result.reachable)
    seen: set[str] = set()
    pattern = re.compile(
        r"\brequire\s*\(\s*['\"]([^'\"]+)['\"]\s*\)|\brequire\s+['\"]([^'\"]+)['\"]"
    )
    while pending:
        relative = pending.pop()
        if relative in seen:
            continue
        seen.add(relative)
        text = _read(scripts_root.parent / relative)
        for first, second in pattern.findall(text):
            module = first or second
            module = module.replace("\\", "/").replace(".", "/")
            candidates = (
                module if module.endswith(".lua") else module + ".lua",
                module,
            )
            # The scripts root is prepended to package.path; the default
            # "./?.lua" entry also resolves a "scripts/..." name against the
            # repository root, where the services run.
            search_roots = (scripts_root, scripts_root.parent)
            for search_root, candidate in (
                (root, candidate) for candidate in candidates for root in search_roots
            ):
                candidate_path = search_root / candidate
                try:
                    relative_path = candidate_path.resolve().relative_to(
                        scripts_root.resolve()
                    )
                except ValueError:
                    continue
                if relative_path.suffix == ".lua" and candidate_path.is_file():
                    relative = _normal(relative_path)
                    qualified = "scripts/" + relative
                    result.mark(relative)
                    if qualified in result.tracked and qualified not in seen:
                        pending.append(qualified)
                    break


def _literal_file_loads(scripts_root: Path, result: Reachability) -> None:
    pending = list(result.reachable)
    seen: set[str] = set()
    pattern = re.compile(
        r"\b(?:dofile|loadfile)\s*(?:\(\s*)?(?:['\"]([^'\"]+)['\"]|\[\[([^\]]+)\]\]|([A-Za-z_]\w*))\s*\)?"
    )
    scripts_root = scripts_root.resolve()
    while pending:
        qualified = pending.pop()
        if qualified in seen:
            continue
        seen.add(qualified)
        text = _read(scripts_root.parent / qualified)
        assignments = {
            name: value
            for name, value in re.findall(
                r"(?:local\s+)?([A-Za-z_]\w*)\s*=\s*['\"]([^'\"]+)['\"]",
                text,
            )
        }
        for first, second, variable in pattern.findall(text):
            literal = first or second or assignments.get(variable, "")
            if not literal:
                continue
            relative = literal.replace("\\", "/")
            if not relative.startswith("scripts/"):
                continue
            relative = relative[len("scripts/") :]
            if any(part in {"", ".", ".."} for part in relative.split("/")):
                continue
            for candidate in (relative, _lua_path(relative)):
                candidate_path = scripts_root / candidate
                try:
                    relative_path = candidate_path.resolve().relative_to(scripts_root)
                except ValueError:
                    continue
                if relative_path.suffix != ".lua" or not candidate_path.is_file():
                    continue
                normalized = _normal(relative_path)
                target = "scripts/" + normalized
                result.mark(normalized)
                if target in result.tracked and target not in seen:
                    pending.append(target)
                break


def build_reachability(scripts_root: str | Path) -> Reachability:
    scripts_root = Path(scripts_root).resolve()
    repo_root = scripts_root.parent
    tracked = _tracked_scripts(repo_root)
    result = Reachability(tracked)

    for root in STARTUP_DIRECT_ROOTS:
        _mark_files_under(result, scripts_root, root, False)
    for root in STARTUP_RECURSIVE_ROOTS:
        _mark_files_under(result, scripts_root, root, True)
    for root in ACTOR_TEMPLATE_ROOTS:
        _mark_files_under(result, scripts_root, "actor_templates/" + root, True)
    _mark_files_under(result, scripts_root, "base", True)
    _mark_files_under(result, scripts_root, "directors", True)
    result.mark("global.lua")

    layouts = _extract_zone_layouts(repo_root)
    for zone_name in _zone_ids(repo_root).values():
        layout = layouts.get(zone_name)
        if not layout:
            continue
        result.mark(layout + "/Zone.lua")
        result.mark(layout + "/DefaultActions.lua")
        _mark_files_under(result, scripts_root, layout + "/npcs", True)

    _mark_files_under(result, scripts_root, "commands/gm", False)
    _mark_files_under(result, scripts_root, "tests", True)
    for path in _command_paths(repo_root):
        result.mark(path)
    for path in _battle_action_paths(repo_root):
        result.mark(path)
    for path in _effect_paths(repo_root):
        result.mark(path)
    for path in _instance_paths(scripts_root, layouts):
        result.mark(path)
    for path in _mob_paths(repo_root, layouts):
        result.mark(path)
        qualified = "scripts/" + _normal(path)
        if qualified not in result.tracked:
            folded = qualified.casefold()
            for tracked in result.tracked:
                if tracked.casefold() == folded:
                    result.mark(tracked)
    _require_modules(scripts_root, result)
    _literal_file_loads(scripts_root, result)
    return result


def check(scripts_root: str | Path) -> int:
    try:
        result = build_reachability(scripts_root)
    except RuntimeError as error:
        print(error, file=sys.stderr)
        return 1
    orphans = result.orphans
    for path in orphans:
        print(f"{path}: no source-backed load path")
    print(
        f"script reachability: tracked={len(result.tracked)} "
        f"reachable={len(result.reachable)} orphan={len(orphans)}"
    )
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(add_help=True)
    parser.add_argument("scripts_root", nargs="?", default="scripts")
    args = parser.parse_args(argv)
    return check(args.scripts_root)


if __name__ == "__main__":
    sys.exit(main())
