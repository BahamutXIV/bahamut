#!/usr/bin/env python3
"""Reject statement-terminating semicolons in scripts Lua.

The style guide bans semicolons; Lua treats them as optional separators, so a
trailing one is always noise. Only end-of-line semicolons (optionally before a
trailing comment) are rejected: a mid-line separator in a one-line `if` body
stays, and semicolons inside strings, comments or long brackets are content,
not syntax.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path


LONG_OPEN = re.compile(r"\[(=*)\[")
TRAIL = re.compile(r";[ \t]*$")


def _long_bracket_state(lines: list[str]):
    """Yield True for lines whose start is inside a long string or comment."""
    inside: int | None = None
    for line in lines:
        yield inside is not None
        pos = 0
        while pos < len(line):
            if inside is not None:
                close = line.find("]" + "=" * inside + "]", pos)
                if close == -1:
                    break
                pos = close + inside + 2
                inside = None
            else:
                match = LONG_OPEN.search(line, pos)
                dash = line.find("--", pos)
                if match is None:
                    break
                if dash != -1 and dash < match.start() and match.start() != dash + 2:
                    break
                inside = len(match.group(1))
                pos = match.end()


def _code_part(text: str) -> str:
    """Return the text before a line comment that starts outside a string."""
    quote: str | None = None
    pos = 0
    while pos < len(text):
        char = text[pos]
        if quote is not None:
            if char == "\\":
                pos += 1
            elif char == quote:
                quote = None
        elif char in "'\"":
            quote = char
        elif text.startswith("--", pos):
            return text[:pos]
        pos += 1
    return text


def _line_flags(text: str) -> bool:
    # A semicolon in comment prose is not a statement separator.
    return TRAIL.search(_code_part(text).rstrip()) is not None


def check(root: Path) -> list[str]:
    root = root.resolve()
    findings: list[str] = []
    scripts = root / "scripts"
    if not scripts.is_dir():
        return [f"{scripts.as_posix()}:1: scripts directory missing"]
    for path in sorted(scripts.rglob("*.lua")):
        rel = path.relative_to(root).as_posix()
        try:
            lines = path.read_text(encoding="utf-8").splitlines()
        except OSError as exc:
            findings.append(f"{rel}:1: cannot read: {exc}")
            continue
        for lineno, (text, protected) in enumerate(
            zip(lines, _long_bracket_state(lines)), start=1
        ):
            if not protected and _line_flags(text):
                findings.append(
                    f"{rel}:{lineno}: statement-terminating semicolon; "
                    "the style guide bans semicolons"
                )
    return findings


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--root", type=Path, default=Path(__file__).resolve().parents[2]
    )
    args = parser.parse_args(argv)
    findings = check(args.root)
    if findings:
        print("Lua semicolons: findings", file=sys.stderr)
        for finding in findings:
            print(f"  {finding}", file=sys.stderr)
        return 1
    print("Lua semicolons: conform")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
