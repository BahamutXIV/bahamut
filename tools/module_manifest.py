"""Reads the content module manifest, modules/init.txt then init.local.txt.

cmake/project/BahamutModules.cmake and src/common/lua/module_manifest.cpp read
the same list with the same rules.
"""

from __future__ import annotations

from pathlib import Path


def ParseModuleManifest(manifest_text: str) -> list[str]:
    modules: list[str] = []
    seen: set[str] = set()
    for line in manifest_text.splitlines():
        comment_index = line.find("#")
        if comment_index != -1:
            line = line[:comment_index]

        name = line.strip(" \t\r\n")
        name = name.rstrip("/")
        if not name:
            continue

        if name not in seen:
            seen.add(name)
            modules.append(name)

    return modules


def ReadModuleList(modules_dir: Path) -> list[str]:
    # Tracked order then local entries; a duplicate keeps its first occurrence.
    texts = []
    for file_name in ("init.txt", "init.local.txt"):
        manifest_path = modules_dir / file_name
        if manifest_path.is_file():
            texts.append(manifest_path.read_text(encoding="utf-8"))

    return ParseModuleManifest("\n".join(texts))
