"""Check the leaf-declared action metadata reader."""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT))
from tools.codegen.build_action_definitions import leaf_metadata  # noqa: E402

LEAF = Path("leaf.lua")


def read(*lines: str) -> dict[str, str]:
    return leaf_metadata(LEAF, "\n".join(lines) + "\n", "abilityObject")


class LeafMetadataTests(unittest.TestCase):
    def test_integer_bounds(self) -> None:
        self.assertEqual(read("abilityObject.enmityCutMax = 1"), {"enmityCutMax": "1U"})
        self.assertEqual(
            read("abilityObject.enmityCutMax = 65535"), {"enmityCutMax": "65535U"}
        )
        for literal in ("0", "65536", "-1", "720.0", "007", '"720"', "true", "0x10"):
            with self.subTest(literal=literal):
                with self.assertRaises(ValueError):
                    read(f"abilityObject.enmityCutMax = {literal}")

    def test_enmity_integer_fields_share_the_bound(self) -> None:
        for field in ("selfEnmityCut", "activationEnmity"):
            with self.subTest(field=field):
                self.assertEqual(read(f"abilityObject.{field} = 840"), {field: "840U"})
                for literal in ("0", "65536", "-1", "840.0", "true"):
                    with self.assertRaises(ValueError):
                        read(f"abilityObject.{field} = {literal}")

    def test_new_boolean_fields_accept_only_true(self) -> None:
        for field in ("comboHalvesCast", "manualShot", "throwingWeapon"):
            with self.subTest(field=field):
                self.assertEqual(read(f"abilityObject.{field} = true"), {field: "true"})
                for literal in ("false", "1", '"true"'):
                    with self.assertRaises(ValueError):
                        read(f"abilityObject.{field} = {literal}")

    def test_hostile_mob_fields_are_spell_only(self) -> None:
        for field in ("hostileMobAtFoe", "hostileMobOnly"):
            with self.subTest(field=field):
                self.assertEqual(
                    leaf_metadata(LEAF, f"spellObject.{field} = true\n", "spellObject"),
                    {field: "true"},
                )
                with self.assertRaises(ValueError):
                    read(f"abilityObject.{field} = true")
        # A mob-only leaf must not reach the shared spec through other fields.
        with self.assertRaisesRegex(ValueError, "no other metadata"):
            leaf_metadata(
                LEAF,
                'spellObject.hostileMobOnly = true\nspellObject.targetPolicy = "hostile"\n',
                "spellObject",
            )

    def test_duplicates_are_rejected(self) -> None:
        with self.assertRaises(ValueError):
            read("abilityObject.enmityCutMax = 5", "abilityObject.enmityCutMax = 6")
        with self.assertRaises(ValueError):
            read("abilityObject.partyEnmity = true", "abilityObject.partyEnmity = true")

    def test_booleans_accept_only_true(self) -> None:
        self.assertEqual(
            read("abilityObject.partyEnmity = true"), {"partyEnmity": "true"}
        )
        for literal in ("false", "1", '"true"'):
            with self.subTest(literal=literal):
                with self.assertRaises(ValueError):
                    read(f"abilityObject.partyEnmity = {literal}")

    def test_string_literals_accept_either_quote(self) -> None:
        expected = {"targetPolicy": "BattleCommandTargetPolicy::Self"}
        for literal in ('"self"', "'self'"):
            with self.subTest(literal=literal):
                self.assertEqual(
                    read(f"abilityObject.targetPolicy = {literal}"), expected
                )
        for literal in ("'nearby'", "'self\"", "\"self'", "'true'"):
            with self.subTest(literal=literal):
                with self.assertRaises(ValueError):
                    read(f"abilityObject.targetPolicy = {literal}")

    def test_unknown_fields_with_any_plain_literal_are_rejected(self) -> None:
        for literal in ("720", "720.0", "-720", ".5", "true", '"x"', "'x'"):
            with self.subTest(literal=literal):
                with self.assertRaises(ValueError):
                    read(f"abilityObject.enmityCutMaxx = {literal}")

    def test_declarations_stay_top_level(self) -> None:
        with self.assertRaises(ValueError):
            read("function f()", "abilityObject.enmityCutMax = 5", "end")
        self.assertEqual(read("abilityObject.helper = function() end"), {})

    def test_only_the_family_object_name_is_accepted(self) -> None:
        for wrong in ("abilityObject", "commandObject"):
            with self.subTest(name=wrong):
                with self.assertRaisesRegex(ValueError, "must be declared on"):
                    leaf_metadata(LEAF, f"{wrong}.partyEnmity = true\n", "spellObject")
        self.assertEqual(
            leaf_metadata(LEAF, "spellObject.partyEnmity = true\n", "spellObject"),
            {"partyEnmity": "true"},
        )


if __name__ == "__main__":
    unittest.main()
