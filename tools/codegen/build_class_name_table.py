#!/usr/bin/env python3
"""Emit class_name Lua and build-only C++ identities from data/enums/class_name.yaml.

class_name.yaml extends the ordinary NAME: id pin map with two sidecar
sections: fullNames (client-evidenced display text) and jobs (job
abbreviation -> the base class abbreviation it upgrades from). The pin
manifest is the source; see its meta.source for what is and is not
cross-checked against a client sheet.

Run from repo root:

    python -m tools.codegen.build_class_name_table
    python -m tools.codegen.build_class_name_table --check
    python -m tools.codegen.build_class_name_table --build-dir build --cpp-only
"""

from __future__ import annotations

import argparse
import pathlib
import sys

from . import common
from . import cpp_enum
from .enum_pins import EnumPinError, load_pin_section, load_pins

LUA_HEADER = (
    "-----------------------------------\n"
    "-- Class and Job Identities\n"
    "-- GENERATED from data/enums/class_name.yaml; "
    "names pinned in data/enums/class_name.yaml. Do not edit.\n"
    "-----------------------------------\n"
    "\nbahamut = bahamut or {}\n"
)


def emit_lua(pins_path: pathlib.Path) -> str:
    pins = load_pins(pins_path)
    full_names = load_pin_section(pins_path, "fullNames")
    jobs = load_pin_section(pins_path, "jobs")

    missing_names = sorted(set(pins) - set(full_names))
    if missing_names:
        raise EnumPinError(
            "class_name.yaml: fullNames missing for " + ", ".join(missing_names)
        )
    unknown_job_base = sorted(base for base in jobs.values() if base not in pins)
    if unknown_job_base:
        raise EnumPinError(
            "class_name.yaml: jobs reference unknown base class(es) "
            + ", ".join(unknown_job_base)
        )

    classes = {name: pin for name, pin in pins.items() if name not in jobs}
    job_entries = {name: pin for name, pin in pins.items() if name in jobs}

    out = [LUA_HEADER]
    out.append("\n---@enum bahamut.classId\n")
    out.append("bahamut.classId =\n{\n")
    name_width = max(len(name) for name in pins) + 1
    for name, pin in sorted(pins.items(), key=lambda item: item[1].value):
        out.append(f"    {name:<{name_width}}= {pin.value},\n")
    out.append("}\n")

    out.append("\n---@enum bahamut.jobId\n")
    out.append("bahamut.jobId =\n{\n")
    job_name_width = max(len(name) for name in job_entries) + 1
    for name, pin in sorted(job_entries.items(), key=lambda item: item[1].value):
        out.append(f"    {name:<{job_name_width}}= {pin.value},\n")
    out.append("}\n")

    out.append("\n---@enum bahamut.className\n")
    out.append("bahamut.className =\n{\n")
    id_width = max(len(str(pin.value)) for pin in classes.values())
    for name, pin in sorted(classes.items(), key=lambda item: item[1].value):
        out.append(
            f"    [{pin.value:>{id_width}}] = {{ {name!r}, {full_names[name]!r} }},\n"
        )
    out.append("}\n")

    out.append("\n-- The third field is the job's base class id.\n")
    out.append("---@enum bahamut.jobName\n")
    out.append("bahamut.jobName =\n{\n")
    job_id_width = max(len(str(pin.value)) for pin in job_entries.values())
    for name, pin in sorted(job_entries.items(), key=lambda item: item[1].value):
        base_id = pins[jobs[name]].value
        out.append(
            f"    [{pin.value:>{job_id_width}}] = "
            f"{{ {name!r}, {full_names[name]!r}, {base_id} }},\n"
        )
    out.append("}\n")
    return "".join(out)


def emit_cpp(pins_path: pathlib.Path) -> str:
    pins = load_pins(pins_path)
    return cpp_enum.emit_header(
        source_comment="data/enums/class_name.yaml.",
        class_name="ClassId",
        members=[
            (name, pin.value)
            for name, pin in sorted(pins.items(), key=lambda item: item[1].value)
        ],
    )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Build the class_name Lua enum and build-only C++ identities"
    )
    parser.add_argument("--root", default=".", help="repo root")
    parser.add_argument("--build-dir", default=None)
    parser.add_argument("--cpp-only", action="store_true")
    parser.add_argument(
        "--check",
        action="store_true",
        help="verify the committed Lua matches data/enums/class_name.yaml; do not write",
    )
    args = parser.parse_args(argv)

    root = pathlib.Path(args.root).resolve()
    pins_path = root / "data" / "enums" / "class_name.yaml"
    out_path = root / "scripts" / "enum" / "class_name.lua"

    if args.cpp_only:
        if not args.build_dir:
            parser.error("--cpp-only requires --build-dir")
        try:
            content = emit_cpp(pins_path)
        except EnumPinError as exc:
            print(f"class_name pin validation failed: {exc}", file=sys.stderr)
            return 1
        return cpp_enum.write_or_check(
            root=root,
            build_dir=pathlib.Path(args.build_dir),
            family="class_name",
            header="class_name.h",
            content=content,
            inputs=(
                pathlib.Path(__file__),
                pathlib.Path(cpp_enum.__file__),
                root / "tools" / "codegen" / "common.py",
                root / "tools" / "codegen" / "enum_pins.py",
                pins_path,
            ),
            check=args.check,
            regen_hint="python -m tools.codegen.build_class_name_table --cpp-only",
        )

    try:
        want = emit_lua(pins_path)
    except EnumPinError as exc:
        print(f"class_name pin validation failed: {exc}", file=sys.stderr)
        return 1

    return common.write_or_check(
        {out_path: want},
        args.check,
        root,
        "python -m tools.codegen.build_class_name_table",
    )


if __name__ == "__main__":
    sys.exit(main())
