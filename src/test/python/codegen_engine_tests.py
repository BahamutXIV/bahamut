from __future__ import annotations

import contextlib
import io
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

if len(sys.argv) != 2:
    raise RuntimeError("usage: codegen_engine_tests.py <repo-root>")

REPO_ROOT = Path(sys.argv.pop()).resolve()
sys.path.insert(0, str(REPO_ROOT))

import jinja2  # noqa: E402

from tools.codegen import cli, engine  # noqa: E402

MODELINE = "# yaml-language-server: $schema=../schemas/enums/_enum.schema.json\n"
LUA_TARGET = (
    "    - template: enum.lua.j2\n"
    "      output: scripts/enum/fixture.lua\n"
    "      title: Fixture Things\n"
)
CPP_TARGET = (
    "    - template: enum.h.j2\n      header: fixture.h\n      class_name: Fixture\n"
)
VALUES = "values:\n  B: 2\n  LONGER_NAME: 10\n  A: 1\n"

EXPECTED_LUA = (
    "-----------------------------------\n"
    "-- Fixture Things\n"
    "-- GENERATED from data/enums/fixture.yaml; names pinned in "
    "data/enums/fixture.yaml. Do not edit.\n"
    "-----------------------------------\n"
    "\n"
    "bahamut = bahamut or {}\n"
    "\n"
    "---@enum bahamut.fixture\n"
    "bahamut.fixture =\n"
    "{\n"
    "    A           = 1,\n"
    "    B           = 2,\n"
    "    LONGER_NAME = 10,\n"
    "}\n"
)
EXPECTED_CPP = (
    "#pragma once\n\n"
    "// Generated from data/enums/fixture.yaml.\n"
    "#include <cstdint>\n\n"
    "namespace bahamut\n{\n\n"
    "enum class Fixture : std::uint32_t\n{\n"
    "    A = 1U,\n"
    "    B = 2U,\n"
    "    LongerName = 10U,\n"
    "};\n\n"
    "} // namespace bahamut\n"
)


NATIVE_HEADER = (
    "#pragma once\n"
    "// inline constexpr std::uint32_t kFixtureHidden = 9;\n"
    "inline constexpr std::uint32_t kFixtureNone  = 0;\n"
    "inline constexpr std::uint32_t kFixtureSay   = 0x1U; /* tail */\n"
    "inline constexpr std::uint16_t kFixtureLimit = 64;\n"
    "enum class Mode : std::uint8_t\n{\n    Idle = 0,\n    Busy = 0x10, // note\n"
    "    Auto = 7\n};\n"
)
NATIVE_CONSTANTS = "    constants: kFixture\n    not_mirrored: [Limit]\n"
NATIVE_VALUES = "values:\n  SAY: Say\n  NONE: None\n"


def family_text(
    targets: str,
    values: str = VALUES,
    modeline: str = MODELINE,
    lua: str = "",
    meta: str = "",
) -> str:
    return (
        f"{modeline}meta:\n  source: fixture\n{meta}  lua:\n    table: bahamut.fixture\n"
        f"{lua}  targets:\n{targets}{values}"
    )


class EngineCase(unittest.TestCase):
    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        schemas = self.root / "data" / "schemas" / "enums"
        schemas.mkdir(parents=True)
        shutil.copy(
            REPO_ROOT / "data" / "schemas" / "enums" / "_enum.schema.json", schemas
        )
        (self.root / "data" / "enums").mkdir(parents=True)
        self.output = self.root / "scripts" / "enum" / "fixture.lua"

    def add(self, text: str, name: str = "fixture") -> Path:
        path = self.root / "data" / "enums" / f"{name}.yaml"
        path.write_text(text, encoding="utf-8", newline="")
        return path

    def write_header(self) -> None:
        header = self.root / "src" / "fixture.h"
        header.parent.mkdir(exist_ok=True)
        header.write_text(NATIVE_HEADER, encoding="utf-8", newline="")

    def native_family(self, native: str, values: str, lua: str = "") -> str:
        self.write_header()
        meta = f"  native:\n    header: src/fixture.h\n{native}"
        return family_text(LUA_TARGET, values, lua=lua, meta=meta)

    def render_lua(self) -> str:
        families = engine.load_families(self.root)
        (product,) = engine.render(self.root, families, native=False)
        return product.content

    def run_cli(self, *args: str) -> int:
        with (
            contextlib.redirect_stdout(io.StringIO()),
            contextlib.redirect_stderr(io.StringIO()),
        ):
            return cli.main(["--root", str(self.root), *args])


class RenderTests(EngineCase):
    def test_lua_value_formats(self) -> None:
        for style, literal in (("hex8", "0x0000000A"), ("hex", "0xA")):
            with self.subTest(style=style):
                self.add(family_text(LUA_TARGET, lua=f"    value_format: {style}\n"))
                families = engine.load_families(self.root)
                (product,) = engine.render(self.root, families, native=False)
                self.assertIn(f"    LONGER_NAME = {literal},\n", product.content)

    def test_cpp_render_is_exact(self) -> None:
        self.add(family_text(LUA_TARGET + CPP_TARGET))
        families = engine.load_families(self.root)
        (product,) = engine.render(self.root, families, native=True)
        self.assertEqual(product.content, EXPECTED_CPP)

    def test_cpp_value_above_uint32_is_rejected(self) -> None:
        self.add(family_text(CPP_TARGET, "values:\n  A: 4294967296\n"))
        with self.assertRaises(engine.CodegenError):
            engine.load_families(self.root)

    def test_cpp_member_collision_is_rejected(self) -> None:
        self.add(family_text(CPP_TARGET, "values:\n  FOO_BAR: 1\n  FOO__BAR: 2\n"))
        with self.assertRaisesRegex(engine.CodegenError, "share C[+][+] member"):
            engine.load_families(self.root)

    def test_strict_undefined(self) -> None:
        environment = engine._template_environment()
        with self.assertRaises(jinja2.UndefinedError):
            environment.from_string("{{ missing }}").render()


class CliTests(EngineCase):
    def test_write_then_check(self) -> None:
        self.add(family_text(LUA_TARGET))
        self.assertEqual(self.run_cli("--family", "fixture"), 0)
        self.assertEqual(self.output.read_bytes(), EXPECTED_LUA.encode("ascii"))
        self.assertEqual(self.run_cli("--check", "--family", "fixture"), 0)

    def test_check_flags_crlf_without_rewriting(self) -> None:
        self.add(family_text(LUA_TARGET))
        self.assertEqual(self.run_cli("--family", "fixture"), 0)
        crlf = EXPECTED_LUA.replace("\n", "\r\n").encode("ascii")
        self.output.write_bytes(crlf)
        self.assertEqual(self.run_cli("--check", "--family", "fixture"), 1)
        self.assertEqual(self.output.read_bytes(), crlf)

    def test_check_flags_missing_output_without_creating_it(self) -> None:
        self.add(family_text(LUA_TARGET))
        self.assertEqual(self.run_cli("--check", "--family", "fixture"), 1)
        self.assertFalse(self.output.exists())

    def test_invalid_inputs_fail_without_writes(self) -> None:
        bad_target = LUA_TARGET + "      bogus: 1\n"
        cases = {
            "unknown target key": family_text(bad_target),
            "missing modeline": family_text(LUA_TARGET, modeline=""),
            "duplicate value": family_text(LUA_TARGET, "values:\n  A: 1\n  B: 1\n"),
        }
        for label, text in cases.items():
            with self.subTest(case=label):
                self.add(text)
                self.assertEqual(self.run_cli("--family", "fixture"), 1)
                self.assertFalse(self.output.exists())

    def test_unknown_family_fails(self) -> None:
        self.add(family_text(LUA_TARGET))
        self.assertEqual(self.run_cli("--family", "nonexistent"), 1)
        self.assertFalse(self.output.exists())


class FamilySelectionTests(EngineCase):
    def test_duplicate_output_path_is_rejected(self) -> None:
        self.add(family_text(LUA_TARGET), "fixture")
        self.add(family_text(LUA_TARGET), "other")
        families = engine.load_families(self.root)
        rendered = engine.render(self.root, families, native=False)
        self.assertEqual(len(rendered), 2)
        with self.assertRaisesRegex(engine.CodegenError, "two producers"):
            engine.committed_targets(self.root, rendered)

    def test_file_without_targets_is_not_a_family(self) -> None:
        text = family_text("", "values: not checked without targets\n")
        path = self.add(text.replace("  targets:\n", ""), "plain")
        self.assertIsNone(engine.load_family(path, self.root))
        self.assertEqual(engine.load_families(self.root), [])

    def test_misplaced_targets_fail_instead_of_skipping(self) -> None:
        plain = family_text("").replace("  targets:\n", "")
        cases = {
            "misspelled": plain.replace("  lua:", "  target: []\n  lua:"),
            "top level": plain + "targets: []\n",
        }
        for label, text in cases.items():
            with self.subTest(case=label):
                self.add(text, "plain")
                with self.assertRaises(engine.CodegenError):
                    engine.load_families(self.root)

    def test_selected_family_ignores_unrelated_manifests(self) -> None:
        self.add(family_text(LUA_TARGET))
        self.add("meta: broken\n", "unrelated")
        self.assertEqual(self.run_cli("--family", "fixture"), 0)
        with self.assertRaises(engine.CodegenError):
            engine.load_families(self.root)

    def test_unrenderable_targets_are_rejected(self) -> None:
        cases = {
            "negative hex": family_text(
                LUA_TARGET, "values:\n  A: -1\n", lua="    value_format: hex\n"
            ),
            "header not named for family": family_text(
                CPP_TARGET.replace("fixture.h", "other.h")
            ),
            "two headers": family_text(CPP_TARGET + CPP_TARGET),
            "non-identifier member": family_text(LUA_TARGET, "values:\n  123: 1\n"),
            "trailing-dot table": family_text(LUA_TARGET).replace(
                "bahamut.fixture\n", "bahamut.fixture.\n"
            ),
            "multiline title": family_text(
                LUA_TARGET.replace("Fixture Things", '"Fixture\\nThings"')
            ),
            "title ending in a newline": family_text(
                LUA_TARGET.replace("Fixture Things", '"Fixture Things\\n"')
            ),
            "duplicate meta": family_text(LUA_TARGET).replace(
                "values:", "meta:\n  source: again\nvalues:"
            ),
        }
        for label, text in cases.items():
            with self.subTest(case=label):
                path = self.add(text)
                with self.assertRaises(engine.CodegenError):
                    engine.load_family(path, self.root)

    def test_full_run_rejects_another_root(self) -> None:
        with self.assertRaises(SystemExit):
            self.run_cli("--check")


RECORD_VALUES = (
    "values:\n"
    '  B:\n    id: 12\n    record: {classId: 3, label: "It\'s"}\n'
    "  A:\n    id: 5\n    record: {classId: 20, label: Plain}\n"
)
EXPECTED_RECORD_CPP = (
    "struct FixtureRecord\n{\n"
    "    Fixture id;\n"
    "    std::uint32_t classId;\n"
    "    std::string_view label;\n"
    "};\n\n"
    "inline constexpr std::array<FixtureRecord, 2> kFixtureRecords = { {\n"
    '    { Fixture::A, 20U, "Plain" },\n'
    '    { Fixture::B, 3U, "It\'s" },\n'
    "} };\n\n"
    "[[nodiscard]] constexpr const FixtureRecord* FindFixtureRecord(Fixture id) noexcept\n"
    "{\n"
    "    for (const FixtureRecord& record : kFixtureRecords)\n"
    "    {\n"
    "        if (record.id == id)\n"
    "        {\n"
    "            return &record;\n"
    "        }\n"
    "    }\n"
    "    return nullptr;\n"
    "}\n\n"
)


class RecordTests(EngineCase):
    def test_records_render_to_cpp_only(self) -> None:
        self.add(family_text(LUA_TARGET + CPP_TARGET, RECORD_VALUES))
        families = engine.load_families(self.root)
        (lua,) = engine.render(self.root, families, native=False)
        (cpp,) = engine.render(self.root, families, native=True)
        self.assertNotIn("---@type", lua.content)
        self.assertIn(
            "#include <array>\n#include <cstdint>\n#include <string_view>\n",
            cpp.content,
        )
        self.assertIn(EXPECTED_RECORD_CPP, cpp.content)

    def test_member_without_record_is_rejected(self) -> None:
        missing = RECORD_VALUES.replace("    record: {classId: 20, label: Plain}\n", "")
        self.add(family_text(LUA_TARGET + CPP_TARGET, missing))
        with self.assertRaisesRegex(engine.CodegenError, "record keys"):
            engine.load_families(self.root)


class NativeTests(EngineCase):
    def test_constants_bind_names_to_header_numbers(self) -> None:
        self.add(
            self.native_family(
                "    constants: kFixture\n    not_mirrored: [Limit]\n",
                "values:\n  SAY: Say\n  NONE: None\n",
            )
        )
        content = self.render_lua()
        self.assertIn(
            "-- GENERATED from src/fixture.h; names pinned in data/enums/fixture.yaml. "
            "Do not edit.\n",
            content,
        )
        self.assertIn("    NONE = 0,\n    SAY  = 1,\n", content)

    def test_enum_class_binds_enumerators(self) -> None:
        self.add(
            self.native_family(
                "    enum: Mode\n",
                "values:\n  IDLE: Idle\n  BUSY: Busy\n  AUTO: Auto\n",
            )
        )
        self.assertIn(
            "    IDLE = 0,\n    AUTO = 7,\n    BUSY = 16,\n", self.render_lua()
        )

    def test_native_names_must_match_the_header_both_ways(self) -> None:
        cases = {
            "unbound header name": (
                "enum: Mode",
                "values:\n  IDLE: Idle\n  BUSY: Busy\n",
            ),
            "unknown bound name": (
                "enum: Mode",
                "values:\n  IDLE: Idle\n  BUSY: Busy\n  AUTO: Auto\n  GONE: Gone\n",
            ),
            "number in values": ("enum: Mode", "values:\n  IDLE: 0\n"),
        }
        for label, (native, values) in cases.items():
            with self.subTest(case=label):
                self.add(self.native_family(f"    {native}\n", values))
                with self.assertRaises(engine.CodegenError):
                    engine.load_families(self.root)

    def test_computed_native_constant_is_rejected(self) -> None:
        text = self.native_family("    constants: kFixture\n", "values:\n  SAY: Say\n")
        (self.root / "src" / "fixture.h").write_text(
            "inline constexpr std::uint32_t kFixtureSay = 1U << 3;\n", encoding="utf-8"
        )
        self.add(text)
        with self.assertRaisesRegex(engine.CodegenError, "no literal value"):
            engine.load_families(self.root)


class LuaRenderingTests(EngineCase):
    def test_lua_only_block_comments_and_table_comment(self) -> None:
        self.add(
            self.native_family(
                NATIVE_CONSTANTS,
                NATIVE_VALUES
                + "lua_only:\n  LINKSHELL1: 5\n"
                + "comments:\n  SAY: spoken\n  LINKSHELL1: first shell\n",
                lua='    comment: "Chat lanes.\\nSecond line."\n',
            )
        )
        self.assertIn(
            "-- Chat lanes.\n-- Second line.\n"
            "---@enum bahamut.fixture\n"
            "bahamut.fixture =\n"
            "{\n"
            "    NONE       = 0,\n"
            "    SAY        = 1, -- spoken\n"
            "    -- Lua-only: no C++ name; wire meaning unresolved.\n"
            "    LINKSHELL1 = 5, -- first shell\n"
            "}\n",
            self.render_lua(),
        )

    def test_lua_only_and_comment_clashes_are_rejected(self) -> None:
        cases = {
            "value repeats a mirrored value": "lua_only:\n  LATER: 1\n",
            "key repeats a bound key": "lua_only:\n  SAY: 9\n",
            "comment names no member": "comments:\n  MISSING: text\n",
        }
        for label, extra in cases.items():
            with self.subTest(case=label):
                self.add(self.native_family(NATIVE_CONSTANTS, NATIVE_VALUES + extra))
                with self.assertRaises(engine.CodegenError):
                    engine.load_families(self.root)

    def test_lua_only_manifest_with_declared_order_and_duplicates(self) -> None:
        self.add(
            family_text(
                LUA_TARGET,
                "lua_only:\n  B: 8\n  A: 1\n  C: 8\n",
                lua="    order: declared\n    duplicates: true\n"
                "    value_format: hex\n",
            )
        )
        self.assertIn(
            "{\n"
            "    -- Lua-only: no C++ name; wire meaning unresolved.\n"
            "    B = 0x8,\n"
            "    A = 0x1,\n"
            "    C = 0x8,\n"
            "}\n",
            self.render_lua(),
        )

    def test_duplicate_values_need_the_option(self) -> None:
        self.add(family_text(LUA_TARGET, "lua_only:\n  A: 1\n  B: 1\n"))
        with self.assertRaisesRegex(engine.CodegenError, "share value"):
            engine.load_families(self.root)

    def test_string_values(self) -> None:
        self.add(
            family_text(
                LUA_TARGET,
                "values:\n  ZED: DftRoc\n  ABE: It's\n",
                lua="    strings: true\n    order: declared\n",
            )
        )
        self.assertIn("    ZED = 'DftRoc',\n    ABE = 'It\\'s',\n", self.render_lua())


FIELDS = (
    "fields:\n"
    "  - path: sealItem\n"
    "    entries:\n"
    "      - { key: A, value: 100, comment: Storm }\n"
    "      - { key: B, value: 200 }\n"
    "  - { path: cap, value: 31, comment: top }\n"
    "  - path: promotion\n"
    "    entries:\n"
    "      - { key: 11, value: { nextRank: 13, sealCost: 1000 } }\n"
)
EXPECTED_FIELDS = (
    "\nbahamut.fixture.sealItem =\n"
    "{\n"
    "    [bahamut.fixture.A] = 100, -- Storm\n"
    "    [bahamut.fixture.B] = 200,\n"
    "}\n"
    "\nbahamut.fixture.cap = 31 -- top\n"
    "\nbahamut.fixture.promotion =\n"
    "{\n"
    "    [11] = { nextRank = 13, sealCost = 1000 },\n"
    "}\n"
)
TABLES = (
    "comments:\n  SAY: spoken\n"
    "tables:\n"
    "  - lua: { table: bahamut.fixtureMode, comment: Modes., value_format: hex }\n"
    "    native: { header: src/fixture.h, constants: kFixture, not_mirrored: [Limit] }\n"
    "    values: { NONE: None, SAY: Say }\n"
    "  - lua: { table: bahamut.fixtureBits, order: declared }\n"
    "    values: { Z_LAST: 2, A_FIRST: 1 }\n"
)
EXPECTED_TABLES = (
    "\n-- Modes.\n"
    "---@enum bahamut.fixtureMode\n"
    "bahamut.fixtureMode =\n"
    "{\n"
    "    NONE = 0x0,\n"
    "    SAY  = 0x1, -- spoken\n"
    "}\n"
    "\n---@enum bahamut.fixtureBits\n"
    "bahamut.fixtureBits =\n"
    "{\n"
    "    Z_LAST  = 2,\n"
    "    A_FIRST = 1,\n"
    "}\n"
)


CONSTANTS_TARGET = (
    "    - template: constants.h.j2\n      header: fixture.h\n      suffix: Id\n"
)
EXPECTED_CONSTANTS = (
    "#pragma once\n\n"
    "// Generated from data/enums/fixture.yaml.\n"
    "#include <cstdint>\n\n"
    "namespace bahamut\n{\n\n"
    "inline constexpr std::uint32_t kAId = 1U;\n"
    "inline constexpr std::uint32_t kBId = 2U;\n"
    "inline constexpr std::uint32_t kLongerNameId = 10U;\n\n"
    "} // namespace bahamut\n"
)


class ActorClassTests(EngineCase):
    def test_values_must_exist_in_actor_class_sql(self) -> None:
        sql = self.root / "sql" / "actor_class.sql"
        sql.parent.mkdir()
        sql.write_text(
            "INSERT INTO actor_class VALUES (1, 'a', 0, 0, NULL);\n"
            "INSERT INTO actor_class VALUES (2, 'b', 0, 0, NULL);\n",
            encoding="utf-8",
            newline="",
        )
        meta = "  validate_actor_class: true\n"
        self.add(family_text(LUA_TARGET, "values:\n  A: 1\n  B: 2\n", meta=meta))
        self.assertEqual(len(engine.load_families(self.root)), 1)
        self.add(family_text(LUA_TARGET, "values:\n  A: 1\n  B: 3\n", meta=meta))
        with self.assertRaisesRegex(
            engine.CodegenError, "not in sql/actor_class.sql: 3"
        ):
            engine.load_families(self.root)


class HeaderTargetTests(EngineCase):
    def test_constants_header_is_exact(self) -> None:
        self.add(family_text(LUA_TARGET + CONSTANTS_TARGET))
        families = engine.load_families(self.root)
        (product,) = engine.render(self.root, families, native=True)
        self.assertEqual(product.content, EXPECTED_CONSTANTS)

    def test_underlying_type_sets_the_enum_base_and_range(self) -> None:
        target = CPP_TARGET + "      underlying: std::uint16_t\n"
        self.add(family_text(target, "values:\n  A: 65535\n"))
        families = engine.load_families(self.root)
        (product,) = engine.render(self.root, families, native=True)
        self.assertIn("enum class Fixture : std::uint16_t\n", product.content)
        self.add(family_text(target, "values:\n  A: 65536\n"))
        with self.assertRaisesRegex(engine.CodegenError, "does not fit std::uint16_t"):
            engine.load_families(self.root)


class FieldAndTableTests(EngineCase):
    def test_fields_render_after_the_primary_table(self) -> None:
        self.add(family_text(LUA_TARGET, VALUES + FIELDS))
        content = self.render_lua()
        self.assertTrue(
            content.endswith("    LONGER_NAME = 10,\n}\n" + EXPECTED_FIELDS)
        )

    def test_extra_tables_render_in_the_same_module(self) -> None:
        self.write_header()
        self.add(family_text(LUA_TARGET, VALUES + FIELDS + TABLES))
        self.assertTrue(self.render_lua().endswith(EXPECTED_FIELDS + EXPECTED_TABLES))

    def test_extra_tables_render_for_a_generator_that_appends_them(self) -> None:
        self.write_header()
        text = family_text("", VALUES + TABLES).replace("  targets:\n", "")
        path = self.add(text)
        self.assertEqual(engine.render_extra_tables(self.root, path), EXPECTED_TABLES)

    def test_extra_table_lua_only_members_follow_the_named_ones(self) -> None:
        self.write_header()
        tables = (
            "comments:\n  GHOST: unseen\n"
            "tables:\n"
            "  - lua: { table: bahamut.fixtureMode, value_format: hex }\n"
            "    native: { header: src/fixture.h, constants: kFixture, "
            "not_mirrored: [Limit] }\n"
            "    values: { NONE: None, SAY: Say }\n"
            "    lua_only: { GHOST: 7 }\n"
        )
        manifest = family_text("", VALUES + tables).replace("  targets:\n", "")
        path = self.add(manifest)
        self.assertEqual(
            engine.render_extra_tables(self.root, path),
            "\n---@enum bahamut.fixtureMode\n"
            "bahamut.fixtureMode =\n"
            "{\n"
            "    NONE  = 0x0,\n"
            "    SAY   = 0x1,\n"
            "    -- Lua-only: no C++ name; wire meaning unresolved.\n"
            "    GHOST = 0x7, -- unseen\n"
            "}\n",
        )
        self.add(manifest.replace("GHOST: 7 }", "GHOST: 1 }"))
        with self.assertRaisesRegex(engine.CodegenError, "share value"):
            engine.render_extra_tables(self.root, path)

    def test_field_and_table_clashes_are_rejected(self) -> None:
        self.write_header()
        text = VALUES + FIELDS + TABLES
        cases = {
            "field key is no member": text.replace("key: B", "key: MISSING"),
            "field path repeats": text.replace("path: cap", "path: sealItem"),
            "table name repeats": text.replace("fixtureBits", "fixtureMode"),
            "comment matches two members": text.replace("Z_LAST", "SAY"),
        }
        for label, values in cases.items():
            with self.subTest(case=label):
                self.add(family_text(LUA_TARGET, values))
                with self.assertRaises(engine.CodegenError):
                    engine.load_families(self.root)

    def test_seed_descriptor_and_records_are_validated(self) -> None:
        schemas = self.root / "data" / "schemas" / "codegen"
        schemas.mkdir(parents=True)
        shutil.copy(
            REPO_ROOT / "data" / "schemas" / "codegen" / "_seed.schema.json", schemas
        )
        descriptor = (
            "# yaml-language-server: $schema=../schemas/codegen/_seed.schema.json\n"
            "meta:\n  targets:\n    - template: zones.sql.j2\n"
            "      output: sql/fixture.sql\n  seed:\n    file: things.yaml\n"
            "    list: things\n    columns:\n      - {name: id, kind: int}\n"
            "      - {name: tag, kind: KIND}\n"
        )
        zone = self.root / "data" / "zones" / "one"
        zone.mkdir(parents=True)
        (zone / "zone.yaml").write_text("id: 7\n", encoding="utf-8")
        (self.root / "data" / "codegen").mkdir()
        cases = {
            "unknown kind": ("bogus", "things:\n  - {id: 1, tag: a}\n"),
            "extra record key": ("str", "things:\n  - {id: 1, tag: a, more: 2}\n"),
            "non-ASCII label": ("label", 'things:\n  - {id: 1, tag: "caf\u00e9"}\n'),
            "empty list": ("str", "things: []\n"),
        }
        for label, (kind, records) in cases.items():
            with self.subTest(case=label):
                (self.root / "data" / "codegen" / "fixture.yaml").write_text(
                    descriptor.replace("KIND", kind), encoding="utf-8"
                )
                (zone / "things.yaml").write_text(records, encoding="utf-8")
                with self.assertRaises(engine.CodegenError):
                    engine.load_families(self.root, "fixture")


if __name__ == "__main__":
    unittest.main()
