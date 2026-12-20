"""Validate the pull request title."""

from __future__ import annotations

import re


# CI passes the title through this environment variable; it is never placed on
# a command line.
TITLE_ENV = "BAHAMUT_PR_TITLE"

ALLOWED_TYPES = (
    "core",
    "lua",
    "sql",
    "content",
    "tools",
    "docs",
    "ci",
    "chore",
    "refactor",
    "test",
)
SUBJECT_RE = re.compile(r"^(" + "|".join(ALLOWED_TYPES) + r"): [a-z]")


def lint(title: str) -> list[str]:
    if not title.strip():
        return ["empty title"]

    findings: list[str] = []
    if len(title.splitlines()) != 1 or title != title.strip():
        findings.append(f"title must be one line without surrounding space: {title!r}")
    if len(title) > 50:
        findings.append(f"title exceeds 50 characters: {title!r}")
    if SUBJECT_RE.match(title) is None:
        findings.append(f"title must be 'type: lowercase summary': {title!r}")
    if "(" in title or ")" in title:
        findings.append(f"title contains parentheses: {title!r}")
    return findings


def check(title: str | None) -> list[str]:
    if title is None:
        return []
    return lint(title)
