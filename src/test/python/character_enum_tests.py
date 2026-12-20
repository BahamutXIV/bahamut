#!/usr/bin/env python3
"""Tests for generated character identity and appearance-slot enums."""

from __future__ import annotations

import copy
import pathlib
import sys
import tempfile
import unittest

import yaml

ROOT = pathlib.Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT))

from tools.codegen import build_starter_profiles, engine  # noqa: E402
from tools.codegen.enum_pins import load_pins  # noqa: E402


class CharacterEnumTests(unittest.TestCase):
    def test_native_character_enums_bind_the_header_values(self) -> None:
        (equipment,) = engine.load_families(ROOT, "equipment")
        (appearance,) = [
            table
            for table in equipment.tables
            if table.name == "bahamut.appearanceSlot"
        ]
        slots = {member.name: member.value for member in appearance.members}
        self.assertEqual(slots["SIZE"], 0)
        self.assertEqual((slots["LEFT_EAR"], slots["RIGHT_EAR"]), (19, 20))
        self.assertEqual(slots["UNKNOWN"], 27)
        (mount,) = engine.load_families(ROOT, "mount_state")
        self.assertEqual(
            {member.name: member.value for member in mount.members},
            {"NONE": 0, "CHOCOBO": 1, "GOOBBUE": 2},
        )

    def test_supported_identity_subsets_are_exact(self) -> None:
        self.assertEqual(
            set(load_pins(ROOT / "data/enums/initial_town.yaml")),
            {"LIMSA_LOMINSA", "GRIDANIA", "ULDAH"},
        )
        self.assertEqual(
            {pin.value for pin in load_pins(ROOT / "data/enums/tribe.yaml").values()},
            set(range(1, 16)),
        )

    def test_starter_profile_catalog_rejects_missing_identity(self) -> None:
        data = yaml.safe_load((ROOT / "data/starter_profiles.yaml").read_text())
        broken = copy.deepcopy(data)
        del broken["tribeLoadouts"]["HELLSGUARD_MALE"]
        with self.assertRaisesRegex(
            build_starter_profiles.StarterProfileError,
            "tribeLoadouts missing: HELLSGUARD_MALE",
        ):
            build_starter_profiles.validate(broken, ROOT)

    def test_starter_profile_catalog_rejects_bad_loadout_shape(self) -> None:
        data = yaml.safe_load((ROOT / "data/starter_profiles.yaml").read_text())
        broken = copy.deepcopy(data)
        broken["classLoadouts"]["PUG"].clear()
        with self.assertRaisesRegex(
            build_starter_profiles.StarterProfileError,
            "must contain at least one entry",
        ):
            build_starter_profiles.validate(broken, ROOT)

    def test_starter_pack_quantity_and_slot_reach_both_consumers(self) -> None:
        data = yaml.safe_load((ROOT / "data/starter_profiles.yaml").read_text())
        self.assertEqual(
            data["classLoadouts"]["ARC"][-1],
            {"item": "WARPED_ARROW", "slot": "PACK", "quantity": 999},
        )
        changed = copy.deepcopy(data)
        changed["classLoadouts"]["ARC"][-1]["quantity"] = 17
        catalog = build_starter_profiles.validate(changed, ROOT)
        lua = build_starter_profiles.render(catalog, ROOT)
        archer = lua.split("[bahamut.classId.ARC] =", 1)[1].split(
            "[bahamut.classId.LNC]", 1
        )[0]
        self.assertIn("bahamut.item.WARPED_ARROW", archer)
        self.assertIn("                17,", archer)
        self.assertIn("bahamut.equipmentSlot.PACK", archer)
        self.assertIn(
            "{ 3920016, 5, 17 }", build_starter_profiles.render_header(catalog, ROOT)
        )

    def test_starter_pack_rejects_invalid_quantities_and_duplicate_slots(self) -> None:
        data = yaml.safe_load((ROOT / "data/starter_profiles.yaml").read_text())
        for quantity in (0, -1, True, 1.5, 0x100000000):
            with self.subTest(quantity=quantity):
                broken = copy.deepcopy(data)
                broken["classLoadouts"]["ARC"][-1]["quantity"] = quantity
                with self.assertRaisesRegex(
                    build_starter_profiles.StarterProfileError, "positive uint32"
                ):
                    build_starter_profiles.validate(broken, ROOT)
        broken = copy.deepcopy(data)
        broken["classLoadouts"]["ARC"][-1]["slot"] = "MAIN_HAND"
        with self.assertRaisesRegex(
            build_starter_profiles.StarterProfileError, "duplicates slot"
        ):
            build_starter_profiles.validate(broken, ROOT)

    def test_native_starter_header_generation_and_drift_check(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            args = ["--root", str(ROOT), "--build-dir", directory, "--cpp-only"]
            self.assertEqual(build_starter_profiles.main(args), 0)
            self.assertEqual(build_starter_profiles.main([*args, "--check"]), 0)
            header = pathlib.Path(directory) / "generated/data/starter_profiles.h"
            header.write_text(
                header.read_text().replace("{ 3920016, 5, 999 }", "{ 3920016, 5, 1 }")
            )
            self.assertEqual(build_starter_profiles.main([*args, "--check"]), 1)

    def test_starter_profile_catalog_rejects_missing_guardian(self) -> None:
        data = yaml.safe_load((ROOT / "data/starter_profiles.yaml").read_text())
        broken = copy.deepcopy(data)
        del broken["guardianLoadouts"][12]
        with self.assertRaisesRegex(
            build_starter_profiles.StarterProfileError,
            "guardianLoadouts missing: 12",
        ):
            build_starter_profiles.validate(broken, ROOT)

    def test_starter_profile_catalog_rejects_unknown_item(self) -> None:
        data = yaml.safe_load((ROOT / "data/starter_profiles.yaml").read_text())
        broken = copy.deepcopy(data)
        broken["tribeLoadouts"]["MIDLANDER_MALE"][0] = "NOT_AN_ITEM"
        with self.assertRaisesRegex(
            build_starter_profiles.StarterProfileError,
            "unknown item 'NOT_AN_ITEM'",
        ):
            build_starter_profiles.validate(broken, ROOT)

    def test_starter_profile_catalog_rejects_non_finite_position(self) -> None:
        data = yaml.safe_load((ROOT / "data/starter_profiles.yaml").read_text())
        broken = copy.deepcopy(data)
        broken["towns"]["GRIDANIA"]["position"]["x"] = float("inf")
        with self.assertRaisesRegex(
            build_starter_profiles.StarterProfileError,
            "towns.GRIDANIA.position.x must be finite",
        ):
            build_starter_profiles.validate(broken, ROOT)


if __name__ == "__main__":
    unittest.main()
