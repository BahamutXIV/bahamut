#!/usr/bin/env python3
"""Build declaration-only LuaLS specs from data/lua_bindings.json.

Generated specs are routed by where their bindings are registered: a class
whose registrations all sit under src/test is a harness surface and lands in
scripts/specs/test/generated, everything else in
scripts/specs/generated. The two roots are separate namespaces, so a test
class and a production class may share an output filename.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import re
import sys

from tools.ci.lua_binding_inventory import Registration, collect_inventory

from . import common

SCHEMA_VERSION = 1
IDENTIFIER_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")
OUTPUT_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*\.lua$")
WINDOWS_RESERVED_NAMES = {
    "con",
    "prn",
    "aux",
    "nul",
    *(f"com{index}" for index in range(1, 10)),
    *(f"lpt{index}" for index in range(1, 10)),
}
SCOPES = {"production", "test"}
KINDS = {"function", "field"}


class DescriptorError(ValueError):
    """Raised when the authored binding descriptor is invalid."""


def require_object(value: object, location: str) -> dict:
    if not isinstance(value, dict):
        raise DescriptorError(f"{location} must be an object")
    return value


def require_keys(
    value: dict, required: set[str], optional: set[str], location: str
) -> None:
    missing = sorted(required - value.keys())
    unknown = sorted(value.keys() - required - optional)
    if missing:
        raise DescriptorError(f"{location} missing keys: {', '.join(missing)}")
    if unknown:
        raise DescriptorError(f"{location} has unknown keys: {', '.join(unknown)}")


def require_string(value: object, location: str) -> str:
    if not isinstance(value, str) or not value:
        raise DescriptorError(f"{location} must be a non-empty string")
    if "\n" in value or "\r" in value:
        raise DescriptorError(f"{location} must be one line")
    try:
        value.encode("ascii")
    except UnicodeEncodeError as error:
        raise DescriptorError(f"{location} must be ASCII") from error
    return value


def require_identifier(value: object, location: str) -> str:
    identifier = require_string(value, location)
    if IDENTIFIER_RE.fullmatch(identifier) is None:
        raise DescriptorError(f"{location} must be a Lua identifier")
    return identifier


def validate_parameter(value: object, location: str) -> dict:
    parameter = require_object(value, location)
    require_keys(parameter, {"name", "type", "optional"}, set(), location)
    require_identifier(parameter["name"], f"{location}.name")
    require_string(parameter["type"], f"{location}.type")
    if not isinstance(parameter["optional"], bool):
        raise DescriptorError(f"{location}.optional must be a boolean")
    return parameter


def validate_return(value: object, location: str) -> dict:
    result = require_object(value, location)
    require_keys(result, {"type"}, {"name"}, location)
    require_string(result["type"], f"{location}.type")
    if "name" in result:
        require_identifier(result["name"], f"{location}.name")
    return result


def validate_signature(value: object, location: str) -> dict:
    signature = require_object(value, location)
    require_keys(signature, {"parameters", "returns"}, set(), location)
    if not isinstance(signature["parameters"], list):
        raise DescriptorError(f"{location}.parameters must be an array")
    if not isinstance(signature["returns"], list):
        raise DescriptorError(f"{location}.returns must be an array")
    parameter_names = set()
    for parameter_index, raw_parameter in enumerate(signature["parameters"]):
        parameter = validate_parameter(
            raw_parameter, f"{location}.parameters[{parameter_index}]"
        )
        if parameter["name"] in parameter_names:
            raise DescriptorError(
                f"{location} has duplicate parameter {parameter['name']}"
            )
        parameter_names.add(parameter["name"])
    for return_index, raw_return in enumerate(signature["returns"]):
        validate_return(raw_return, f"{location}.returns[{return_index}]")
    return signature


def normalize_registration_kind(registration: Registration) -> str:
    if registration.kind in {"function", "vector"}:
        return "function"
    return registration.kind


def validate_descriptor(descriptor: object, inventory: list[Registration]) -> dict:
    root = require_object(descriptor, "descriptor")
    require_keys(root, {"schema_version", "classes", "bindings"}, set(), "descriptor")
    if (
        type(root["schema_version"]) is not int
        or root["schema_version"] != SCHEMA_VERSION
    ):
        raise DescriptorError(f"descriptor.schema_version must be {SCHEMA_VERSION}")
    if not isinstance(root["classes"], list):
        raise DescriptorError("descriptor.classes must be an array")
    if not isinstance(root["bindings"], list):
        raise DescriptorError("descriptor.bindings must be an array")

    classes = {}
    outputs = set()
    for index, raw_class in enumerate(root["classes"]):
        location = f"descriptor.classes[{index}]"
        item = require_object(raw_class, location)
        require_keys(
            item,
            {"name", "table", "scope", "output"},
            {"notes"},
            location,
        )
        name = require_identifier(item["name"], f"{location}.name")
        require_string(item["table"], f"{location}.table")
        scope = require_string(item["scope"], f"{location}.scope")
        if scope not in SCOPES:
            raise DescriptorError(f"{location}.scope must be production or test")
        output = require_string(item["output"], f"{location}.output")
        if OUTPUT_RE.fullmatch(output) is None:
            raise DescriptorError(f"{location}.output must be a simple Lua filename")
        if output.split(".", maxsplit=1)[0].casefold() in WINDOWS_RESERVED_NAMES:
            raise DescriptorError(f"{location}.output is reserved on Windows")
        if "notes" in item:
            require_string(item["notes"], f"{location}.notes")
        if name in classes:
            raise DescriptorError(f"duplicate class name: {name}")
        # The two generated roots are separate namespaces, so scope is part
        # of the uniqueness key.
        output_key = (scope, output.casefold())
        if output_key in outputs:
            raise DescriptorError(f"duplicate class output: {output}")
        classes[name] = item
        outputs.add(output_key)

    registrations = {}
    for registration in inventory:
        key = (registration.scope, registration.source, registration.name)
        registrations.setdefault(key, set()).add(
            normalize_registration_kind(registration)
        )

    binding_keys = set()
    for index, raw_binding in enumerate(root["bindings"]):
        location = f"descriptor.bindings[{index}]"
        item = require_object(raw_binding, location)
        require_keys(
            item,
            {"owner", "name", "kind", "source"},
            {"notes", "parameters", "returns", "overloads", "type"},
            location,
        )
        owner = require_identifier(item["owner"], f"{location}.owner")
        name = require_identifier(item["name"], f"{location}.name")
        kind = require_string(item["kind"], f"{location}.kind")
        source = require_string(item["source"], f"{location}.source").replace("\\", "/")
        source_path = Path(source)
        if source_path.is_absolute() or ".." in source_path.parts:
            raise DescriptorError(f"{location}.source must be repository-relative")
        item["source"] = source_path.as_posix()
        if owner not in classes:
            raise DescriptorError(f"{location}.owner names unknown class {owner}")
        if kind not in KINDS:
            raise DescriptorError(f"{location}.kind must be function or field")
        if "notes" in item:
            require_string(item["notes"], f"{location}.notes")

        descriptor_key = (owner, name)
        if descriptor_key in binding_keys:
            raise DescriptorError(f"duplicate binding: {owner}.{name}")
        binding_keys.add(descriptor_key)

        if kind == "function":
            if "type" in item:
                raise DescriptorError(f"{location}.type is only valid for fields")
            validate_signature(
                {
                    "parameters": item.get("parameters"),
                    "returns": item.get("returns"),
                },
                location,
            )
            overloads = item.get("overloads", [])
            if not isinstance(overloads, list):
                raise DescriptorError(f"{location}.overloads must be an array")
            for overload_index, raw_overload in enumerate(overloads):
                validate_signature(
                    raw_overload, f"{location}.overloads[{overload_index}]"
                )
        else:
            if any(key in item for key in ("parameters", "returns", "overloads")):
                raise DescriptorError(
                    f"{location} signature keys are only valid for functions"
                )
            require_string(item.get("type"), f"{location}.type")

        owner_scope = classes[owner]["scope"]
        inventory_key = (owner_scope, source_path.as_posix(), name)
        available_kinds = registrations.get(inventory_key, set())
        if kind not in available_kinds and "member" not in available_kinds:
            raise DescriptorError(
                f"{location} does not match a {kind} registration in {source}"
            )

    # collect_inventory stamps a registration's scope from where it was found -
    # test only under src/test, production everywhere else under src - and the
    # per-binding check above rejects any binding whose owner scope does not
    # match its source. Scope therefore already names the registration root.
    for item in classes.values():
        item["generated_subdir"] = "test" if item["scope"] == "test" else ""

    return root


def render_signature(signature: dict) -> str:
    parameters = []
    for parameter in signature["parameters"]:
        suffix = "?" if parameter["optional"] else ""
        parameters.append(f"{parameter['name']}{suffix}: {parameter['type']}")
    function_type = f"fun({', '.join(parameters)})"
    if signature["returns"]:
        return_types = ", ".join(result["type"] for result in signature["returns"])
        function_type += f": {return_types}"
    return function_type


def render_function_type(binding: dict) -> str:
    signatures = [binding, *binding.get("overloads", [])]
    return "|".join(render_signature(signature) for signature in signatures)


def render_class(class_descriptor: dict, bindings: list[dict]) -> str:
    lines = [
        "---@meta\n",
        "-----------------------------------\n",
        f"-- Binding Spec: {class_descriptor['name']}\n",
        "-- Generated by tools/codegen/build_lua_specs.py. Do not edit.\n",
        "-- Source: data/lua_bindings.json\n",
        f"-- Runtime table: {class_descriptor['table']}\n",
    ]
    notes = class_descriptor.get("notes")
    if notes:
        lines.append(f"-- {notes}\n")
    lines.append("-----------------------------------\n")
    lines.append("\n")
    lines.append(f"---@class {class_descriptor['name']}\n")
    for binding in bindings:
        lines.append(f"-- Registration: {binding['source']}\n")
        annotation_type = (
            render_function_type(binding)
            if binding["kind"] == "function"
            else binding["type"]
        )
        note = f" # {binding['notes']}" if binding.get("notes") else ""
        lines.append(f"---@field {binding['name']} {annotation_type}{note}\n")
    return "".join(lines)


def build_targets(root: Path, descriptor: object | None = None) -> dict[Path, str]:
    if descriptor is None:
        descriptor_path = root / "data" / "lua_bindings.json"
        descriptor = json.loads(descriptor_path.read_text(encoding="utf-8"))
    validated = validate_descriptor(descriptor, collect_inventory(root))
    targets = {}
    for class_descriptor in sorted(
        validated["classes"], key=lambda item: (item["output"], item["name"])
    ):
        bindings = sorted(
            (
                binding
                for binding in validated["bindings"]
                if binding["owner"] == class_descriptor["name"]
            ),
            key=lambda item: (item["name"], item["kind"]),
        )
        path = (
            generated_root(root, class_descriptor["generated_subdir"])
            / class_descriptor["output"]
        )
        targets[path] = render_class(class_descriptor, bindings)
    return targets


def generated_root(root: Path, subdir: str) -> Path:
    if subdir:
        return root / "scripts" / "specs" / subdir / "generated"
    return root / "scripts" / "specs" / "generated"


def find_orphaned_outputs(root: Path, targets: dict[Path, str]) -> list[Path]:
    expected = {path.resolve() for path in targets}
    orphans = []
    for subdir in ("", "test"):
        directory = generated_root(root, subdir)
        if not directory.is_dir():
            continue
        orphans.extend(
            path
            for path in sorted(directory.glob("*.lua"))
            if path.resolve() not in expected
        )
    return sorted(orphans)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", default=".", help="repository root")
    parser.add_argument(
        "--check", action="store_true", help="verify generated specs without writing"
    )
    args = parser.parse_args(argv)
    root = Path(args.root).resolve()
    try:
        targets = build_targets(root)
    except (DescriptorError, json.JSONDecodeError) as error:
        print(f"lua binding descriptor: {error}", file=sys.stderr)
        return 1
    orphans = find_orphaned_outputs(root, targets)
    if orphans:
        print("STALE (remove orphaned generated Lua specs):", file=sys.stderr)
        for path in orphans:
            print(f"  {path.relative_to(root)}", file=sys.stderr)
        return 1
    return common.write_or_check(
        targets,
        args.check,
        root,
        "python -m tools.codegen.build_lua_specs",
    )


if __name__ == "__main__":
    raise SystemExit(main())
