from __future__ import annotations

import copy
import sys
import tempfile
import unittest
from pathlib import Path

import yaml

if len(sys.argv) != 2:
    raise RuntimeError("usage: combat_parameters_tests.py <repo-root>")

REPO_ROOT = Path(sys.argv.pop()).resolve()
sys.path.insert(0, str(REPO_ROOT))


from tools.codegen.build_combat_parameters import (  # noqa: E402
    load_catalog,
    main as generate_main,
    render_header,
)


def _baseline_pool(level: int) -> int:
    if level <= 10:
        return 100 + 10 * level
    if level <= 20:
        return 200 + 20 * (level - 10)
    if level <= 30:
        return 400 + 40 * (level - 20)
    if level <= 40:
        return 800 + 70 * (level - 30)
    return 1500 + 130 * (level - 40)


def _authored_pool(document: dict, level: int) -> int:
    previous_maximum = -1
    for band in document["spellMp"]["bands"]:
        if previous_maximum < level <= band["maxLevel"]:
            return band["basePool"] + band["levelSlope"] * (level - band["levelOffset"])
        previous_maximum = band["maxLevel"]
    raise AssertionError(f"no authored MP band for level {level}")


class CombatParametersTests(unittest.TestCase):
    def setUp(self) -> None:
        self.source = REPO_ROOT / "data" / "combat_parameters.yaml"
        self.document = load_catalog(self.source)

    def test_all_uint16_level_pools_match_baseline(self) -> None:
        for level in range(0x10000):
            pool = _authored_pool(self.document, level)
            self.assertEqual(_baseline_pool(level), pool, f"pool at level {level}")

    def test_authored_spatial_values_and_precision_are_emitted(self) -> None:
        auto_attack = self.document["autoAttack"]
        self.assertEqual(5.0, auto_attack["heightLimit"])
        self.assertNotIn("facing", auto_attack)
        self.assertEqual(5.0, auto_attack["reach"]["default"])
        self.assertEqual(30.0, auto_attack["reach"]["farshot"])
        categories = auto_attack["reach"]["categories"]
        self.assertEqual(
            [
                (4080000, 10000, 6.0, False),
                (4070000, 10000, 20.0, True),
                (4090000, 10000, 20.0, True),
                (4050000, 10000, 20.0, True),
                (3910000, 10000, 20.0, True),
            ],
            [
                (row["rangeStart"], row["rangeWidth"], row["reach"], row["ranged"])
                for row in categories
            ],
        )

        header = render_header(self.document)
        self.assertNotIn("Facing", header)
        self.assertIn("kAutoAttackHeightLimit = 5.0", header)
        self.assertIn("Source authority: owner-selected Bahamut calibration", header)
        self.assertIn("{ 4080000U, 10000U, 6.0, false }", header)
        self.assertIn("{ 3910000U, 10000U, 20.0, true }", header)
        self.assertNotIn("SelectAutoAttackReach", header)
        self.assertNotIn("CalculateSpellCost", header)
        normal = (REPO_ROOT / "src" / "map" / "spell.cpp").read_text()
        self.assertIn("kRawSpellMpScale         = 1000U", normal)
        self.assertIn("kRawSpellMpCeilingOffset = kRawSpellMpScale - 1U", normal)

    def test_malformed_reordered_and_overlapping_inputs_fail(self) -> None:
        cases = []

        reordered = copy.deepcopy(self.document)
        reordered["spellMp"]["bands"][1], reordered["spellMp"]["bands"][2] = (
            reordered["spellMp"]["bands"][2],
            reordered["spellMp"]["bands"][1],
        )
        cases.append(reordered)

        overlapping = copy.deepcopy(self.document)
        overlapping["spellMp"]["bands"][1]["maxLevel"] = 10
        cases.append(overlapping)

        reach_overlap = copy.deepcopy(self.document)
        reach_overlap["autoAttack"]["reach"]["categories"][1]["rangeStart"] = 4085000
        cases.append(reach_overlap)

        for index, document in enumerate(cases):
            with self.subTest(case=index), tempfile.TemporaryDirectory() as directory:
                path = Path(directory) / "combat_parameters.yaml"
                path.write_text(
                    yaml.safe_dump(document, sort_keys=False), encoding="utf-8"
                )
                with self.assertRaises(ValueError):
                    load_catalog(path)

    def test_codegen_recreates_missing_and_stale_outputs(self) -> None:
        with tempfile.TemporaryDirectory() as build_dir:
            build_path = Path(build_dir)
            arguments = [
                "--root",
                str(REPO_ROOT),
                "--build-dir",
                str(build_path),
                "--cpp-only",
            ]
            self.assertEqual(0, generate_main(arguments))
            generated = build_path / "generated" / "data" / "combat_parameters.h"
            stamp = build_path / "generated" / ".combat_parameters_codegen.stamp"
            self.assertTrue(generated.is_file())
            self.assertTrue(stamp.is_file())
            self.assertIn(
                "GENERATED from data/combat_parameters.yaml", generated.read_text()
            )

            generated.write_text("stale output\n", encoding="utf-8")
            self.assertEqual(1, generate_main(arguments + ["--check"]))
            self.assertEqual("stale output\n", generated.read_text())
            self.assertEqual(0, generate_main(arguments))
            self.assertIn(
                "GENERATED from data/combat_parameters.yaml", generated.read_text()
            )

            stamp.write_text("stale fingerprint\n", encoding="utf-8")
            self.assertEqual(1, generate_main(arguments + ["--check"]))
            self.assertEqual(0, generate_main(arguments))
            generated.unlink()
            self.assertEqual(1, generate_main(arguments + ["--check"]))
            self.assertFalse(generated.exists())
            self.assertEqual(0, generate_main(arguments))
            self.assertTrue(generated.is_file())


if __name__ == "__main__":
    unittest.main()
