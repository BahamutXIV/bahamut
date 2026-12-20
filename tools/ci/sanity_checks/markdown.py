"""Validate tracked Markdown: final newlines, closed fences, link targets and anchors."""

from __future__ import annotations

import re
from pathlib import Path
from urllib.parse import unquote


LINK_RE = re.compile(r"(?<!!)\[[^]]*\]\(([^)]+)\)")
HEADING_RE = re.compile(r"^#{1,6}\s+(.+?)\s*#*\s*$")


def anchor(text: str) -> str:
    value = text.strip().lower()
    value = re.sub(r"[^\w\- ]", "", value)
    return re.sub(r"[ ]+", "-", value)


def headings(path: Path) -> set[str]:
    found: set[str] = set()
    counts: dict[str, int] = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        match = HEADING_RE.match(line)
        if match is None:
            continue
        base = anchor(match.group(1))
        count = counts.get(base, 0)
        counts[base] = count + 1
        found.add(base if count == 0 else f"{base}-{count}")
    return found


def check_file(root: Path, path: Path) -> list[str]:
    text = path.read_text(encoding="utf-8")
    relative = path.relative_to(root).as_posix()
    findings: list[str] = []

    if text and not text.endswith("\n"):
        findings.append(f"{relative}: missing final newline")

    fence: tuple[str, int] | None = None
    for line_number, line in enumerate(text.splitlines(), start=1):
        stripped = line.lstrip()
        marker = (
            "```"
            if stripped.startswith("```")
            else "~~~"
            if stripped.startswith("~~~")
            else None
        )
        if marker is not None:
            if fence is None:
                fence = (marker, line_number)
            elif fence[0] == marker:
                fence = None
    if fence is not None:
        findings.append(f"{relative}:{fence[1]}: unclosed code fence")

    for line_number, line in enumerate(text.splitlines(), start=1):
        for match in LINK_RE.finditer(line):
            target = match.group(1).strip().split(maxsplit=1)[0].strip("<>")
            if target.startswith(("http://", "https://", "mailto:")):
                continue
            decoded = unquote(target)
            file_part, separator, fragment = decoded.partition("#")
            target_path = path if not file_part else (path.parent / file_part).resolve()
            if file_part and not target_path.exists():
                findings.append(
                    f"{relative}:{line_number}: missing link target {file_part}"
                )
                continue
            if separator and fragment and target_path.suffix.lower() == ".md":
                if anchor(fragment) not in headings(target_path):
                    findings.append(
                        f"{relative}:{line_number}: missing anchor #{fragment}"
                    )

    return findings


def check(root: Path, paths: list[Path]) -> list[str]:
    findings = [
        finding
        for path in paths
        if path.relative_to(root).parts[0] != "ext"
        if path.suffix.lower() == ".md"
        for finding in check_file(root, path)
    ]

    return findings
