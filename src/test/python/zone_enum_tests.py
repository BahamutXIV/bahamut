from __future__ import annotations

import sys
import unittest
from types import SimpleNamespace
from pathlib import Path

if len(sys.argv) != 2:
    raise RuntimeError("usage: zone_enum_tests.py <repo-root>")

REPO_ROOT = Path(sys.argv.pop())


class ZoneEnumTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        sys.path.insert(0, str(REPO_ROOT))
        from tools.codegen.build_zone_table import enum_base, enum_members

        cls.enum_base = staticmethod(enum_base)
        cls.members = dict(enum_members(REPO_ROOT))

    def test_display_names_become_upper_snake_names(self) -> None:
        self.assertEqual(self.enum_base("Ul'dah"), "ULDAH")
        self.assertEqual(self.enum_base("The Bowl of Embers"), "THE_BOWL_OF_EMBERS")

    def test_place_name_markup_decodes_and_marker_only_rows_use_internal_name(
        self,
    ) -> None:
        self.assertEqual(
            self.enum_base("The Mun[@1F]Tuy Cellars"),
            "THE_MUN_TUY_CELLARS",
        )
        self.assertEqual(self.enum_base("[@1F]", "_jail"), "JAIL")

    def test_apostrophes_are_removed_without_splitting_words(self) -> None:
        self.assertEqual(self.enum_base("U'Ghamaro Mines"), "UGHAMARO_MINES")
        self.assertEqual(self.enum_base("Cutter's Cry"), "CUTTERS_CRY")

    def test_key_rule_prefixes_digits_and_spells_signed_numbers(self) -> None:
        from tools.codegen.enum_pins import spell_key

        self.assertEqual(spell_key("11th Order"), "I_11TH_ORDER")
        self.assertEqual(spell_key("Fire +2 (HQ)"), "FIRE_P2_HQ")
        self.assertEqual(spell_key("Fire-3"), "FIREM3")
        self.assertEqual(spell_key("S\u00e2ance Stone"), "SANCE_STONE")

    def test_duplicate_display_names_receive_stable_id_suffixes(self) -> None:
        self.assertEqual(self.members["LIMSA_LOMINSA"], 133)
        self.assertEqual(self.members["LIMSA_LOMINSA_230"], 230)

    def test_appending_duplicate_does_not_rename_existing_member(self) -> None:
        from tools.codegen.enum_pins import EnumPinError, resolve_pinned_enum

        rows = {
            1: SimpleNamespace(id=1, place_name="A Place", zone_name="aField"),
            2: SimpleNamespace(id=2, place_name="Other", zone_name="otherField"),
        }
        pins = {
            "1": {"name": "A_PLACE", "id": 1},
            "2": {"name": "OTHER", "id": 2},
        }
        original = dict(
            resolve_pinned_enum(
                rows.values(),
                pins,
                source_id=lambda row: row.id,
                derive_name=lambda row: self.enum_base(row.place_name, row.zone_name),
            )
        )

        rows[3] = SimpleNamespace(id=3, place_name="A Place", zone_name="aFieldCopy")

        self.assertEqual(original["A_PLACE"], 1)
        with self.assertRaisesRegex(EnumPinError, "candidate collision"):
            resolve_pinned_enum(
                rows.values(),
                pins,
                source_id=lambda row: row.id,
                derive_name=lambda row: self.enum_base(row.place_name, row.zone_name),
            )

        pins["3"] = {
            "name": "A_PLACE_COPY",
            "id": 3,
        }
        extended = dict(
            resolve_pinned_enum(
                rows.values(),
                pins,
                source_id=lambda row: row.id,
                derive_name=lambda row: self.enum_base(row.place_name, row.zone_name),
            )
        )
        self.assertEqual(extended["A_PLACE"], 1)
        self.assertEqual(extended["A_PLACE_COPY"], 3)

    def test_every_sql_zone_has_one_unique_member(self) -> None:
        from tools.codegen.engine import load_seed_family

        ids = {row.raw["id"] for row in load_seed_family(REPO_ROOT, "zones").rows}
        self.assertEqual(len(self.members), len(ids))
        self.assertEqual(set(self.members.values()), ids)


if __name__ == "__main__":
    unittest.main()
