from __future__ import annotations

import copy
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from typing import Any

import yaml

if len(sys.argv) != 2:
    raise RuntimeError("usage: module_content_tests.py <repo-root>")

REPO_ROOT = Path(sys.argv.pop()).resolve()
sys.path.insert(0, str(REPO_ROOT))

from tools.codegen.build_module_content import (  # noqa: E402
    ModuleContentError,
    collect_module_content,
    load_retail_ids,
    main as generate_main,
    render_header,
)

RETAIL = load_retail_ids(REPO_ROOT)

# One row of each kind with ids in the module ranges.
DESCRIPTOR: dict[str, Any] = {
    "schema_version": 1,
    "classes": [
        {
            "id": 46,
            "name": "Test Class",
            "symbol": "TST",
            "growth_class": 4,
            "equipment_class": 4,
            "preview_class": 4,
            "max_level": 50,
            "hp_base": 300,
            "hp_per_level": 35,
            "mp_base": 150,
            "mp_per_level": 51,
        }
    ],
    "actions": [
        {
            "id": 28000,
            "class_id": 46,
            "level": 1,
            "family": "weaponskill",
            "script": "modules/alpha/actions/strike",
        }
    ],
}


def descriptor(**changes: Any) -> dict[str, Any]:
    document = copy.deepcopy(DESCRIPTOR)
    document.update(changes)
    return document


class ModuleContentTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.modules = self.root / "modules"
        self.modules.mkdir()

    def tearDown(self) -> None:
        self.temp.cleanup()

    def manifest(self, tracked: str, local: str | None = None) -> None:
        (self.modules / "init.txt").write_text(tracked, encoding="utf-8")
        if local is not None:
            (self.modules / "init.local.txt").write_text(local, encoding="utf-8")

    def module(self, name: str, document: dict[str, Any]) -> None:
        folder = self.modules / name
        folder.mkdir()
        (folder / "module.yaml").write_text(yaml.safe_dump(document), encoding="utf-8")

    def assert_rejected(self, pattern: str) -> None:
        with self.assertRaisesRegex(ModuleContentError, pattern):
            collect_module_content(self.modules, RETAIL)

    def test_no_listed_module_gives_empty_tables(self) -> None:
        for name in ("class_name.yaml", "job_stone.yaml"):
            target = self.root / "data" / "enums" / name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(REPO_ROOT / "data" / "enums" / name, target)
        self.manifest("# alpha\n")
        # An unlisted module's descriptor is never read.
        self.module("alpha", descriptor())

        build_dir = self.root / "build"
        self.assertEqual(
            0, generate_main(["--root", str(self.root), "--build-dir", str(build_dir)])
        )
        header = (
            build_dir / "generated" / "data" / "module_content.generated.h"
        ).read_text(encoding="utf-8")
        for type_name, variable in (
            ("std::string_view", "kEnabledModules"),
            ("ModuleClass", "kModuleClasses"),
            ("ModuleJobStone", "kModuleJobStones"),
            ("ModuleAction", "kModuleActions"),
            ("ModuleTrait", "kModuleTraits"),
            ("ModuleRatingTrait", "kModuleRatingTraits"),
        ):
            self.assertIn(
                f"inline constexpr std::array<{type_name}, 0> {variable}{{}};", header
            )
        self.assertNotIn("Test Class", header)

    def test_local_manifest_module_is_honored(self) -> None:
        self.manifest("", local="alpha\n")
        self.module("alpha", descriptor())

        content = collect_module_content(self.modules, RETAIL)

        self.assertEqual(["alpha"], content.modules)
        self.assertEqual([46], [row["id"] for row in content.classes])
        self.assertEqual([28000], [row["id"] for row in content.actions])

    def test_listed_module_without_descriptor_is_enabled_only(self) -> None:
        # A dotted folder name is a valid manifest entry without a descriptor.
        self.manifest("beta.v2\n")

        content = collect_module_content(self.modules, RETAIL)

        self.assertEqual(["beta.v2"], content.modules)
        header = render_header(content)
        self.assertIn('kEnabledModules = {\n    "beta.v2",\n};', header)
        self.assertIn("std::array<ModuleClass, 0> kModuleClasses{};", header)
        self.assertIn("std::array<ModuleAction, 0> kModuleActions{};", header)

    def test_example_descriptor_generates_rows(self) -> None:
        self.manifest("example\n")
        (self.modules / "example").mkdir()
        shutil.copy(
            REPO_ROOT / "modules" / "example" / "module.yaml",
            self.modules / "example" / "module.yaml",
        )

        content = collect_module_content(self.modules, RETAIL)
        header = render_header(content)

        self.assertEqual([44], [row["id"] for row in content.classes])
        self.assertEqual(
            [(44, 45, 2000900)],
            [(s["classId"], s["jobId"], s["itemId"]) for s in content.job_stones],
        )
        self.assertEqual(
            [(26000, 44)], [(a["id"], a["classId"]) for a in content.actions]
        )
        self.assertEqual(
            [(26001, 44, 10)],
            [(t["id"], t["classId"], t["level"]) for t in content.traits],
        )
        self.assertEqual(
            [(44, 12, 8)],
            [(r["classId"], r["level"], r["accuracy"]) for r in content.rating_traits],
        )
        self.assertIn('.script = "modules/example/actions/example_action",', header)
        self.assertIn(
            ".attributeGrowthMultipliers = { 1.0, 0.0, 0.0, 0.0, 0.9, 0.0 },", header
        )
        # The descriptor names a script the tracked module provides.
        self.assertTrue(
            (
                REPO_ROOT / "modules" / "example" / "actions" / "example_action.lua"
            ).is_file()
        )

    def test_rejects_retail_class_id(self) -> None:
        document = descriptor()
        document["classes"][0]["id"] = 2
        self.manifest("alpha\n")
        self.module("alpha", document)

        self.assert_rejected(
            r"modules/alpha/module\.yaml: classes\[0\]\.id: 2 is a retail class"
        )

    def test_rejects_cross_module_id_collision(self) -> None:
        self.manifest("alpha\ngamma\n")
        self.module("alpha", descriptor(actions=[]))
        self.module("gamma", descriptor(actions=[]))

        self.assert_rejected(
            r"modules/gamma/module\.yaml: classes\[0\]\.id: class 46 is already "
            r"declared by modules/alpha/module\.yaml"
        )

    def test_rejects_action_id_out_of_range(self) -> None:
        document = descriptor()
        document["actions"][0]["id"] = 30096
        self.manifest("alpha\n")
        self.module("alpha", document)

        self.assert_rejected(
            r"modules/alpha/module\.yaml: actions\[0\]\.id: must be an integer in "
            r"26000\.\.30095"
        )

    def test_rejects_script_outside_its_module(self) -> None:
        document = descriptor()
        document["actions"][0]["script"] = "modules/gamma/actions/strike"
        self.manifest("alpha\ngamma\n")
        self.module("alpha", document)

        self.assert_rejected(
            r"modules/alpha/module\.yaml: actions\[0\]\.script: must be modules/alpha/"
        )

    def test_rejects_unknown_key(self) -> None:
        document = descriptor()
        document["classes"][0]["colour"] = "red"
        self.manifest("alpha\n")
        self.module("alpha", document)

        self.assert_rejected(
            r"modules/alpha/module\.yaml: classes\[0\]\.colour: unknown key"
        )

    def test_rejects_unsupported_schema_version(self) -> None:
        self.manifest("alpha\n")
        self.module("alpha", descriptor(schema_version=2))

        self.assert_rejected(
            r"modules/alpha/module\.yaml: schema_version: must be 1, got 2"
        )


if __name__ == "__main__":
    unittest.main()
