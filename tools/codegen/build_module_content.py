#!/usr/bin/env python3
"""Build the C++ content tables declared by listed content modules.

Reads the effective module manifest (modules/init.txt, then
modules/init.local.txt), loads modules/<name>/module.yaml from each listed
module that has one, validates every row against the retail class, job and
job stone pins, and writes data/module_content.generated.h under the build
tree. A module that is not listed contributes nothing.

Run from repo root:

    python -m tools.codegen.build_module_content --root . --build-dir build
"""

from __future__ import annotations

import argparse
import hashlib
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, NoReturn

import yaml

from ..module_manifest import ReadModuleList
from .enum_pins import load_pin_section, load_pins

SCHEMA_VERSION = 1
MODULE_CLASS_IDS = (1, 52)
MAX_LEVEL = 50
COMMAND_IDS = (26000, 30095)
JOB_STONE_ITEM_IDS = (2000000, 2999999)
ICON_IDS = (1, 999999)
UNLOCK_QUEST_IDS = (0, 999999999)
INT32 = (-(2**31), 2**31 - 1)
ATTRIBUTES = ("strength", "vitality", "dexterity", "intelligence", "mind", "piety")
FAMILIES = ("ability", "spell", "weaponskill")

# Names and script segments become C++ literals and repository paths.
SAFE_NAME = re.compile(r"[A-Za-z0-9_-]+")

DOCUMENT_KEYS = {"schema_version", "classes", "actions", "traits", "rating_traits"}
CLASS_REQUIRED = {
    "id",
    "name",
    "symbol",
    "growth_class",
    "equipment_class",
    "preview_class",
    "max_level",
    "hp_base",
    "hp_per_level",
    "mp_base",
    "mp_per_level",
}
CLASS_OPTIONAL = {"equipment_job", "attribute_growth_multipliers", "job_stone"}
JOB_STONE_REQUIRED = {"item_id", "icon_id", "name", "minimum_level", "unlock_quest_id"}
JOB_STONE_OPTIONAL = {"job_id"}
ACTION_REQUIRED = {"id", "class_id", "level", "family", "script"}
ACTION_OPTIONAL = {"job_id"}
TRAIT_REQUIRED = {"id", "class_id", "level"}
RATING_TRAIT_REQUIRED = {"class_id", "level"}
RATING_TRAIT_OPTIONAL = {"attack", "accuracy", "critical_power"}


class ModuleContentError(ValueError):
    """A module descriptor or the module manifest failed validation."""


@dataclass(frozen=True)
class RetailIds:
    """Retail identities that module rows must use or must avoid."""

    classes: frozenset[int]
    # Job id -> the base class id it upgrades from.
    jobs: dict[int, int]
    job_stone_items: frozenset[int]


@dataclass
class ModuleContent:
    modules: list[str] = field(default_factory=list)
    classes: list[dict[str, Any]] = field(default_factory=list)
    job_stones: list[dict[str, Any]] = field(default_factory=list)
    actions: list[dict[str, Any]] = field(default_factory=list)
    traits: list[dict[str, Any]] = field(default_factory=list)
    rating_traits: list[dict[str, Any]] = field(default_factory=list)


def load_retail_ids(root: Path) -> RetailIds:
    """Read retail class, job and job stone ids from the tracked pin manifests."""

    class_path = root / "data" / "enums" / "class_name.yaml"
    pins = load_pins(class_path)
    jobs = load_pin_section(class_path, "jobs")
    for job, base in jobs.items():
        if job not in pins or base not in pins:
            raise ModuleContentError(
                f"{class_path.name}: jobs entry {job}: {base} names an unknown pin"
            )
    stone_pins = load_pins(root / "data" / "enums" / "job_stone.yaml")
    return RetailIds(
        classes=frozenset(pin.value for name, pin in pins.items() if name not in jobs),
        jobs={pins[job].value: pins[base].value for job, base in jobs.items()},
        job_stone_items=frozenset(pin.value for pin in stone_pins.values()),
    )


def listed_modules(modules_dir: Path) -> list[str]:
    names = ReadModuleList(modules_dir)
    for name in names:
        # Every listed name becomes a C++ literal, descriptor or not.
        if not name.isascii() or not name.isprintable():
            raise ModuleContentError(
                f"module manifest: module name {name!r} must be printable ASCII"
            )
    return names


class _Rows:
    """Validates the fields of one descriptor row and names it in errors."""

    def __init__(
        self, source: str, where: str, row: Any, required: set[str], optional: set[str]
    ):
        self.source = source
        self.where = where
        if not isinstance(row, dict):
            self.fail(where, "must be a mapping")
        unknown = sorted(str(key) for key in row if key not in required | optional)
        if unknown:
            self.fail(f"{where}.{unknown[0]}", "unknown key")
        missing = sorted(required - set(row))
        if missing:
            self.fail(f"{where}.{missing[0]}", "required key is missing")
        self.row = row

    def fail(self, where: str, message: str) -> NoReturn:
        raise ModuleContentError(f"{self.source}: {where}: {message}")

    def has(self, key: str) -> bool:
        return key in self.row

    def integer(
        self, key: str, bounds: tuple[int, int], default: int | None = None
    ) -> int:
        value = self.row.get(key, default)
        low, high = bounds
        if type(value) is not int or not low <= value <= high:
            self.fail(f"{self.where}.{key}", f"must be an integer in {low}..{high}")
        return value

    def text(self, key: str) -> str:
        value = self.row[key]
        if (
            not isinstance(value, str)
            or not value.strip()
            or not all(" " <= char <= "~" for char in value)
        ):
            self.fail(f"{self.where}.{key}", "must be non-empty printable ASCII text")
        return value


def _section(source: str, document: dict[str, Any], key: str) -> list[Any]:
    rows = document.get(key, [])
    if not isinstance(rows, list):
        raise ModuleContentError(f"{source}: {key}: must be a list")
    return rows


def _load_descriptor(path: Path, source: str) -> dict[str, Any]:
    try:
        document = yaml.safe_load(path.read_text(encoding="utf-8"))
    except yaml.YAMLError as exc:
        raise ModuleContentError(f"{source}: invalid YAML: {exc}") from exc
    if not isinstance(document, dict):
        raise ModuleContentError(f"{source}: must be a mapping")
    unknown = sorted(str(key) for key in document if key not in DOCUMENT_KEYS)
    if unknown:
        raise ModuleContentError(f"{source}: {unknown[0]}: unknown key")
    version = document.get("schema_version")
    if type(version) is not int or version != SCHEMA_VERSION:
        raise ModuleContentError(
            f"{source}: schema_version: must be {SCHEMA_VERSION}, got {version!r}"
        )
    return document


def _retail_class(rows: _Rows, key: str, retail: RetailIds) -> int:
    value = rows.integer(key, (1, 255))
    if value not in retail.classes:
        rows.fail(f"{rows.where}.{key}", f"{value} is not a retail class id")
    return value


def _claim(
    owners: dict[int, str], value: int, rows: _Rows, key: str, label: str
) -> None:
    prior = owners.get(value)
    if prior is not None:
        rows.fail(
            f"{rows.where}.{key}", f"{label} {value} is already declared by {prior}"
        )
    owners[value] = rows.source


def _read_class(rows: _Rows, retail: RetailIds) -> dict[str, Any]:
    class_id = rows.integer("id", MODULE_CLASS_IDS)
    if class_id in retail.classes or class_id in retail.jobs:
        rows.fail(f"{rows.where}.id", f"{class_id} is a retail class or job id")
    equipment_class = _retail_class(rows, "equipment_class", retail)
    equipment_job = rows.integer("equipment_job", (0, 255), default=0)
    if equipment_job and retail.jobs.get(equipment_job) != equipment_class:
        rows.fail(
            f"{rows.where}.equipment_job",
            f"{equipment_job} is not a retail job of equipment class {equipment_class}",
        )
    multipliers = rows.row.get("attribute_growth_multipliers", {})
    if not isinstance(multipliers, dict):
        rows.fail(f"{rows.where}.attribute_growth_multipliers", "must be a mapping")
    for key, value in multipliers.items():
        where = f"{rows.where}.attribute_growth_multipliers.{key}"
        if key not in ATTRIBUTES:
            rows.fail(where, "unknown key")
        if type(value) not in (int, float) or not 0 < value <= 2:
            rows.fail(where, "must be a number in (0, 2]")
    return {
        "id": class_id,
        "name": rows.text("name"),
        "symbol": rows.text("symbol"),
        "growthClass": _retail_class(rows, "growth_class", retail),
        "equipmentClass": equipment_class,
        "equipmentJob": equipment_job,
        "previewClass": _retail_class(rows, "preview_class", retail),
        "maxLevel": rows.integer("max_level", (1, MAX_LEVEL)),
        "hpBase": rows.integer("hp_base", (0, INT32[1])),
        "hpPerLevel": rows.integer("hp_per_level", (0, INT32[1])),
        "mpBase": rows.integer("mp_base", (0, INT32[1])),
        "mpPerLevel": rows.integer("mp_per_level", (0, INT32[1])),
        "attributeGrowthMultipliers": [
            float(multipliers.get(key, 0)) for key in ATTRIBUTES
        ],
    }


def _read_job_stone(
    rows: _Rows,
    module_class: dict[str, Any],
    module_class_ids: set[int],
    retail: RetailIds,
) -> dict[str, Any]:
    item_id = rows.integer("item_id", JOB_STONE_ITEM_IDS)
    if item_id in retail.job_stone_items:
        rows.fail(f"{rows.where}.item_id", f"{item_id} is a retail job stone")
    class_id = module_class["id"]
    job_id = rows.integer("job_id", MODULE_CLASS_IDS, default=class_id)
    if job_id != class_id and (
        job_id in retail.classes or job_id in retail.jobs or job_id in module_class_ids
    ):
        rows.fail(f"{rows.where}.job_id", f"{job_id} is already a class or job id")
    return {
        "classId": class_id,
        "jobId": job_id,
        "minimumLevel": rows.integer("minimum_level", (1, module_class["maxLevel"])),
        "itemId": item_id,
        "iconId": rows.integer("icon_id", ICON_IDS),
        "unlockQuestId": rows.integer("unlock_quest_id", UNLOCK_QUEST_IDS),
        "name": rows.text("name"),
    }


def _class_level(rows: _Rows, classes: dict[int, dict[str, Any]]) -> tuple[int, int]:
    class_id = rows.integer("class_id", MODULE_CLASS_IDS)
    module_class = classes.get(class_id)
    if module_class is None:
        rows.fail(
            f"{rows.where}.class_id", f"{class_id} is not a class of a listed module"
        )
    return class_id, rows.integer("level", (1, module_class["maxLevel"]))


def _read_script(rows: _Rows, module: str) -> str:
    script = rows.row["script"]
    segments = script.split("/") if isinstance(script, str) else []
    if (
        len(segments) < 3
        or segments[0] != "modules"
        or segments[1] != module
        or not all(SAFE_NAME.fullmatch(segment) for segment in segments[2:])
    ):
        rows.fail(
            f"{rows.where}.script",
            f"must be modules/{module}/<path> using letters, digits, '_' and '-' "
            "segments, with no '..' or extension",
        )
    return script


def collect_module_content(modules_dir: Path, retail: RetailIds) -> ModuleContent:
    """Validate the descriptors of every listed module and return their rows."""

    content = ModuleContent(modules=listed_modules(modules_dir))
    descriptors: list[tuple[str, str, dict[str, Any]]] = []
    for module in content.modules:
        path = modules_dir / module / "module.yaml"
        if path.is_file():
            source = f"modules/{module}/module.yaml"
            # Only a module with a descriptor names script paths under its folder.
            if not SAFE_NAME.fullmatch(module):
                raise ModuleContentError(
                    f"{source}: module name {module!r} must use only letters, "
                    "digits, '_' and '-' to carry a descriptor"
                )
            descriptors.append((module, source, _load_descriptor(path, source)))

    classes: dict[int, dict[str, Any]] = {}
    class_owners: dict[int, str] = {}
    class_rows: list[tuple[_Rows, dict[str, Any]]] = []
    for _, source, document in descriptors:
        for index, row in enumerate(_section(source, document, "classes")):
            rows = _Rows(
                source, f"classes[{index}]", row, CLASS_REQUIRED, CLASS_OPTIONAL
            )
            module_class = _read_class(rows, retail)
            _claim(class_owners, module_class["id"], rows, "id", "class")
            classes[module_class["id"]] = module_class
            class_rows.append((rows, module_class))
            content.classes.append(module_class)

    job_owners: dict[int, str] = {}
    item_owners: dict[int, str] = {}
    for class_row, module_class in class_rows:
        if not class_row.has("job_stone"):
            continue
        rows = _Rows(
            class_row.source,
            f"{class_row.where}.job_stone",
            class_row.row["job_stone"],
            JOB_STONE_REQUIRED,
            JOB_STONE_OPTIONAL,
        )
        stone = _read_job_stone(rows, module_class, set(classes), retail)
        _claim(item_owners, stone["itemId"], rows, "item_id", "job stone item")
        _claim(job_owners, stone["jobId"], rows, "job_id", "job")
        content.job_stones.append(stone)

    # Actions and traits share the client command id space.
    command_owners: dict[int, str] = {}
    for module, source, document in descriptors:
        for index, row in enumerate(_section(source, document, "actions")):
            rows = _Rows(
                source, f"actions[{index}]", row, ACTION_REQUIRED, ACTION_OPTIONAL
            )
            action_id = rows.integer("id", COMMAND_IDS)
            class_id, level = _class_level(rows, classes)
            family = rows.row["family"]
            if family not in FAMILIES:
                rows.fail(
                    f"{rows.where}.family", "must be one of " + ", ".join(FAMILIES)
                )
            job_id = (
                rows.integer("job_id", MODULE_CLASS_IDS) if rows.has("job_id") else 0
            )
            if job_id and not any(
                stone["jobId"] == job_id and stone["classId"] == class_id
                for stone in content.job_stones
            ):
                rows.fail(
                    f"{rows.where}.job_id",
                    f"{job_id} is not the job of a job stone for class {class_id}",
                )
            script = _read_script(rows, module)
            _claim(command_owners, action_id, rows, "id", "command")
            content.actions.append(
                {
                    "id": action_id,
                    "classId": class_id,
                    "level": level,
                    "family": family,
                    "script": script,
                    "jobId": job_id,
                }
            )

        for index, row in enumerate(_section(source, document, "traits")):
            rows = _Rows(source, f"traits[{index}]", row, TRAIT_REQUIRED, set())
            trait_id = rows.integer("id", COMMAND_IDS)
            class_id, level = _class_level(rows, classes)
            _claim(command_owners, trait_id, rows, "id", "command")
            content.traits.append({"id": trait_id, "classId": class_id, "level": level})

        for index, row in enumerate(_section(source, document, "rating_traits")):
            rows = _Rows(
                source,
                f"rating_traits[{index}]",
                row,
                RATING_TRAIT_REQUIRED,
                RATING_TRAIT_OPTIONAL,
            )
            class_id, level = _class_level(rows, classes)
            content.rating_traits.append(
                {
                    "classId": class_id,
                    "level": level,
                    "attack": rows.integer("attack", INT32, default=0),
                    "accuracy": rows.integer("accuracy", INT32, default=0),
                    "criticalPower": rows.integer("critical_power", INT32, default=0),
                }
            )

    return content


def _cpp_value(value: Any) -> str:
    if isinstance(value, str):
        # Validated text is printable ASCII, so only these two need escapes.
        return '"' + value.replace("\\", "\\\\").replace('"', '\\"') + '"'
    if isinstance(value, list):
        return "{ " + ", ".join(repr(item) for item in value) + " }"
    return str(value)


def _render_table(
    lines: list[str], type_name: str, variable: str, rows: list[dict[str, Any]]
) -> None:
    if not rows:
        lines.append(f"inline constexpr std::array<{type_name}, 0> {variable}{{}};\n\n")
        return
    lines.append(
        f"inline constexpr std::array<{type_name}, {len(rows)}> {variable} = {{\n"
    )
    for row in rows:
        # Every member is named, in declaration order, so no row relies on a
        # default and a reordered struct fails to compile.
        lines.append(f"    {type_name}{{\n")
        for key, value in row.items():
            lines.append(f"        .{key} = {_cpp_value(value)},\n")
        lines.append("    },\n")
    lines.append("};\n\n")


def render_header(content: ModuleContent) -> str:
    lines = [
        "#pragma once\n",
        "// GENERATED by tools/codegen/build_module_content.py from the module manifest\n",
        "// and the listed modules/<name>/module.yaml files. Do not edit.\n",
        "// data/module_content.h includes this after the row types.\n\n",
        "namespace bahamut::content\n",
        "{\n\n",
    ]
    if content.modules:
        lines.append(
            f"inline constexpr std::array<std::string_view, {len(content.modules)}> "
            "kEnabledModules = {\n"
        )
        lines.extend(f"    {_cpp_value(name)},\n" for name in content.modules)
        lines.append("};\n\n")
    else:
        lines.append(
            "inline constexpr std::array<std::string_view, 0> kEnabledModules{};\n\n"
        )
    _render_table(lines, "ModuleClass", "kModuleClasses", content.classes)
    _render_table(lines, "ModuleJobStone", "kModuleJobStones", content.job_stones)
    _render_table(lines, "ModuleAction", "kModuleActions", content.actions)
    _render_table(lines, "ModuleTrait", "kModuleTraits", content.traits)
    _render_table(
        lines, "ModuleRatingTrait", "kModuleRatingTraits", content.rating_traits
    )
    lines.append("} // namespace bahamut::content\n")
    return "".join(lines)


def _fingerprint(root: Path, modules: list[str]) -> str:
    inputs = [
        ("generator", Path(__file__).resolve()),
        (
            "module_manifest",
            Path(__file__).resolve().parent.parent / "module_manifest.py",
        ),
        ("enum_pins", Path(__file__).resolve().parent / "enum_pins.py"),
        ("class_name", root / "data" / "enums" / "class_name.yaml"),
        ("job_stone", root / "data" / "enums" / "job_stone.yaml"),
        ("init.txt", root / "modules" / "init.txt"),
        ("init.local.txt", root / "modules" / "init.local.txt"),
    ]
    inputs += [
        (f"{name}/module.yaml", root / "modules" / name / "module.yaml")
        for name in modules
    ]
    digest = hashlib.sha256()
    for label, path in inputs:
        digest.update(label.encode("utf-8") + b"\0")
        # A missing manifest or descriptor is an input state of its own.
        digest.update(path.read_bytes() if path.is_file() else b"<absent>")
        digest.update(b"\0")
    return digest.hexdigest()


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build the content module C++ tables")
    parser.add_argument("--root", default=".", help="repo root")
    parser.add_argument("--build-dir", required=True)
    args = parser.parse_args(argv)

    root = Path(args.root).resolve()
    build_dir = Path(args.build_dir).resolve()
    output = build_dir / "generated" / "data" / "module_content.generated.h"
    stamp = build_dir / "generated" / ".module_content_codegen.stamp"
    try:
        fingerprint = _fingerprint(root, listed_modules(root / "modules"))
        if (
            output.exists()
            and stamp.exists()
            and stamp.read_text(encoding="utf-8").strip() == fingerprint
        ):
            return 0
        content = collect_module_content(root / "modules", load_retail_ids(root))
    except ValueError as exc:
        print(f"module content validation failed: {exc}", file=sys.stderr)
        return 1

    header = render_header(content)
    output.parent.mkdir(parents=True, exist_ok=True)
    if not output.exists() or output.read_text(encoding="utf-8") != header:
        output.write_text(header, encoding="utf-8", newline="\n")
        print(f"Wrote {output}")
    stamp.write_text(fingerprint + "\n", encoding="utf-8", newline="\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
