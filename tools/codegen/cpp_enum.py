"""Shared rendering and build-tree writing for pinned C++ enum identities."""

from __future__ import annotations

import hashlib
import os
import pathlib
import re
import sys
from collections.abc import Iterable, Sequence


def cpp_member_name(name: str) -> str:
    """Return the scoped C++ member corresponding to one Lua name."""

    if not re.fullmatch(r"[A-Z][A-Z0-9_]*", name):
        raise ValueError(f"invalid enum member name for C++: {name!r}")
    suffix = "".join(part.title() for part in name.split("_") if part)
    return suffix


def emit_header(
    *,
    source_comment: str,
    class_name: str,
    members: Iterable[tuple[str, int]],
    extra_includes: Sequence[str] = (),
    extra_body: str = "",
) -> str:
    """Render one scoped enum from the same pinned members as Lua.

    ``extra_includes`` and ``extra_body`` add standard includes and further
    declarations after the enum, inside the same namespace.
    """

    lines = [
        "#pragma once\n\n",
        f"// Generated from {source_comment}\n",
        *(f"#include <{name}>\n" for name in sorted(("cstdint", *extra_includes))),
        "\n",
        "namespace bahamut\n",
        "{\n\n",
        f"enum class {class_name} : std::uint32_t\n",
        "{\n",
    ]
    seen_cpp_names: set[str] = set()
    for name, value in members:
        cpp_name = cpp_member_name(name)
        if cpp_name in seen_cpp_names:
            raise ValueError(f"duplicate C++ enum member name {cpp_name}")
        if type(value) is not int or not 0 <= value <= 0xFFFFFFFF:
            raise ValueError(f"invalid C++ enum value for {name!r}: {value!r}")
        seen_cpp_names.add(cpp_name)
        lines.append(f"    {cpp_name} = {value}U,\n")
    lines.append("};\n\n")
    if extra_body:
        lines.append(extra_body)
    lines.append("} // namespace bahamut\n")
    return "".join(lines)


def _fingerprint(root: pathlib.Path, inputs: Iterable[pathlib.Path]) -> str:
    digest = hashlib.sha256()
    for path in inputs:
        resolved = path.resolve()
        digest.update(resolved.relative_to(root).as_posix().encode("utf-8"))
        digest.update(b"\0")
        digest.update(resolved.read_bytes())
        digest.update(b"\0")
    return digest.hexdigest()


def _display_path(path: pathlib.Path, root: pathlib.Path) -> pathlib.Path | str:
    try:
        return path.relative_to(root)
    except ValueError:
        return str(path)


def write_or_check(
    *,
    root: pathlib.Path,
    build_dir: pathlib.Path,
    family: str,
    header: str,
    content: str,
    inputs: Sequence[pathlib.Path],
    check: bool,
    regen_hint: str,
) -> int:
    """Check or update one build-only header and its input fingerprint."""

    generated = build_dir.resolve() / "generated"
    header_path = generated / "data" / "enums" / header
    stamp_path = generated / f".{family}_codegen.stamp"
    fingerprint = _fingerprint(root.resolve(), inputs)
    stamp = f"{fingerprint}\n".encode("utf-8")
    wanted = content.encode("utf-8")

    stale = (
        not header_path.exists()
        or header_path.read_bytes() != wanted
        or not stamp_path.exists()
        or stamp_path.read_bytes() != stamp
    )
    if check:
        if stale:
            print(f"STALE (regenerate with {regen_hint}):", file=sys.stderr)
            if not header_path.exists() or header_path.read_bytes() != wanted:
                print(
                    f"  {_display_path(header_path, root.resolve())}", file=sys.stderr
                )
            if not stamp_path.exists() or stamp_path.read_bytes() != stamp:
                print(f"  {_display_path(stamp_path, root.resolve())}", file=sys.stderr)
            return 1
        return 0

    if not stale:
        # A rule whose output is older than an input reruns on every build under
        # timestamp generators, so a touched input refreshes both outputs.
        newest_input = max(path.stat().st_mtime_ns for path in inputs)
        for output in (header_path, stamp_path):
            if output.stat().st_mtime_ns < newest_input:
                os.utime(output)
        return 0

    header_path.parent.mkdir(parents=True, exist_ok=True)
    # CMake tracks both files as outputs, so rewrite both when stale.
    header_path.write_bytes(wanted)
    stamp_path.write_bytes(stamp)
    print(f"Wrote {_display_path(header_path, root.resolve())}")
    return 0
