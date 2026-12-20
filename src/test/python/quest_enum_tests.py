#!/usr/bin/env python3
"""Focused append-only and nested quest enum tests."""

from __future__ import annotations

import copy
import pathlib
import re
import sys
import unittest

ROOT = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ".").resolve()
sys.path.insert(0, str(ROOT))

from tools.codegen import build_constant_tables  # noqa: E402
from tools.codegen.common import load_yaml  # noqa: E402
from tools.codegen.enum_pins import (  # noqa: E402
    EnumPinError,
    load_pins,
    resolve_pinned_enum,
    spell_key,
)


class QuestEnumTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        data = load_yaml(ROOT / "data" / "quests.yaml")
        cls.rows = build_constant_tables._emitted_rows(data["quests"])
        cls.pins = load_pins(ROOT / "data" / "enums" / "quest.yaml")
        cls.categories = build_constant_tables._pin_data(
            ROOT / "data" / "enums" / "quest.yaml"
        )[1]

    def test_catalog_and_collision_names_are_pinned(self) -> None:
        entries = build_constant_tables._resolve(self.rows, self.pins, self.categories)
        # Ids that share a generic script actor (PgConv, PgAeth,
        # PgHarvestPointEncounter, the Toto-Rak 'Etc202' rows) each keep a pin.
        self.assertEqual(458, len(entries))
        names = {entry["name"] for entry in entries}
        self.assertNotIn("GETTING_STARTED_2", names)
        self.assertFalse(any(re.fullmatch(r"SMALL_TALK_[2-6]", name) for name in names))
        self.assertIn("GETTING_STARTED_GRIDANIA", names)
        self.assertIn("SMALL_TALK_DFTSEA", names)

    def test_new_collision_requires_human_pin_without_renaming_existing(self) -> None:
        before = build_constant_tables._resolve(self.rows, self.pins, self.categories)
        planted = copy.deepcopy(self.rows)
        planted.append(
            {
                "actor_name": "CollisionFixture",
                "id": 999999,
                "display_name": "A Call to Arms",
                "kind": "side",
                "category": "side",
            }
        )
        with self.assertRaisesRegex(EnumPinError, "candidate collision"):
            resolve_pinned_enum(
                planted,
                self.pins,
                source_id=lambda row: row["id"],
                derive_name=lambda row: spell_key(row["display_name"]),
                derive_value=lambda row: row["id"],
            )
        after = build_constant_tables._resolve(self.rows, self.pins, self.categories)
        self.assertEqual(before, after)
        existing = next(entry for entry in before if entry["name"] == "A_CALL_TO_ARMS")
        self.assertEqual(existing["id"], 110695)

    def test_source_key_and_taxonomy_are_append_only(self) -> None:
        renamed = copy.deepcopy(self.rows)
        renamed[0]["id"] = 999998
        with self.assertRaisesRegex(EnumPinError, "missing from current source"):
            build_constant_tables._resolve(renamed, self.pins, self.categories)

        moved = copy.deepcopy(self.rows)
        moved[0]["category"] = "side"
        with self.assertRaisesRegex(EnumPinError, "pinned category"):
            build_constant_tables._resolve(moved, self.pins, self.categories)

    def test_all_lua_call_sites_use_nested_paths(self) -> None:
        generated = (ROOT / "scripts" / "enum" / "quest.lua").resolve()
        flat = re.compile(r"bahamut\.quest\.[A-Z][A-Z0-9_]*")
        for path in (ROOT / "scripts").rglob("*.lua"):
            if path.resolve() == generated:
                continue
            text = path.read_text(encoding="utf-8")
            self.assertIsNone(flat.search(text), path)


class QuestValidateTests(unittest.TestCase):
    """validate() is the id-keyed re-key's own collected-error surface;
    _emitted_rows/_resolve both index quest["actor_name"] unconditionally, so
    a row missing it must fail here as a collected error rather than as a
    raw KeyError somewhere downstream."""

    def test_missing_actor_name_is_a_collected_error(self) -> None:
        quests = {"110001": {"id": 110001, "display_name": "Test"}}
        errors = build_constant_tables.validate(quests)
        self.assertTrue(
            any("actor_name" in error for error in errors),
            errors,
        )

    def test_empty_actor_name_is_a_collected_error(self) -> None:
        quests = {"110001": {"id": 110001, "actor_name": "", "display_name": "Test"}}
        errors = build_constant_tables.validate(quests)
        self.assertTrue(any("actor_name" in error for error in errors), errors)

    def test_duplicate_actor_names_are_not_flagged(self) -> None:
        # Shared actors (e.g. a generic script actor several quests reuse)
        # legitimately repeat an actor_name; only id collisions are an error.
        quests = {
            "110001": {"id": 110001, "actor_name": "Shared", "display_name": "A"},
            "110002": {"id": 110002, "actor_name": "Shared", "display_name": "B"},
        }
        errors = build_constant_tables.validate(quests)
        self.assertEqual(errors, [])

    def test_present_actor_name_is_not_flagged(self) -> None:
        quests = {
            "110001": {"id": 110001, "actor_name": "Momodi", "display_name": "Test"}
        }
        self.assertEqual(build_constant_tables.validate(quests), [])


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
