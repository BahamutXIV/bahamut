from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path


sys.dont_write_bytecode = True
REPO_ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO_ROOT))

from tools.ci.lua_binding_inventory import (  # noqa: E402
    collect_inventory,
    extract_registrations,
)


class LuaBindingInventoryTests(unittest.TestCase):
    def test_recipe_data_fields_are_extracted_from_the_recipe_table_only(self) -> None:
        source = """
void PushOtherEntry(lua_State* state) {
    lua_newtable(state);
    const int tableIndex = AbsoluteIndex(state, -1);
    lua_setfield(state, tableIndex, "unrelated");
}
void PushRecipeEntry(lua_State* state, const Entry& entry) {
    lua_newtable(state);
    const int tableIndex = AbsoluteIndex(state, -1);
    lua_setfield(state, tableIndex, "id");
    lua_setfield(state, tableIndex, "resultItemID");
    lua_pushcclosure(state, ReturnRecipeGetMaterials, 0);
    lua_setfield(state, tableIndex, "getMaterials");
}
"""
        with tempfile.TemporaryDirectory() as temp_dir:
            source_path = Path(temp_dir) / "recipe.cpp"
            source_path.write_text(source, encoding="utf-8")
            fields = {
                name
                for name, kind, _via in extract_registrations(source_path)
                if kind == "field"
            }
        self.assertEqual(fields, {"id", "resultItemID"})

    def test_production_recipe_fields_have_source_aware_inventory_entries(self) -> None:
        fields = {
            (entry.name, entry.kind, entry.source)
            for entry in collect_inventory(REPO_ROOT)
        }
        for name in (
            "id",
            "resultItemID",
            "resultQuantity",
            "crystalId1",
            "crystalQuantity1",
            "crystalId2",
            "crystalQuantity2",
            "job",
            "level",
            "tier",
            "materials",
        ):
            with self.subTest(name=name):
                self.assertIn((name, "field", "src/common/lua/lua_host.cpp"), fields)

    def test_generated_content_area_admitted_field_has_inventory_entry(self) -> None:
        fields = {
            (entry.name, entry.kind, entry.source)
            for entry in collect_inventory(REPO_ROOT)
        }
        self.assertIn(
            ("admitted", "field", "src/map/lua/lua_content_bindings.cpp"), fields
        )


if __name__ == "__main__":
    unittest.main()
