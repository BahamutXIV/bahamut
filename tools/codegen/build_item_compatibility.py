#!/usr/bin/env python3
"""Build the C++ item compatibility eligibility table.

The checked-in YAML stores the retail matrix as readable compatibility keys and
the skill ids whose matrix cells are nonzero, with the subset whose cells are
100. C++ consumes compact bit masks generated under the build tree.
"""

from __future__ import annotations

import argparse
import hashlib
import pathlib
import sys
from typing import Any

import yaml


SKILL_COUNT = 44
ROW_COUNT = 219


def load_catalog(path: pathlib.Path) -> dict[str, Any]:
    document = yaml.safe_load(path.read_text(encoding="utf-8"))
    if not isinstance(document, dict) or document.get("schemaVersion") != 1:
        raise ValueError(f"{path}: expected schemaVersion 1 mapping")

    skills = document.get("skills")
    if not isinstance(skills, list) or len(skills) != SKILL_COUNT:
        raise ValueError(f"{path}: expected {SKILL_COUNT} skills")
    skill_ids = [int(skill["id"]) for skill in skills]
    if skill_ids != list(range(1, SKILL_COUNT + 1)):
        raise ValueError(f"{path}: skills must enumerate ids 1..{SKILL_COUNT}")
    if any(
        not isinstance(skill.get("name"), str) or not skill["name"] for skill in skills
    ):
        raise ValueError(f"{path}: every skill needs a non-empty name")

    rows = document.get("rows")
    if not isinstance(rows, list) or len(rows) != ROW_COUNT:
        raise ValueError(f"{path}: expected {ROW_COUNT} compatibility rows")
    keys: list[int] = []
    for row in rows:
        if not isinstance(row, dict):
            raise ValueError(f"{path}: compatibility rows must be mappings")
        key = int(row["compatibility"])
        eligible = row["eligibleSkills"]
        if not isinstance(eligible, list) or eligible != sorted(set(eligible)):
            raise ValueError(
                f"{path}: row {key} has unsorted or duplicate eligible skills"
            )
        if any(
            not isinstance(skill, int) or not 1 <= skill <= SKILL_COUNT
            for skill in eligible
        ):
            raise ValueError(f"{path}: row {key} has an out-of-range skill")
        full = row["fullSkills"]
        if full != sorted(set(full)) or not set(full) <= set(eligible):
            raise ValueError(f"{path}: row {key} has full skills that are not eligible")
        keys.append(key)
    if keys != sorted(set(keys)):
        raise ValueError(f"{path}: compatibility keys must be unique and sorted")
    return document


def _mask(skills: list[int]) -> int:
    result = 0
    for skill in skills:
        result |= 1 << (skill - 1)
    return result


def render_header(document: dict[str, Any]) -> str:
    lines = [
        "#pragma once\n",
        "// GENERATED from data/item_compatibility.yaml. Do not edit.\n\n",
        "#include <cstdint>\n\n",
        "namespace bahamut::map\n",
        "{\n\n",
        "struct ItemCompatibilityMask\n",
        "{\n",
        "    std::uint32_t compatibility = 0;\n",
        "    std::uint64_t eligibleSkills = 0;\n",
        "    std::uint64_t fullSkills = 0;\n",
        "};\n\n",
        f"inline constexpr std::uint8_t kItemCompatibilitySkillCount = {SKILL_COUNT};\n",
        f"inline constexpr ItemCompatibilityMask kItemCompatibilityMasks[{ROW_COUNT}] = {{\n",
    ]
    for row in document["rows"]:
        mask = _mask(row["eligibleSkills"])
        full = _mask(row["fullSkills"])
        lines.append(
            f"    {{ {int(row['compatibility'])}U, 0x{mask:016X}ULL, 0x{full:016X}ULL }},\n"
        )
    lines.extend(
        [
            "};\n\n",
            "[[nodiscard]] inline constexpr bool IsItemCompatibilitySkillEligible(\n",
            "    std::uint32_t compatibility,\n",
            "    std::uint8_t  skillId) noexcept\n",
            "{\n",
            "    if (skillId == 0 || skillId > kItemCompatibilitySkillCount)\n",
            "    {\n",
            "        return false;\n",
            "    }\n\n",
            "    for (const ItemCompatibilityMask& row : kItemCompatibilityMasks)\n",
            "    {\n",
            "        if (row.compatibility == compatibility)\n",
            "        {\n",
            "            return (row.eligibleSkills & (std::uint64_t{ 1 } << (skillId - 1))) != 0;\n",
            "        }\n",
            "    }\n",
            "    return false;\n",
            "}\n\n",
            "// Percent an item of this key keeps for the skill. A key outside the\n",
            "// matrix carries no penalty.\n",
            "[[nodiscard]] inline constexpr std::uint32_t ItemCompatibilityPercent(\n",
            "    std::uint32_t compatibility,\n",
            "    std::uint8_t  skillId) noexcept\n",
            "{\n",
            "    for (const ItemCompatibilityMask& row : kItemCompatibilityMasks)\n",
            "    {\n",
            "        if (row.compatibility == compatibility && skillId != 0 && skillId <= kItemCompatibilitySkillCount)\n",
            "        {\n",
            "            const std::uint64_t bit = std::uint64_t{ 1 } << (skillId - 1);\n",
            "            return (row.fullSkills & bit) != 0 ? 100U : (row.eligibleSkills & bit) != 0 ? 60U\n",
            "                                                                                       : 0U;\n",
            "        }\n",
            "    }\n",
            "    return 100U;\n",
            "}\n\n",
            "} // namespace bahamut::map\n",
        ]
    )
    return "".join(lines)


def _fingerprint(root: pathlib.Path, source: pathlib.Path) -> str:
    digest = hashlib.sha256()
    for path in (pathlib.Path(__file__).resolve(), source):
        digest.update(str(path.relative_to(root)).encode("utf-8"))
        digest.update(b"\0")
        digest.update(path.read_bytes())
        digest.update(b"\0")
    return digest.hexdigest()


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Build the item compatibility C++ table"
    )
    parser.add_argument("--root", default=".")
    parser.add_argument("--build-dir", required=True)
    parser.add_argument("--cpp-only", action="store_true")
    args = parser.parse_args(argv)
    if not args.cpp_only:
        parser.error("--cpp-only is required")

    root = pathlib.Path(args.root).resolve()
    build_dir = pathlib.Path(args.build_dir).resolve()
    source = root / "data" / "item_compatibility.yaml"
    output = build_dir / "generated" / "data" / "item_compatibility.h"
    stamp = build_dir / "generated" / ".item_compatibility_codegen.stamp"
    document = load_catalog(source)
    fingerprint = _fingerprint(root, source)
    if (
        output.exists()
        and stamp.exists()
        and stamp.read_text(encoding="utf-8").strip() == fingerprint
    ):
        return 0

    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(
        render_header(document),
        encoding="utf-8",
        newline="\n",
    )
    stamp.write_text(fingerprint + "\n", encoding="utf-8", newline="\n")
    print(f"Wrote {output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
