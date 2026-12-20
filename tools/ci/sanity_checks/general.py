"""Check basic whitespace in first-party source and data files."""

from __future__ import annotations

from pathlib import Path


BLANK_LINE_SUFFIXES = {".cpp", ".h", ".hpp", ".sql"}
TEXT_SUFFIXES = BLANK_LINE_SUFFIXES | {".py", ".ps1"}


def check_file(path: Path) -> list[str]:
    try:
        text = path.read_text(encoding="utf-8")
    except (OSError, UnicodeDecodeError):
        return []

    normalized = text.replace("\r\n", "\n").replace("\r", "\n")
    findings: list[str] = []
    lines = normalized.split("\n")

    for line_number, line in enumerate(lines, start=1):
        if "\t" in line:
            findings.append(f"{path.as_posix()}:{line_number}: tab byte")
            break

    if normalized and not normalized.endswith("\n"):
        findings.append(f"{path.as_posix()}:{len(lines)}: missing final newline")

    if path.suffix.lower() in BLANK_LINE_SUFFIXES:
        blank_run = 0
        content_lines = lines[:-1] if normalized.endswith("\n") else lines
        for line_number, line in enumerate(content_lines, start=1):
            blank_run = blank_run + 1 if not line.strip() else 0
            if blank_run == 2:
                findings.append(f"{path.as_posix()}:{line_number}: repeated blank line")
                break

    return findings


def check(root: Path, paths: list[Path]) -> list[str]:
    return [
        finding
        for path in paths
        if path.relative_to(root).parts[0] in {"src", "sql", "tools"}
        if path.suffix.lower() in TEXT_SUFFIXES
        for finding in check_file(path)
    ]
