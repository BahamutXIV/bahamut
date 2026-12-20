from __future__ import annotations

import re
import sys
import unittest
from pathlib import Path

if len(sys.argv) != 2:
    raise RuntimeError("usage: content_lookup_tests.py <repo-root>")

REPO_ROOT = Path(sys.argv.pop())
INSTANCES_DIR = REPO_ROOT / "scripts" / "instances" / "quests"
LOOKUP_FILE = REPO_ROOT / "scripts/data/instance_routes.lua"
REGIONAL_DEFINITIONS = REPO_ROOT / "scripts/guildleves/regional.lua"
GUILDLEVE_CONTENT_DIR = REPO_ROOT / "scripts" / "guildleves" / "content"
GUILDLEVE_HELPERS = {"Battlecraft", "Stages", "Fieldcraft"}

# instances/ is not startup-loaded and a missing content script is treated
# as an optional-missing hook with no error, so a broken lookup row
# silently disables a duty end to end. This guard makes that loud at
# build time instead of live retest time.
LOOKUP_ROW_PATTERN = re.compile(r"^\s*(\w+)\s*=\s*'([^']+)'\s*,?\s*$", re.MULTILINE)
CONTENT_HEADER_PATTERN = re.compile(r"^--\s*Content:\s*(\S+)\s*$", re.MULTILINE)
GUILDLEVE_ROUTE_PATTERN = re.compile(r"\bcontent = '([A-Za-z0-9_]+)'")


def _read_lookup_rows() -> dict[str, str]:
    text = LOOKUP_FILE.read_text(encoding="utf-8")
    lookup = re.split(r"bahamut\.instance\.lookup\s*=", text, maxsplit=1)[1].split(
        "}", 1
    )[0]
    return dict(LOOKUP_ROW_PATTERN.findall(lookup))


def _read_guildleve_content_routes() -> set[str]:
    # Regional definitions name a shared content route below guildleves/content/.
    text = REGIONAL_DEFINITIONS.read_text(encoding="utf-8")
    return set(GUILDLEVE_ROUTE_PATTERN.findall(text))


# These are encounter modules the duty leaves require, not content entries.
ENCOUNTER_MODULES = {
    "The_Bowl_of_Embers/ifrit.lua",
    "The_Howling_Eye/garuda.lua",
}


def _instance_script_files() -> list[Path]:
    return [
        path
        for path in INSTANCES_DIR.glob("*/*.lua")
        if path.relative_to(INSTANCES_DIR).as_posix() not in ENCOUNTER_MODULES
    ]


class ContentLookupTests(unittest.TestCase):
    def test_every_lookup_row_resolves_to_a_file_on_disk(self) -> None:
        rows = _read_lookup_rows()
        self.assertTrue(rows, "instance.lookup should declare at least one row")
        for content_area, relative_path in rows.items():
            script_path = INSTANCES_DIR / f"{relative_path}.lua"
            self.assertTrue(
                script_path.is_file(),
                f"{content_area} -> {relative_path} does not resolve to a file "
                f"({script_path})",
            )

    def test_guildleve_routes_and_helpers_resolve_from_definitions(self) -> None:
        routes = _read_guildleve_content_routes()
        self.assertEqual(routes, GUILDLEVE_HELPERS)
        for relative_path in routes:
            path = GUILDLEVE_CONTENT_DIR / f"{relative_path}.lua"
            self.assertTrue(path.is_file(), f"Guildleve route {path} is missing")
            text = path.read_text(encoding="utf-8")
            for hook in ("onCreate", "onUpdate", "onAbort"):
                self.assertRegex(text, rf"\.{hook}\b", f"{path} lacks {hook}")

    def test_every_instance_script_has_a_lookup_row(self) -> None:
        rows = _read_lookup_rows()
        files = _instance_script_files()
        self.assertTrue(files, "expected at least one instance content script")
        for path in files:
            text = path.read_text(encoding="utf-8")
            match = CONTENT_HEADER_PATTERN.search(text)
            self.assertIsNotNone(
                match, f"{path} is missing a '-- Content: <name>' header"
            )
            content_area = match.group(1)
            self.assertIn(
                content_area,
                rows,
                f"{path} declares content area {content_area} with no "
                "instance.lookup row",
            )


if __name__ == "__main__":
    unittest.main()
