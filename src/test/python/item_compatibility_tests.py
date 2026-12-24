from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

if len(sys.argv) != 2:
    raise RuntimeError("usage: item_compatibility_tests.py <repo-root>")

REPO_ROOT = Path(sys.argv.pop()).resolve()
sys.path.insert(0, str(REPO_ROOT))

from tools.codegen.build_item_compatibility import (  # noqa: E402
    load_catalog,
    main as generate_main,
    render_header,
)


class ItemCompatibilityTests(unittest.TestCase):
    def setUp(self) -> None:
        self.source = REPO_ROOT / "data" / "item_compatibility.yaml"
        self.document = load_catalog(self.source)

    def test_catalog_has_readable_matrix_and_job_rows(self) -> None:
        self.assertEqual(44, len(self.document["skills"]))
        self.assertEqual(219, len(self.document["rows"]))
        self.assertEqual(
            "xivl-client-data:manifests/tables.json compatibility.csv",
            self.document["source"]["matrix"]["citation"],
        )
        self.assertEqual(
            [0, 1, 10, 45, 60, 80, 100],
            self.document["source"]["eligibility"]["observedValues"],
        )

        rows = {
            row["compatibility"]: row["eligibleSkills"] for row in self.document["rows"]
        }
        self.assertEqual([15], rows[2119])
        self.assertEqual([16], rows[2120])
        self.assertEqual([17], rows[2121])
        self.assertEqual([18], rows[2122])
        self.assertEqual([19], rows[2123])
        self.assertEqual([26], rows[2124])
        self.assertEqual([27], rows[2125])
        self.assertEqual([1], rows[2001])
        self.assertNotIn(2, rows[2001])
        full = {
            row["compatibility"]: row["fullSkills"] for row in self.document["rows"]
        }
        self.assertEqual([16], full[2120])
        self.assertEqual([], full[2])
        self.assertEqual(44, len(full[1]))

    def test_generated_masks_are_compact_and_unknown_keys_fail_closed(self) -> None:
        header = render_header(self.document)
        self.assertIn("kItemCompatibilityMasks[219]", header)
        self.assertIn("{ 2120U, 0x0000000000008000ULL, 0x0000000000008000ULL }", header)
        self.assertIn("ItemCompatibilityPercent", header)
        self.assertIn("return false;", header)
        self.assertNotIn("4030602", header)
        self.assertNotIn("8013501", header)

    def test_codegen_writes_header_from_checked_in_metadata(self) -> None:
        with tempfile.TemporaryDirectory() as build_dir:
            self.assertEqual(
                0,
                generate_main(
                    [
                        "--root",
                        str(REPO_ROOT),
                        "--build-dir",
                        build_dir,
                        "--cpp-only",
                    ]
                ),
            )
            generated = Path(build_dir) / "generated" / "data" / "item_compatibility.h"
            self.assertTrue(generated.is_file())
            self.assertIn(
                "GENERATED from data/item_compatibility.yaml", generated.read_text()
            )


if __name__ == "__main__":
    unittest.main()
